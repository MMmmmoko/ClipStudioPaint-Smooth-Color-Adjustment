#include "../../CSPMOD/LayerObject.h"
#include "../../CSPMOD/NativeCode.h"
#include "json/json.h"

#include <ostream>

namespace
{
using NativeCode::Code;
using NativeCode::FunctionRange;

constexpr auto stringConstructor = "40 53 48 83 EC 20 48 8D 05 ?? ?? ?? ?? 48 8B D9 48 89 01 "
    "33 C0 48 89 41 08 48 89 41 10 E8";
constexpr auto sharedCheck = "48 89 5C 24 10 57 48 83 EC 20 48 8B 59 08 33 FF 48 39 39 40 0F 95 C7 48 85 DB";

std::vector<uint32_t> Find(const Code& code, FunctionRange function, std::string_view pattern)
{
    return function.begin ? code.Find(pattern, function.begin, function.end) : std::vector<uint32_t>{};
}

bool HasCall(const Code& code, FunctionRange function, uint32_t target)
{
    for (const auto call : Find(code, function, "E8 ?? ?? ?? ??"))
        if (code.Call(call) == target)
            return true;
    return false;
}

struct Label
{
    uint32_t instruction;
    uint32_t id;
    uint32_t lookup;
    uint32_t resource;
    FunctionRange function;
};

std::vector<Label> FindLabels(const Code& code, const uint8_t* image)
{
    struct Pattern { const char* bytes; uint32_t lookupOffset; };
    constexpr Pattern patterns[] = {
        {"4C 8B C0 BA ?? ?? ?? 00 48 8D 4C 24 ?? E8", 13},
        {"4C 8B C0 BA ?? ?? ?? 00 48 8D 4D ?? E8", 12},
        {"4C 8B C0 BA ?? ?? ?? 00 48 8D 8D ?? ?? ?? ?? E8", 15},
    };
    std::vector<Label> labels;
    for (const auto& pattern : patterns)
        for (const auto at : code.Find(pattern.bytes))
        {
            const auto function = code.Containing(at);
            const auto lookup = code.Call(at + pattern.lookupOffset);
            const auto resource = function.begin && at >= function.begin + 5 ? code.Call(at - 5) : 0;
            uint32_t id = 0;
            memcpy(&id, image + at + 4, sizeof(id));
            const auto item = id & 0xffff;
            if (lookup && resource && (item == 0x3c || item == 0x3d ||
                (item >= 0x8c && item <= 0x8e) || (item >= 0x340 && item <= 0x380)))
                labels.push_back({at, id, lookup, resource, function});
        }
    return labels;
}

bool IsWeakLock(const Code& code, const uint8_t* image, uint32_t at, uint32_t objectOffset)
{
    if (!code.Match(at, "45 33 D2 4C 8B C9 4C 89 12 4C 8B 81 ?? ?? 00 00 "
            "4C 89 42 08 4D 85 C0 74 ?? 41 8B 40 08 85 C0 74 ?? 8D 48 01 F0 41 0F B1 48 08") ||
        !code.Match(at + 58, "49 8B 81 ?? ?? 00 00 48 89 02"))
        return false;

    uint32_t controlField = 0;
    uint32_t objectField = 0;
    memcpy(&controlField, image + at + 12, sizeof(controlField));
    memcpy(&objectField, image + at + 61, sizeof(objectField));
    return objectField == objectOffset && controlField == objectField + sizeof(uintptr_t);
}
}

bool LayerObject::LocateCanvasController(const uint8_t* image, uint32_t imageSize, uint32_t textRva,
    uint32_t textSize, uint32_t unwindRva, uint32_t unwindSize, Json::Value& entries, std::ostream& log)
{
    const auto fail = [&log] {
        log << "ERROR: Canvas controller application or dispatcher layout could not be verified.\n";
        return false;
    };
    if (!image || !textRva || textRva >= imageSize || !textSize || textSize > imageSize - textRva ||
        !unwindRva || unwindRva >= imageSize || unwindSize > imageSize - unwindRva ||
        !unwindSize || unwindSize % sizeof(FunctionRange))
        return fail();
    const Code code(image, imageSize, textRva, textSize,
        reinterpret_cast<const FunctionRange*>(image + unwindRva), unwindSize / sizeof(FunctionRange));

    uint32_t dispatcherHead = 0;
    uint32_t dispatcherVtable = 0;
    uint32_t applicationVtable = 0;
    // URApplication installs its primary vtable, constructs the keyboard dispatcher at +0x148,
    // and initializes a shared controller at +0x318/+0x320. The compiler uses RSI or RDI for this.
    for (const auto site : code.Find("48 8D ?? 48 01 00 00 45 33 C9 33 D2"))
    {
        const auto application = code.Containing(site);
        const auto appRegister = image[site + 2];
        if (!application.begin || (appRegister != 0x8e && appRegister != 0x8f))
            continue;
        const auto appMemoryOperand = appRegister & 0xc7;

        const auto call = site + (code.Match(site + 12, "41 B8 01 00 00 00") ? 18u : 16u);
        if (call == site + 16 && !code.Match(site + 12, "45 8D ?? 01"))
            continue;
        const auto target = code.Call(call);
        const auto dispatcher = code.Containing(target);
        if (!dispatcher.begin || dispatcher.begin != target)
            continue;

        const auto fields = code.Find("4C 89 ?? 18 03 00 00 4C 89 ?? 20 03 00 00 48 8D ?? 28 03 00 00 E8",
            call + 5, (std::min)(application.end, call + 0x180));
        if (fields.size() != 1 || (image[fields.front() + 2] & 0xc7) != appMemoryOperand ||
            image[fields.front() + 2] != image[fields.front() + 9] || image[fields.front() + 16] != appRegister)
            continue;
        const auto appVtables = code.Find("48 8D 05 ?? ?? ?? ?? 48 89 ?? ?? 8D ?? C8 00 00 00",
            application.begin, site);
        if (appVtables.size() != 1 || image[appVtables.front() + 9] != (appRegister & 7) ||
            (image[appVtables.front() + 12] & 0xc7) != appMemoryOperand)
            continue;

        // The dispatcher constructor links the old head as its predecessor and publishes itself.
        const auto links = Find(code, dispatcher, "49 89 46 18 48 85 C0 74 04 4C 89 70 20 4C 89 35 ?? ?? ?? ?? E8");
        const auto vtables = Find(code, dispatcher, "48 8D 05 ?? ?? ?? ?? 48 89 01");
        if (links.size() != 1 || vtables.size() != 1)
            continue;
        const auto link = links.front();
        const auto load = code.Match(link - 7, "48 8B 05 ?? ?? ?? ??") ? link - 7 :
            code.Match(link - 12, "48 8B 05 ?? ?? ?? ?? 4C 3B F0 74 ??") ? link - 12 : 0;
        const auto head = code.Relative(link + 13, 3, 7);
        const auto appVtable = code.Relative(appVtables.front(), 3, 7);
        const auto dispatcherTable = code.Relative(vtables.front(), 3, 7);
        if (!head || !appVtable || !dispatcherTable || appVtable == dispatcherTable ||
            !load || code.Relative(load, 3, 7) != head)
            continue;
        if (dispatcherHead)
            return fail();
        dispatcherHead = head;
        dispatcherVtable = dispatcherTable;
        applicationVtable = appVtable;
    }
    if (!dispatcherHead)
        return fail();
    entries["CanvasController_DispatcherHead"] = dispatcherHead;
    entries["CanvasController_DispatcherVtable"] = dispatcherVtable;
    entries["CanvasController_ApplicationVtable"] = applicationVtable;
    log << "Canvas controller: verified URApplication and the keyboard dispatcher chain.\n";
    return true;
}

bool LayerObject::Locate(const uint8_t* image, uint32_t imageSize, uint32_t textRva, uint32_t textSize,
    uint32_t unwindRva, uint32_t unwindSize, Json::Value& entries, std::ostream& log)
{
    const auto fail = [&log](const char* feature) {
        log << "ERROR: ApplyEffects " << feature << " missing, ambiguous, or failed its ABI checks.\n";
        return false;
    };
    if (!image || !textRva || textRva >= imageSize || !textSize || textSize > imageSize - textRva ||
        !unwindRva || unwindRva >= imageSize || unwindSize > imageSize - unwindRva ||
        unwindSize < sizeof(FunctionRange) || unwindSize % sizeof(FunctionRange))
        return fail("PE sections");
    const Code code(image, imageSize, textRva, textSize,
        reinterpret_cast<const FunctionRange*>(image + unwindRva), unwindSize / sizeof(FunctionRange));

    // The native up/down wrappers build their undo labels and pass the shared controller to
    // paired mutation functions. Both mutations read the same current layer first.
    const auto labels = FindLabels(code, image);
    struct Move { Label label; uint32_t current; };
    std::vector<Move> moves;
    for (const auto& label : labels)
    {
        const auto item = label.id & 0xffff;
        if (item < 0x340 || item > 0x380)
            continue;
        for (const auto call : Find(code, label.function,
            "48 8D 54 24 ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 85 C0"))
        {
            if (call <= label.instruction || call - label.instruction >= 0x60)
                continue;
            const auto mutation = code.Containing(code.Call(call + 10));
            const auto access = Find(code, mutation, "48 8D 54 24 ?? 48 8B 09 E8 ?? ?? ?? ?? 90 0F 57 C0");
            if (access.size() != 1)
                continue;
            const auto current = code.Call(access.front() + 8);
            if (Find(code, code.Containing(current),
                "48 8B 89 00 01 00 00 48 85 C9 74 ?? 48 8D 54 24").size() == 1)
                moves.push_back({label, current});
        }
    }
    const Move* up = nullptr;
    const Move* down = nullptr;
    for (const auto& a : moves)
        for (const auto& b : moves)
            if (a.current == b.current && a.label.id + 2 == b.label.id &&
                a.label.lookup == b.label.lookup && a.label.resource == b.label.resource)
            {
                if (up)
                    return fail("layer order pair");
                up = &a;
                down = &b;
            }
    if (!up)
        return fail("layer order pair");

    // Selection compares the shared layer argument against the same native current-layer getter.
    uint32_t select = 0;
    uint32_t check = 0;
    const auto checks = code.Find(sharedCheck);
    for (const auto at : code.Find("E8 ?? ?? ?? ?? 90 49 8B ?? 48 39 44 24 ?? 0F 85"))
    {
        if (code.Call(at) != up->current)
            continue;
        const auto function = code.Containing(at);
        for (const auto candidate : checks)
        {
            if (!HasCall(code, function, candidate))
                continue;
            if (select)
                return fail("select layer");
            select = function.begin;
            check = candidate;
        }
    }
    if (!select)
        return fail("select layer");

    // The leaf count and group predicates witness the packed layout. Follow the adjacent
    // parent weak-reference getter rather than chasing pointers through the document UI.
    uint32_t childCount = 0;
    uint32_t group = 0;
    uint32_t parent = 0;
    for (const auto count : code.Find("48 8B 81 ?? 01 00 00 48 2B 81 ?? 01 00 00 48 C1 F8 04 C3"))
    {
        const auto children = image[count + 10];
        if ((children != 0xe0 && children != 0xe8) || image[count + 3] != children + 8)
            continue;
        const auto end = (std::min)(count + 0x2800, textRva + textSize);
        for (const auto at : code.Find("8B 81 ?? 01 00 00 83 E0 01 C3", count, end))
        {
            if (image[at + 2] != children - 0x24)
                continue;
            for (const auto lockBody : code.Find("45 33 D2 4C 8B C9 4C 89 12 4C 8B 81 ?? 01 00 00", count, at))
            {
                if (!IsWeakLock(code, image, lockBody, 0x100 + children - 0x20))
                    continue;
                if (parent)
                    return fail("layer tree layout");
                childCount = count;
                group = at;
                parent = code.Match(lockBody - 4, "48 83 EC 18") ? lockBody - 4 : lockBody;
            }
        }
    }
    if (!parent)
        return fail("layer tree layout");

    const auto sameNamespace = [&](const Label& label) {
        return label.lookup == up->label.lookup && label.resource == up->label.resource &&
            label.id >> 16 == up->label.id >> 16;
    };

    uint32_t duplicate = 0;
    const auto duplicateCalls = code.Find("E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 90");
    for (const auto& label : labels)
    {
        const auto item = label.id & 0xffff;
        if (!sameNamespace(label) || (item != 0x3c && item != 0x3d) || !HasCall(code, label.function, check))
            continue;
        for (const auto at : duplicateCalls)
        {
            auto weakLock = code.Call(at);
            if (code.Call(at + 8) != label.function.begin || !weakLock)
                continue;
            if (code.Match(weakLock, "48 83 EC 18"))
                weakLock += 4;
            if (IsWeakLock(code, image, weakLock, 0xf0))
            {
                if (duplicate && duplicate != label.function.begin)
                    return fail("duplicate layer");
                duplicate = label.function.begin;
            }
        }
    }
    if (!duplicate)
        return fail("duplicate layer");

    uint32_t merge = 0;
    uint32_t construct = 0;
    uint32_t destruct = 0;
    const Label* mergeLabel = nullptr;
    for (const auto& label : labels)
    {
        const auto item = label.id & 0xffff;
        if (!sameNamespace(label) || (item != 0x8c && item != 0x8d) ||
            !HasCall(code, label.function, check))
            continue;
        for (const auto at : Find(code, label.function, "48 89 44 24 20"))
        {
            if (at < label.instruction)
                continue;
            const auto callAt = code.Match(at + 11, "48 8D 55 ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 85 C0")
                ? at + 20 : at + 21;
            if (at + 26 > label.function.end ||
                !code.Match(callAt, "E8 ?? ?? ?? ?? 85 C0"))
                continue;
            const auto target = code.Call(callAt);
            const auto core = code.Containing(target);
            if (core.begin != target ||
                (Find(code, core, "83 7D ?? 00 75 ?? 41 8B 5D 00 89 5D ?? E9").empty() &&
                 Find(code, core, "83 BD ?? 00 00 00 00 75 ?? 48 8B 45 ?? 44 8B 38 E9").empty()))
                continue;
            for (const auto call : Find(code, label.function, "E8 ?? ?? ?? ??"))
            {
                const auto callee = code.Call(call);
                if (call >= label.instruction || !code.Match(callee, stringConstructor))
                    continue;
                if (merge)
                    return fail("merge down");
                merge = target;
                construct = callee;
                mergeLabel = &label;
            }
        }
    }
    if (!merge)
        return fail("merge down");

    // Destructor discovery uses the same PWString vtable as the constructor.
    const auto stringVtable = code.Relative(construct + 6, 3, 7);
    for (const auto at : code.Find("40 53 48 83 EC 20 48 8D 05 ?? ?? ?? ?? 48 89 01 48 8B 59 10 48 85 DB"))
        if (code.Relative(at + 6, 3, 7) == stringVtable)
        {
            if (destruct)
                return fail("PWString destructor");
            destruct = at;
        }
    if (!destruct)
        return fail("PWString destructor");

    uint32_t mergeSelected = 0;
    for (const auto& label : labels)
        if (sameNamespace(label) && label.id == mergeLabel->id + 1 &&
            HasCall(code, label.function, check) && HasCall(code, label.function, construct))
        {
            if (mergeSelected)
                return fail("merge selected layers");
            mergeSelected = label.function.begin;
        }
    if (!mergeSelected)
        return fail("merge selected layers");

    entries["LayerObject_CurrentLayer"] = up->current;
    entries["LayerObject_Parent"] = parent;
    entries["LayerObject_ChildCount"] = childCount;
    entries["LayerObject_Group"] = group;
    entries["LayerObject_SelectThisLayer_Func"] = select;
    entries["LayerObject_Duplicate_Func"] = duplicate;
    entries["LayerObject_MoveUp_Func"] = up->label.function.begin;
    entries["LayerObject_MoveDown_Func"] = down->label.function.begin;
    entries["LayerObject_MergeSelect_Func"] = mergeSelected;
    entries["LayerObject_MergeDown_Func"] = merge;
    entries["LayerObject_MergeLabel"] = mergeLabel->instruction;
    entries["LayerObject_StringConstruct"] = construct;
    entries["LayerObject_StringDestroy"] = destruct;
    entries["LayerObject_LabelResource"] = mergeLabel->resource;
    entries["LayerObject_LabelLookup"] = mergeLabel->lookup;
    log << "ApplyEffects: verified native layer tree, selection, duplicate, order, and merge calls.\n";
    return true;
}

