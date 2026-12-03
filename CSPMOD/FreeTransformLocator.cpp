#include "pch.h"
#include "FreeTransformLocator.h"
#include "NativeCode.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

using NativeCode::Code;
using NativeCode::FunctionRange;

namespace
{
uint32_t Unique(const std::vector<uint32_t>& hits)
{
    return hits.size() == 1 ? hits.front() : 0;
}

uint32_t FindIn(const Code& code, uint32_t function, std::string_view pattern)
{
    const auto range = code.Containing(function);
    return function && range.begin == function ? Unique(code.Find(pattern, range.begin, range.end)) : 0;
}

uint32_t ChainedEnd(const Code& code, const uint8_t* image, uint32_t size, uint32_t function)
{
    const auto head = code.Containing(function);
    if (!function || head.begin != function)
        return 0;
    auto end = head.end;
    for (auto next = code.Containing(end); next.begin == end && next.end > end; next = code.Containing(end))
    {
        auto part = next;
        for (unsigned depth = 0; part.begin != function && depth < 16; ++depth)
        {
            const auto unwind = part.unwindInfo;
            if (unwind > size - 4 || !(image[unwind] & (UNW_FLAG_CHAININFO << 3)))
                break;
            const uint64_t link = static_cast<uint64_t>(unwind) + 4 + ((image[unwind + 2] + 1) & ~1u) * 2;
            if (link > size - sizeof(FunctionRange))
                break;
            memcpy(&part, image + link, sizeof(part));
        }
        if (part.begin != function || part.end != head.end || part.unwindInfo != head.unwindInfo)
            break;
        end = next.end;
    }
    return end;
}

uint32_t FindInChained(const Code& code, const uint8_t* image, uint32_t size,
    uint32_t function, std::string_view pattern)
{
    const auto end = ChainedEnd(code, image, size, function);
    return end ? Unique(code.Find(pattern, function, end)) : 0;
}

struct MoveAndRelease
{
    uint32_t move = 0;
    uint32_t release = 0;
};

// Match the primary MSVC vtable through its type name and the verified drag method.
MoveAndRelease MoveAndReleaseFromVtable(const Code& code, const uint8_t* image, uint32_t size, uint32_t drag,
    std::string_view typeName, std::string_view eventCheck)
{
    if (!drag || size < sizeof(IMAGE_NT_HEADERS64))
        return {};
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 ||
        static_cast<uint32_t>(dos->e_lfanew) > size - sizeof(IMAGE_NT_HEADERS64))
        return {};
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER64))
        return {};
    const auto* sections = IMAGE_FIRST_SECTION(nt);
    if (nt->FileHeader.NumberOfSections > (size - (reinterpret_cast<const uint8_t*>(sections) - image)) / sizeof(*sections))
        return {};
    const auto* rdata = std::find_if(sections, sections + nt->FileHeader.NumberOfSections, [](const auto& section) {
        return memcmp(section.Name, ".rdata\0", IMAGE_SIZEOF_SHORT_NAME) == 0;
    });
    if (rdata == sections + nt->FileHeader.NumberOfSections || rdata->VirtualAddress >= size ||
        rdata->Misc.VirtualSize > size - rdata->VirtualAddress)
        return {};

    const auto u32 = [image](uint32_t at) { uint32_t value; memcpy(&value, image + at, 4); return value; };
    const auto pointer = [image](uint32_t at) { uint64_t value; memcpy(&value, image + at, 8); return value; };
    constexpr uint32_t moveSlot = 23 * sizeof(void*);
    constexpr uint32_t dragSlot = 24 * sizeof(void*);
    constexpr uint32_t releaseSlot = FreeTransform::nativeReleaseSlot * sizeof(void*);
    MoveAndRelease result;
    const uint32_t end = rdata->VirtualAddress + rdata->Misc.VirtualSize;
    for (uint32_t table = rdata->VirtualAddress + 8; table + releaseSlot + 8 <= end; table += 8)
    {
        const uint64_t dragPointer = pointer(table + dragSlot);
        const uint64_t base = dragPointer - drag;
        if (base != nt->OptionalHeader.ImageBase && base != reinterpret_cast<uintptr_t>(image))
            continue;
        const auto locator = pointer(table - 8) - base;
        if (locator > size - 24 || u32(static_cast<uint32_t>(locator)) != 1 ||
            u32(static_cast<uint32_t>(locator + 4)) != 0 || u32(static_cast<uint32_t>(locator + 20)) != locator)
            continue;
        const auto descriptor = u32(static_cast<uint32_t>(locator + 12));
        if (descriptor > size - 16 - typeName.size() - 1 ||
            memcmp(image + descriptor + 16, typeName.data(), typeName.size()) != 0 ||
            image[descriptor + 16 + typeName.size()] != 0)
            continue;
        const auto release = pointer(table + releaseSlot) - base;
        const auto move = pointer(table + moveSlot) - base;
        if (!release || release >= size || !FindIn(code, static_cast<uint32_t>(release), eventCheck) || result.release ||
            !move || move >= size || code.Containing(static_cast<uint32_t>(move)).begin != move)
            return {};
        result = {static_cast<uint32_t>(move), static_cast<uint32_t>(release)};
    }
    return result;
}

uint32_t NativeCanvasRefresh(const Code& code, const uint8_t* image, uint32_t size,
    uint32_t drag, uint32_t derivedDrag, const MoveAndRelease& base, const MoveAndRelease& derived)
{
    // The base event accumulates a dirty rectangle. The derived event adds its layer updates.
    const auto dirty = FindInChained(code, image, size, drag,
        "48 8D 4B 70 48 8B 07 4C 8B 90 ?? ?? 00 00 48 89 4C 24 30 44 89 ?? 24 28 "
        "8B 43 68 89 44 24 20 44 8B CE 4C 8D 45 ?? 48 8D 54 24 ?? 48 8B CF 41 FF D2");
    const auto layers = FindInChained(code, image, size, derivedDrag,
        "48 8D 43 70 48 89 44 24 20 44 8B 4B 68 41 B8 01 00 00 00 48 8D 54 24 ?? 48 8B CF E8");
    const auto layerUpdate = layers ? code.Call(layers + 27) : 0;
    const auto releaseDirty = FindInChained(code, image, size, base.release,
        "49 8D 7F 3C 49 8B 06 48 89 7C 24 30 44 89 64 24 28 44 89 64 24 20 41 B9 01 00 00 00 "
        "4C 8D 45 ?? 48 8D 54 24 ?? 49 8B CE FF 90 ?? ?? 00 00");
    if (!dirty || !layerUpdate || code.Containing(layerUpdate).begin != layerUpdate || !releaseDirty ||
        memcmp(image + dirty + 10, image + releaseDirty + 42, sizeof(uint32_t)) != 0)
        return 0;

    // Translation has its own event layout and shares the dirty slot and layer update with corner dragging.
    const auto moveDirty = FindInChained(code, image, size, base.move,
        "48 8D 53 30 48 8B 07 4C 8B 90 ?? ?? 00 00 48 89 54 24 30 C7 44 24 28 11 00 00 00 "
        "8B 43 28 89 44 24 20 41 B9 01 00 00 00 4C 8D 45 ?? 48 8D 55 ?? 48 8B CF 41 FF D2");
    const auto moveBase = FindInChained(code, image, size, derived.move,
        "48 8B D7 48 8B CE E8 ?? ?? ?? ?? 48 8B 47 10 48 89 44 24 30 48 8B 47 18");
    const auto moveLayers = FindInChained(code, image, size, derived.move,
        "48 8D 47 30 48 89 44 24 20 44 8B 4F 28 41 B8 01 00 00 00 48 8D 54 24 ?? 48 8B CE E8");
    if (!moveDirty || memcmp(image + moveDirty + 10, image + dirty + 10, sizeof(uint32_t)) != 0 ||
        !FindInChained(code, image, size, base.move,
            "8B 4B 20 85 C9 7E ?? 01 4D ?? EB ?? 01 4D ?? 8B 43 24 85 C0 7E ?? 01 45 ??") ||
        !moveBase || code.Call(moveBase + 6) != base.move || moveLayers <= moveBase || code.Call(moveLayers + 27) != layerUpdate)
        return 0;

    // Release retains the event's canvas reference, then passes it with the same rectangle.
    if (!code.Match(releaseDirty + 46, "49 8B 07 48 89 44 24 ?? 49 8B 47 08 48 89 44 24 ?? "
        "48 85 C0 74 04 F0 FF 40 08 48 8B D7 48 8D 4C 24 ?? E8"))
        return 0;
    const auto refresh = code.Call(releaseDirty + 80);
    if (!FindInChained(code, image, size, refresh, "48 8B 5E 08 48 85 DB 74 ?? 8B C7 F0 0F C1 43 08"))
        return 0;
    const auto forward = FindInChained(code, image, size, refresh,
        "41 B8 01 00 00 00 48 8D 54 24 ?? 48 8B C8 E8 ?? ?? ?? ?? 90");
    const auto invalidate = forward ? code.Call(forward + 14) : 0;
    const auto updates = FindInChained(code, image, size, invalidate,
        "41 B9 01 00 00 00 4C 8D 44 24 ?? 48 8D 94 24 ?? 00 00 00 48 8B 4C 24 ?? "
        "E8 ?? ?? ?? ?? 48 8D 54 24 ?? 48 8B CB E8");
    const auto cache = updates ? code.Call(updates + 24) : 0;
    const auto widget = updates ? code.Call(updates + 37) : 0;
    return cache && widget && cache != widget && code.Containing(cache).begin == cache &&
        code.Containing(widget).begin == widget ? refresh : 0;
}

bool LocateNativeSampling(const Code& code, const uint8_t* image, uint32_t size, Json::Value& entries, std::ostream& log)
{
    using namespace FreeTransform;
    const auto fail = [&log](const char* detail) {
        log << "ERROR: FreeTransform native preview " << detail << " missing, ambiguous, or incompatible.\n";
        return false;
    };
    const auto callAt = [&code](uint32_t site, uint32_t offset) { return site ? code.Call(site + offset) : 0; };
    uint32_t quadCall = 0, wrapper = 0, core = 0;
    for (const auto site : code.Find("44 89 74 24 28 48 8B 44 24 50 48 89 44 24 20 4C 8D 4D ?? "
             "4C 8D 44 24 ?? 48 8D 54 24 ?? 48 8D 4C 24 ?? E8"))
    {
        const auto target = code.Call(site + 34);
        const auto forward = FindIn(code, target, "4C 8D 4C 24 60 48 8D 54 24 40 48 8D 4C 24 50 E8");
        const auto next = callAt(forward, 15);
        if (!code.Match(target, "48 8B C4 48 89 58 18 48 89 50 10 48 89 48 08") ||
            !next || code.Containing(next).begin != next || !code.Containing(site).begin)
            continue;
        if (quadCall)
            return fail("four-point wrapper");
        quadCall = site + 34;
        wrapper = target;
        core = next;
    }
    if (!core)
        return fail("four-point wrapper");

    // The same context is initialized, clipped, selected and passed to the two samplers.
    const auto construction = FindIn(code, core, "44 89 6C 24 20 4C 8D 4C 24 ?? 4C 8D 44 24 ?? "
        "48 8D 55 ?? 48 8D 4D ?? E8 ?? ?? ?? ?? 90 0F 28 45 ?? 66 0F 7F 44 24 ?? 48 8D 54 24 ?? 48 8D 4D ?? E8");
    const auto context = callAt(construction, 23);
    const auto prepare = callAt(construction, 48);
    const auto views = FindIn(code, context, "48 8B 12 48 83 C1 08 E8 ?? ?? ?? ?? 90 48 8D 8E 40 01 00 00 49 8B 17 E8");
    const auto viewCtor = callAt(views, 7);
    if (!viewCtor || callAt(views, 23) != viewCtor ||
        !FindIn(code, context, "0F 11 86 78 02 00 00 C7 86 88 02 00 00 01 00 00 00 8B 44 24 ?? 89 86 8C 02 00 00") ||
        !FindIn(code, context, "89 86 94 02 00 00 F6 C3 20 74 ?? C7 86 94 02 00 00 03 00 00 00 49 8B 0E E8 ?? ?? ?? ?? 89 86 98 02 00 00"))
        return fail("sampler layout");
    const auto prep = FindIn(code, prepare, "0F 10 02 48 8B D9 4C 8D 81 78 02 00 00 48 83 C1 08 33 D2 0F 11 44 24 ?? E8 ?? ?? ?? ?? "
        "4C 8D 44 24 ?? BA 01 00 00 00 48 8D 8B 40 01 00 00 E8 ?? ?? ?? ?? 48 8D 83 40 01 00 00");
    const auto prepareView = callAt(prep, 24);
    if (!prepareView || callAt(prep, 46) != prepareView ||
        !FindInChained(code, image, size, prepareView, "0F 10 00 0F 11 43 28"))
        return fail("prepared view bounds");

    const auto tileCall = FindIn(code, core, "44 8B 45 ?? 8B 55 ?? 48 8B CB E8 ?? ?? ?? ?? 8B 4D ?? 44 8B 45 ?? 41 2B C8");
    const auto tile = callAt(tileCall, 10);
    const auto tileData = callAt(FindIn(code, tile, "48 83 C1 38 41 8B 42 10 49 8B 52 08 89 44 24 20 E8"), 16);
    if (!tileData || !code.Match(tile, "48 83 EC ?? 4C 8B D1 48 8D 41 28") ||
        !FindInChained(code, image, size, tileData, "89 7B 38 89 4B 40 8B 4B 74 03 CE 41 89 37 89 4B 44") ||
        !FindInChained(code, image, size, tileData, "41 2B 2F 44 2B 73 38"))
        return fail("tile bounds");

    const auto nearestBranch = FindIn(code, core, "85 FF 75 ?? 48 8D 45 ?? 48 89 44 24 30 89 54 24 28 89 4C 24 20 "
        "48 8B D3 48 8D 4D ?? E8 ?? ?? ?? ?? EB ?? 83 FF 03");
    const auto nearest = callAt(nearestBranch, 28);
    const auto linearBranch = FindIn(code, core, "41 83 EA 01 74 ?? 41 83 FA 01 75 ??");
    const uint32_t linearArgs = linearBranch ? linearBranch + 6 + static_cast<int8_t>(image[linearBranch + 5]) : 0;
    const auto linear = code.Containing(linearArgs).begin == core && code.Match(linearArgs,
        "89 7C 24 38 48 8D 45 ?? 48 89 44 24 30 89 54 24 28 89 4C 24 20 48 8B D3 48 8D 4D ?? E8") ?
        callAt(linearArgs, 28) : 0;
    if (!nearest || !linear || nearest == linear || code.Containing(nearest).begin != nearest || code.Containing(linear).begin != linear)
        return fail("quality dispatch");
    bool writesChannels = false;
    for (const auto site : code.Find("E8", linear, ChainedEnd(code, image, size, linear)))
    {
        const auto target = code.Call(site);
        if (FindInChained(code, image, size, target, "3B B7 94 02 00 00 7C"))
            writesChannels = true;
    }
    if (!writesChannels)
        return fail("8-bit channel write count");

    const auto getter = [&](uint32_t function, std::string_view bytes) {
        uint32_t result = 0;
        for (const auto site : code.Find("E8", function, ChainedEnd(code, image, size, function)))
        {
            const auto target = code.Call(site);
            if (!code.Match(target, bytes))
                continue;
            if (result && result != target)
                return uint32_t{0};
            result = target;
        }
        return result;
    };
    for (const auto& [key, bytes] : std::array<std::pair<const char*, std::string_view>, 6>{{
        {Alpha, "48 8B 41 58 C3"}, {Color, "48 8B 41 60 C3"}, {AlphaPitch, "8B 81 A0 00 00 00 C3"},
        {ColorPitch, "8B 81 98 00 00 00 C3"}, {AlphaBytes, "8B 81 9C 00 00 00 C3"}, {ColorBytes, "8B 81 94 00 00 00 C3"}}})
    {
        const auto address = getter(nearest, bytes);
        if (!address || (key != AlphaBytes && getter(linear, bytes) != address))
            return fail("pixel plane getters");
        entries[key] = address;
    }

    const auto iteratorSite = FindIn(code, core, "48 8B D8 41 B9 01 00 00 00 4C 8D 45 ?? 49 8B 16 48 8D 4D ?? E8");
    const auto iterator = callAt(iteratorSite, 20);
    const auto init = callAt(FindIn(code, iterator, "48 89 41 30 48 85 D2 74 ?? E8 ?? ?? ?? ?? 48 8B C3"), 9);
    const auto sizes = FindInChained(code, image, size, init,
        "E8 ?? ?? ?? ?? 48 8B CE 89 45 ?? E8 ?? ?? ?? ?? 48 8D 54 24 ?? 89 45 ?? 48 8D 4C 24 ?? E8");
    const auto width = callAt(sizes, 0);
    const auto height = callAt(sizes, 11);
    if (!code.Match(width, "8B 81 C0 00 00 00 C3") || !code.Match(height, "8B 81 C4 00 00 00 C3"))
        return fail("tile dimensions");

    for (const auto& [name, address] : std::array<std::pair<const char*, uint32_t>, 7>{{
        {QuadCall, quadCall}, {Wrapper, wrapper}, {Nearest, nearest}, {Bilinear, linear},
        {SelectTile, tile}, {TileWidth, width}, {TileHeight, height}}})
        entries[name] = address;
    return true;
}
}

bool FreeTransform::UsesNativePreview(std::string_view productVersion)
{
    if (productVersion.empty())
        return false;
    unsigned major = 0, minor = 0;
    const auto end = productVersion.data() + productVersion.size();
    const auto majorPart = std::from_chars(productVersion.data(), end, major);
    if (majorPart.ec != std::errc{} || majorPart.ptr == end || *majorPart.ptr != '.')
        return false;
    const auto minorPart = std::from_chars(majorPart.ptr + 1, end, minor);
    return minorPart.ec == std::errc{} && (minorPart.ptr == end || *minorPart.ptr == '.') &&
        (major > 5 || (major == 5 && minor >= 2));
}

bool FreeTransform::Locate(const uint8_t* image, uint32_t imageSize, uint32_t textRva, uint32_t textSize,
    uint32_t unwindRva, uint32_t unwindSize, Json::Value& table, std::ostream& log, bool nativePreview)
{
    const auto fail = [&log](const char* feature) {
        log << "ERROR: " << feature << " missing, ambiguous, or failed its call/layout checks.\n";
        return false;
    };
    if (!image || !textRva || textRva >= imageSize || !textSize || textSize > imageSize - textRva ||
        !unwindRva || unwindRva >= imageSize || unwindSize > imageSize - unwindRva ||
        unwindSize < sizeof(FunctionRange) || unwindSize % sizeof(FunctionRange))
        return fail("FreeTransform PE sections");

    const Code code(image, imageSize, textRva, textSize,
        reinterpret_cast<const FunctionRange*>(image + unwindRva), unwindSize / sizeof(FunctionRange));

    // Resolve the native command and its catalog label before locating the mode-4 entry.
    constexpr char freeCommand[] = "transformfree";
    uint32_t token = 0;
    for (const auto at : code.Find("41 B9 01 00 00 00 4C 8D 05 ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? E9"))
    {
        const auto name = code.Relative(at + 6, 3, 7);
        if (!name || imageSize - name < sizeof(freeCommand) || memcmp(image + name, freeCommand, sizeof(freeCommand)) != 0)
            continue;
        if (token)
            return fail("FreeTransform command token");
        token = code.Relative(at + 20, 3, 7);
    }
    if (!token)
        return fail("FreeTransform command token");

    uint32_t label = 0;
    for (const auto at : code.Find("48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 48 89 7C 24 30 "
             "C7 44 24 28 ?? ?? ?? 00 89 44 24 20 45 33 C9"))
    {
        if (code.Relative(at, 3, 7) != token)
            continue;
        if (label)
            return fail("FreeTransform command catalog entry");
        memcpy(&label, image + at + 22, sizeof(label));
    }
    if (!label)
        return fail("FreeTransform command catalog entry");

    uint32_t begin = 0;
    for (const auto at : code.Find("BA ?? ?? ?? 00 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 4C 8D 44 24 ?? "
             "BA 04 00 00 00 48 8B CE E8 ?? ?? ?? ?? 8B D8 E8"))
    {
        uint32_t commandLabel = 0;
        memcpy(&commandLabel, image + at + 1, sizeof(commandLabel));
        if (commandLabel != label || image[at + 9] != image[at + 19] || !code.Call(at + 10))
            continue;
        if (begin)
            return fail(Begin);
        begin = code.Call(at + 28);
    }
    const bool savedRegisterFrame =
        code.Match(begin, "48 89 5C 24 20 55 56 57 41 56 41 57 48 8D AC 24 E0 FC FF FF 48 81 EC 20 04 00 00") &&
        code.Match(begin + 44, "4D 8B F8 44 8B F2 48 8B F1 33 DB");
    const bool pushedRegisterFrame = code.Match(begin,
        "40 55 53 56 57 41 54 41 56 41 57 48 8D AC 24 ?? ?? FF FF 48 81 EC ?? ?? 00 00 "
        "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 ?? ?? 00 00 4D 8B E0 44 8B FA 48 8B F1 "
        "33 FF 48 89 7D ?? 48 8B 99 F8 00 00 00");
    if (!begin || code.Containing(begin).begin != begin || (!savedRegisterFrame && !pushedRegisterFrame))
        return fail(Begin);

    // The compiler can move the mode field while keeping the same drag dispatch.
    auto dragModes = code.Find("8B 97 ?? ?? 00 00 8D 42 FF 83 F8 01 0F 86 ?? ?? ?? ?? 83 FA 04 75 ?? 85 C9 75 ??");
    if (dragModes.empty())
    {
        // The recompiled dispatch splits the first two modes into separate compares.
        // Both still lead to one path, followed by the mode-4 action check.
        dragModes = code.Find("8B 87 ?? ?? 00 00 83 F8 01 0F 84 ?? ?? ?? ?? 41 3B C7 "
            "0F 84 ?? ?? ?? ?? 83 F8 04 75 ?? 45 85 ED 75 ?? 0F 28 44 24 50");
        dragModes.erase(std::remove_if(dragModes.begin(), dragModes.end(), [&](uint32_t at) {
            return code.Relative(at + 9, 2, 6) != code.Relative(at + 18, 2, 6);
        }), dragModes.end());
    }
    if (dragModes.size() != 1)
        return fail(ManipulatorModeInstruction);
    const auto dragMode = dragModes.front();
    uint32_t manipulatorModeOffset = 0;
    memcpy(&manipulatorModeOffset, image + dragMode + 2, sizeof(manipulatorModeOffset));
    if (!manipulatorModeOffset || manipulatorModeOffset % alignof(uint32_t))
        return fail(ManipulatorModeInstruction);
    const bool olderDispatch = manipulatorModeOffset == earlierManipulatorModeOffset;

    // The two canvas handlers pass opposing flags to the same teardown function.
    const auto cancels = code.Find("48 0F 7E C1 48 85 C9 74 0A B8 01 00 00 00 F0 0F C1 41 08 41 B9 01 00 00 00 4C 8D 44 24 70 48 8D 55 80 48 8D 4D 90 E8");
    const auto finishes = code.Find("48 0F 7E C1 48 85 C9 74 0A B8 01 00 00 00 F0 0F C1 41 08 45 33 C9 4C 8D 44 24 70 48 8D 55 80 48 8D 4D 90 E8");
    uint32_t end = 0;
    if (finishes.size() == 1 && cancels.size() == 1)
    {
        const auto target = code.Call(finishes.front() + 35);
        if (target == code.Call(cancels.front() + 38) && code.Match(target, olderDispatch ?
                "40 53 56 57 41 54 41 55 41 56 41 57 48 81 EC 60 01 00 00" :
                "40 53 56 57 41 54 41 55 41 56 41 57 48 81 EC 70 01 00 00"))
            end = target;
    }
    else if (finishes.empty() && cancels.empty())
    {
        const auto finish = code.Find("66 48 0F 7E C0 48 85 C0 74 04 F0 FF 40 08 45 33 C9 "
            "4C 8D 44 24 30 48 8D 55 B7 48 8D 4D A7 E8 ?? ?? ?? ?? 90 48 8B 75 9F BF FF FF FF FF");
        const auto cancel = code.Find("66 48 0F 7E C0 48 85 C0 74 04 F0 FF 40 08 41 B9 01 00 00 00 "
            "4C 8D 44 24 30 48 8D 55 B7 48 8D 4D A7 E8 ?? ?? ?? ?? 90 48 8B 75 9F BF FF FF FF FF");
        const auto target = finish.size() == 1 ? code.Call(finish.front() + 30) : 0;
        if (target && cancel.size() == 1 && target == code.Call(cancel.front() + 33) && code.Match(target,
                "40 53 56 57 41 54 41 55 41 56 41 57 48 81 EC ?? ?? 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 "
                "48 89 84 24 ?? ?? 00 00 45 8B E9 4D 8B F0 4C 89 84 24 ?? ?? 00 00 4C 8B FA 48 8B F9"))
            end = target;
    }
    if (!end || code.Containing(end).begin != end)
        return fail(End);

    if (nativePreview)
    {
        const auto session = FindIn(code, end, "48 8B 05 ?? ?? ?? ?? 48 85 C0 0F 84 ?? ?? ?? ?? 48 8B 98 D0 02 00 00");
        const auto update = FindIn(code, begin, "41 8B D7 48 8D 4D ?? E8 ?? ?? ?? ?? E9");
        const auto mode = FindIn(code, update ? code.Call(update + 7) : 0,
            "48 8B 05 ?? ?? ?? ?? 89 A8 08 03 00 00 49 8B 0E E8");
        const auto tool = session ? code.Relative(session, 3, 7) : 0;
        if (!tool || tool > imageSize - sizeof(void*) || !mode || code.Relative(mode, 3, 7) != tool)
            return fail("FreeTransform native preview session/mode");

        const auto drag = code.Containing(dragMode).begin;
        if (!FindIn(code, drag, "48 8B DA 48 8B F9 48 8B 02") ||
            !FindIn(code, drag, "8B 43 30 83 F8 03 0F 85") ||
            !FindIn(code, drag, "33 F6 44 8B F6 41 BD 01 00 00 00 39 73 68"))
            return fail("FreeTransform native preview drag event");
        uint32_t derivedDrag = 0;
        for (const auto site : code.Find("48 8B D3 48 8B CF E8 ?? ?? ?? ?? 48 8B 43 10 48 89 44 24 30 48 8B 43 18"))
        {
            if (code.Call(site + 6) != drag)
                continue;
            const auto candidate = code.Containing(site).begin;
            if (!candidate || derivedDrag)
                return fail("FreeTransform native preview derived drag event");
            derivedDrag = candidate;
        }
        const auto base = MoveAndReleaseFromVtable(code, image, imageSize, drag,
            ".?AVPWResizableImageObjectManipulator@Planeswalker@@", "45 33 E4 44 39 62 38 0F 84");
        const auto derived = MoveAndReleaseFromVtable(code, image, imageSize, derivedDrag,
            ".?AVPWTransformObjectManipulator@Planeswalker@@", "4C 8B F9 83 7A 38 00 74");
        if (!base.release || !derived.release || base.release == derived.release || base.move == derived.move)
            return fail("FreeTransform native preview move/release callbacks");
        const auto refresh = NativeCanvasRefresh(code, image, imageSize, drag, derivedDrag, base, derived);
        if (!refresh)
            return fail("FreeTransform native preview canvas refresh path");

        Json::Value entries(Json::objectValue);
        if (!LocateNativeSampling(code, image, imageSize, entries, log))
            return false;
        for (const auto& [name, address] : std::array<std::pair<const char*, uint32_t>, 12>{{
            {Begin, begin}, {End, end}, {Drag, drag}, {DerivedDrag, derivedDrag}, {CanvasRefresh, refresh},
            {Move, base.move}, {DerivedMove, derived.move}, {Release, base.release}, {DerivedRelease, derived.release},
            {ToolSlot, tool}, {ToolModeInstruction, mode}, {ToolSessionInstruction, session}}})
            entries[name] = address;
        for (const auto& name : entries.getMemberNames())
        {
            table[name] = entries[name];
            log << "Located " << name << '\n';
        }
        log << "FreeTransform: verified GPU sampling and canvas refresh after drag and move.\n";
        return true;
    }

    const auto sessions = code.Find("48 8B 1D ?? ?? ?? ?? 48 85 DB 0F 84 ?? ?? ?? ?? 48 8B BB ?? 02 00 00",
        end, code.Containing(end).end);
    const auto modes = code.Find("48 8B 05 ?? ?? ?? ?? 89 A8 ?? ?? 00 00 48 8B 0E E8");
    const auto tool = sessions.size() == 1 ? code.Relative(sessions.front(), 3, 7) : 0;
    if (!tool || tool > imageSize - sizeof(void*) || modes.size() != 1 ||
        code.Relative(modes.front(), 3, 7) != tool)
        return fail("FreeTransform tool session/mode");
    const auto modeChanges = code.Find("41 8B D6 48 8D 4D C0 E8 ?? ?? ?? ?? E9",
        begin, code.Containing(begin).end);
    if (modeChanges.size() != 1 || code.Call(modeChanges.front() + 7) != code.Containing(modes.front()).begin)
        return fail("FreeTransform execution path to mode update");

    // Drag, move and release accumulate their dirty rectangle through the same virtual slot.
    const auto baseDrag = code.Containing(dragMode);
    const auto dragDirtyCalls = code.Find(
        "48 8D 43 70 48 89 44 24 30 44 89 7C 24 28 8B 43 68 89 44 24 20 45 8B CE 4C 8D 85 20 01 00 00 48 8D 55 A0 48 8B CF 41 FF 92 ?? ?? 00 00",
        baseDrag.begin, baseDrag.end);
    if (!code.Match(baseDrag.begin, "48 8B C4 48 89 58 18 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 08 FE FF FF") ||
        code.Find("48 8B DA 48 8B F9 48 8B 02 48 89 45 80 48 8B 4A 08 48 89 4D 88 BE 01 00 00 00 48 85 C9 74 07 8B C6 F0 0F C1 41 08",
            baseDrag.begin, baseDrag.end).size() != 1 ||
        dragDirtyCalls.size() != 1)
        return fail(Drag);
    uint32_t dirtySlot = 0;
    memcpy(&dirtySlot, image + dragDirtyCalls.front() + 41, sizeof(dirtySlot));
    if (!dirtySlot || dirtySlot % sizeof(void*))
        return fail(Drag);

    // Action 4 rotates the selection. Both paths pass the transformed bounds to the common dirty-area update.
    const auto rotationActions = code.Find(olderDispatch ?
        "83 F9 04 0F 85 ?? ?? ?? ?? 83 F8 02 0F 84 ?? ?? ?? ?? 8B 4B 34 8B D1" :
        "83 F8 04 0F 85 ?? ?? ?? ?? 8B 87 ?? ?? 00 00 83 F8 02 0F 84 ?? ?? ?? ?? 8B 4B 34 8B D1",
        baseDrag.begin, baseDrag.end);
    const auto rotationCalls = code.Find("89 74 24 28 89 54 24 20 4C 8D 4D 30 4C 8D 45 40 48 8D 55 F0 48 8B CF "
        "E8 ?? ?? ?? ?? 41 BF 12 00 00 00 E9", baseDrag.begin, baseDrag.end);
    const auto rotate = rotationCalls.size() == 1 ? code.Call(rotationCalls.front() + 23) : 0;
    if (rotationActions.size() != 1 || !rotate || code.Containing(rotate).begin != rotate ||
        (!olderDispatch && memcmp(image + rotationActions.front() + 11, image + dragMode + 2,
            sizeof(manipulatorModeOffset)) != 0) ||
        rotationCalls.front() <= rotationActions.front() ||
        rotationCalls.front() >= code.Relative(rotationActions.front() + 3, 2, 6) ||
        !code.Match(rotate, "48 8B C4 55 53 56 57 41 56 48 8D A8 ?? ?? FF FF 48 81 EC ?? ?? 00 00 0F 29 70 C8"))
        return fail("FreeTransform rotation drag path");
    // The rotation handler's frame can grow. Verify its mode check against the dispatch field.
    const auto rotationModes = code.Find("83 BB ?? ?? 00 00 08 0F 85 ?? ?? ?? ?? 0F 28 05",
        rotate, code.Containing(rotate).end);
    if (rotationModes.size() != 1 ||
        memcmp(image + rotationModes.front() + 2, image + dragMode + 2, sizeof(manipulatorModeOffset)) != 0)
        return fail("FreeTransform rotation drag path");

    // Verify the scale handler's corner and edge action range.
    const auto scaleCalls = code.Find(
        "8B 44 24 40 89 44 24 20 45 8B CC 4C 8D 45 00 48 8B D3 48 8B CF E8",
        baseDrag.begin, baseDrag.end);
    const auto scale = scaleCalls.size() == 1 ? code.Call(scaleCalls.front() + 21) : 0;
    if (!scale || code.Containing(scale).begin != scale ||
        !code.Match(scale, olderDispatch ? "48 8B C4 55 53 56 57 41 54 41 56 41 57" :
            "48 8B C4 48 89 58 20 55 56 57 41 54 41 55 41 56 41 57") ||
        code.Find(olderDispatch ? "8B 5A 30 8D 43 FB 83 F8 07 0F 87 ?? ?? ?? ?? 48 8D 54 24 40 E8" :
            "8B 7A 30 8D 47 FB 83 F8 07 0F 87 ?? ?? ?? ?? E8",
            scale, code.Containing(scale).end).size() != 1)
        return fail("FreeTransform scale drag handle layout");

    // Modes 1 and 2 can also use a separate scale handler depending on the object's geometry.
    const auto alternateScalePaths = code.Find(
        "0F 28 44 24 50 66 0F 7F 85 90 00 00 00 66 0F 73 D8 08 66 48 0F 7E C1 48 85 C9 74 07 8B C6 F0 0F C1 41 08 "
        "8B 44 24 40 89 44 24 20 45 8B CC 4C 8D 85 90 00 00 00 48 8B D3 48 8B CF E8",
        baseDrag.begin, baseDrag.end);
    const auto scalePath = code.Relative(dragMode + 12, 2, 6);
    const auto alternateScale = alternateScalePaths.size() == 1 && alternateScalePaths.front() == scalePath ?
        code.Call(scalePath + 59) : 0;
    if (!alternateScale || code.Containing(alternateScale).begin != alternateScale ||
        !code.Match(alternateScale, "48 8B C4 48 89 58 10 55 56 57 41 54 41 55 41 56 41 57") ||
        !code.Match(alternateScale + 0xc8, "8B 7A 30"))
        return fail("FreeTransform alternate scale drag path");

    // The derived callback applies layer offsets after the base callback returns.
    // 4.2.0 holds the event in RSI; 5.0.0 holds it in RBX.
    uint32_t derivedDrag = 0;
    uint32_t layerDrag = 0;
    for (const auto& [baseCall, layerCall, prolog] : {
        std::array<std::string_view, 3>{
            "48 8B D3 48 8B CF E8 ?? ?? ?? ?? 48 8B 43 10 48 89 44 24 30 48 8B 4B 18 48 89 4C 24 38",
            "48 8D 43 70 48 89 44 24 20 44 8B 4B 68 41 B8 01 00 00 00 48 8D 54 24 30 48 8B CF E8",
            "48 89 5C 24 10 57 48 83 EC 50 48 8B DA 48 8B F9"},
        std::array<std::string_view, 3>{
            "48 8B D6 48 8B CF E8 ?? ?? ?? ?? 48 8B 46 10 48 89 44 24 30 48 8B 4E 18 48 89 4C 24 38",
            "48 8D 46 70 48 89 44 24 20 44 8B 4E 68 41 B8 01 00 00 00 48 8D 54 24 30 48 8B CF E8",
            "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 50 48 8B F2 48 8B F9"}})
    {
        for (const auto callSite : code.Find(baseCall))
        {
            if (code.Call(callSite + 6) != baseDrag.begin)
                continue;
            const auto caller = code.Containing(callSite);
            if (!code.Match(caller.begin, prolog))
                continue;
            const auto layers = code.Find(layerCall, callSite + 11, caller.end);
            const auto layer = layers.size() == 1 ? code.Call(layers.front() + 27) : 0;
            if (!layer || code.Containing(layer).begin != layer)
                continue;
            const auto offsets = code.Find("48 8D 55 30 48 8B 4C 24 48 E8 ?? ?? ?? ?? 48 8D 95 30 01 00 00 48 8B 4C 24 48 E8 ?? ?? ?? ?? 0F 10 00 0F 29 45 40",
                layer, code.Containing(layer).end);
            const auto setOffset = offsets.size() == 1 ? code.Call(offsets.front() + 9) : 0;
            if (!setOffset || code.Containing(setOffset).begin != setOffset ||
                !code.Match(setOffset + 31, "83 B9 88 00 00 00 09 48 8B FA 48 8B D9 74 ?? C7 81 88 00 00 00 09 00 00 00"))
                continue;
            if (derivedDrag)
                return fail(DerivedDrag);
            derivedDrag = caller.begin;
            layerDrag = layer;
        }
    }
    if (!derivedDrag)
        return fail(DerivedDrag);

    // The integer delta event has a separate slot, but feeds the same dirty-rect callback.
    const auto moves = code.Find("48 8D 43 30 48 89 44 24 30 C7 44 24 28 11 00 00 00 8B 43 28 89 44 24 20 41 B9 01 00 00 00 4C 8D 45 F0 48 8D 54 24 70 48 8B CF 41 FF 92 ?? ?? 00 00");
    const auto move = moves.size() == 1 ? code.Containing(moves.front()) : FunctionRange{};
    if (!code.Match(move.begin, "48 89 5C 24 18 55 56 57 48 8D 6C 24 E0 48 81 EC 20 01 00 00") ||
        memcmp(image + moves.front() + 45, &dirtySlot, sizeof(dirtySlot)) != 0 ||
        code.Find("48 8B DA 48 8B F9 48 8B 02 48 89 44 24 60 48 8B 4A 08 48 89 4C 24 68", move.begin, move.end).size() != 1 ||
        code.Find("8B 4B 20 85 C9 7E ?? 01 4D F8 EB ?? 01 4D F0 8B 43 24 85 C0 7E ?? 01 45 FC", move.begin, move.end).size() != 1)
        return fail(Move);

    uint32_t derivedMove = 0;
    for (const auto& [layerCall, baseCall, prolog] : {
        std::array<std::string_view, 3>{
            "48 8D 43 30 48 89 44 24 20 44 8B 4B 28 41 B8 01 00 00 00 48 8D 54 24 30 48 8B CF E8",
            "48 8B D3 48 8B CF E8 ?? ?? ?? ?? 48 8B 43 10 48 89 44 24 30 48 8B 4B 18",
            "48 89 5C 24 10 57 48 83 EC 50 48 8B DA 48 8B F9"},
        std::array<std::string_view, 3>{
            "44 8B 4B 28 48 8D 43 30 41 B8 01 00 00 00 48 89 44 24 20 48 8D 54 24 30 48 8B CF E8",
            "48 8B DA 48 8B F9 E8 ?? ?? ?? ?? 4C 8B 4B 18 48 8B 43 10 48 89 44 24 30",
            "48 89 5C 24 08 57 48 83 EC 40 48 8B DA 48 8B F9"}})
    {
        for (const auto callSite : code.Find(layerCall))
        {
            if (code.Call(callSite + 27) != layerDrag)
                continue;
            const auto caller = code.Containing(callSite);
            if (!code.Match(caller.begin, prolog))
                continue;
            const auto bases = code.Find(baseCall, caller.begin, callSite);
            if (bases.size() != 1 || code.Call(bases.front() + 6) != move.begin)
                continue;
            if (derivedMove)
                return fail(DerivedMove);
            derivedMove = caller.begin;
        }
    }
    if (!derivedMove)
        return fail(DerivedMove);
    const auto releaseSites = code.Find("49 8D 7E 3C 48 8B 06 48 89 7C 24 30 44 89 7C 24 28 44 89 7C 24 20 41 B9 01 00 00 00 4C 8D 85 B0 00 00 00 48 8D 55 A8 48 8B CE FF 90 ?? ?? 00 00");
    if (releaseSites.size() != 1 ||
        memcmp(image + releaseSites.front() + 44, &dirtySlot, sizeof(dirtySlot)) != 0)
        return fail("FreeTransform mouse release dirty rectangle");
    const auto release = code.Containing(releaseSites.front());
    const auto refreshCalls = code.Find("49 8B 06 48 89 45 B8 49 8B 4E 08 48 89 4D C0 48 85 C9 74 0F B8 01 00 00 00 F0 0F C1 41 08 48 8B 5C 24 58 48 8B D7 48 8D 4D B8 E8",
        releaseSites.front(), release.end);
    const auto refresh = refreshCalls.size() == 1 ? code.Call(refreshCalls.front() + 42) : 0;
    const auto refreshFunction = code.Containing(refresh);
    if (!refresh || refreshFunction.begin != refresh ||
        !code.Match(refresh, "48 89 5C 24 18 48 89 74 24 20 57 48 81 EC 90 00 00 00"))
        return fail(CanvasRefresh);
    const auto invalidateCalls = code.Find("44 8D 47 02 48 8D 54 24 78 48 8B C8 E8 ?? ?? ?? ?? 90",
        refresh, refreshFunction.end);
    const auto invalidate = invalidateCalls.size() == 1 ? code.Call(invalidateCalls.front() + 12) : 0;
    if (!invalidate || code.Containing(invalidate).begin != invalidate ||
        code.Find("41 B9 01 00 00 00 4C 8D 44 24 78 48 8D 94 24 98 00 00 00 48 8B 4C 24 40 E8 ?? ?? ?? ?? 48 8D 54 24 78 48 8B CB E8",
            invalidate, code.Containing(invalidate).end).size() != 1)
        return fail("FreeTransform canvas cache and widget invalidation");

    // Resolve both blitters from the call chain that receives the two quadrilaterals.
    const auto quad = code.Find(olderDispatch ?
        "44 89 44 24 30 89 74 24 28 4C 89 6C 24 20 4C 8D 4D ?? 4C 8D 44 24 ?? 48 8D 54 24 ?? 48 8D 4C 24 ?? E8" :
        "44 89 44 24 30 44 89 74 24 28 48 8B 44 24 50 48 89 44 24 20 4C 8D 4D ?? 4C 8D 44 24 ?? 48 8D 54 24 ?? 48 8D 4C 24 ?? E8");
    const auto quadCall = quad.size() == 1 ? quad.front() + (olderDispatch ? 33 : 39) : 0;
    const auto wrapper = code.Call(quadCall);
    if (!wrapper || code.Containing(wrapper).begin != wrapper ||
        !code.Match(wrapper, "48 8B C4 48 89 58 18 48 89 50 10 48 89 48 08 56 57 41 56"))
        return fail(Wrapper);
    const auto forwards = code.Find("4C 8D 4C 24 60 48 8D 54 24 40 48 8D 4C 24 50 E8",
        wrapper, code.Containing(wrapper).end);
    const auto core = forwards.size() == 1 ? code.Call(forwards.front() + 15) : 0;
    if (!core || code.Containing(core).begin != core ||
        !code.Match(core, "40 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 B8 FC FF FF 48 81 EC 48 04 00 00"))
        return fail("FreeTransform quad core");
    const auto coreEnd = code.Containing(core).end;
    const auto nearestCalls = code.Find("E8 ?? ?? ?? ?? E9 ?? ?? ?? ?? 83 FF 03 75 ??", core, coreEnd);
    const auto linearCalls = code.Find("48 8B D3 48 8D 8D 90 00 00 00 E8 ?? ?? ?? ?? 48 8D 55 C0", core, coreEnd);
    const auto nearest = nearestCalls.size() == 1 ? code.Call(nearestCalls.front()) : 0;
    const auto linear = linearCalls.size() == 1 ? code.Call(linearCalls.front() + 10) : 0;
    if (!code.Match(nearest, "44 89 4C 24 20 44 89 44 24 18 48 89 4C 24 08 53 55 56 57 41 54 41 55 41 57 48 81 EC C0 00 00 00"))
        return fail(Nearest);
    if (!code.Match(linear, "48 89 5C 24 08 44 89 4C 24 20 44 89 44 24 18 55 56 57 41 54 41 55 41 56 41 57 48 81 EC B0 00 00 00 4C 8B E1"))
        return fail(Bilinear);

    // The 8-bit interpolation kernels write the channel count, independent of the pixel stride.
    const auto colorKernels = code.Find("83 BC 24 28 01 00 00 02 0F B6 C8 89 4C 24 30 49 8B CC 44 89 4C 24 28 "
        "44 8B CA 44 89 44 24 20 48 8B D7 4C 8B C3 75 07 E8 ?? ?? ?? ?? EB 05 E8", linear, linear + 0x300);
    const auto cubicColor = colorKernels.size() == 1 ? code.Call(colorKernels.front() + 39) : 0;
    const auto linearColor = colorKernels.size() == 1 ? code.Call(colorKernels.front() + 46) : 0;
    if (!cubicColor || !linearColor ||
        !code.Match(cubicColor + 0x2f7, "41 88 04 0B 41 FF C4 48 FF C1 44 3B A7 94 02 00 00 7C") ||
        !code.Match(linearColor + 0x7f3, "88 44 24 FF 3B B7 94 02 00 00 7C"))
        return fail("FreeTransform color channel write count");

    const auto oversample = nearestCalls.size() == 1 ? code.Call(nearestCalls.front() + 0x2a) : 0;
    if (!code.Match(oversample, "40 53 55 56 57 41 56 48 81 EC 50 01 00 00 0F 29 BC 24 20 01 00 00") ||
        code.Containing(oversample).begin != oversample)
        return fail(Oversample);

    // Confirm the sampler context, unmasked native pixel views, and exact getter semantics.
    const auto contextCalls = code.Find("44 89 6C 24 20 4C 8D 4C 24 50 4C 8D 44 24 40 48 8D 54 24 60 48 8D 8D 90 00 00 00 E8 ?? ?? ?? ?? 90 0F 28 45 D0",
        core, coreEnd);
    const auto context = contextCalls.size() == 1 ? code.Call(contextCalls.front() + 27) : 0;
    const auto viewConstructor = context ? code.Call(context + 0x37) : 0;
    if (!context ||
        !code.Match(context + 0x30, "48 8B 12 48 83 C1 08 E8 ?? ?? ?? ?? 90 48 8D 8E 40 01 00 00 49 8B 17 E8") ||
        !viewConstructor || code.Call(context + 0x47) != viewConstructor ||
        !code.Match(viewConstructor + 0x3a, "48 89 47 10 48 8B C7 48 89 5F 08") ||
        !code.Match(context + 0x4d, "0F 10 03 0F 11 86 78 02 00 00 C7 86 88 02 00 00 01 00 00 00 8B 44 24 70 89 86 8C 02 00 00") ||
        !code.Match(context + 0x95, "89 86 94 02 00 00 F6 C3 20 74 0A C7 86 94 02 00 00 03 00 00 00 49 8B 0E E8 ?? ?? ?? ?? 89 86 98 02 00 00"))
        return fail("FreeTransform sampler context");

    const auto prepareContext = code.Call(core + 0x2c3);
    if (!code.Match(prepareContext + 0x15,
        "0F 10 02 48 8B D9 4C 8D 81 78 02 00 00 48 83 C1 08 33 D2 0F 11 44 24 20 E8 ?? ?? ?? ?? 4C 8D 44 24 20 BA 01 00 00 00 48 8D 8B 40 01 00 00 E8"))
        return fail("FreeTransform prepared source and destination views");
    const auto prepareView = code.Call(prepareContext + 0x2d);
    if (!prepareView || code.Call(prepareContext + 0x43) != prepareView ||
        !code.Match(prepareView + 0x8e, "0F 10 00 0F 11 43 28"))
        return fail("FreeTransform prepared view bounds");

    const auto alpha = code.Call(nearest + 0x2c);
    const auto color = code.Call(nearest + 0x3c);
    const auto alphaPitch = code.Call(nearest + 0x4c);
    const auto colorPitch = code.Call(nearest + 0x57);
    const auto alphaBytes = code.Call(nearest + 0x66);
    const auto colorBytes = code.Call(nearest + 0x72);
    if (!code.Match(alpha, "48 8B 41 58 C3") || !code.Match(color, "48 8B 41 60 C3") ||
        !code.Match(alphaPitch, "8B 81 A0 00 00 00 C3") || !code.Match(colorPitch, "8B 81 98 00 00 00 C3") ||
        !code.Match(alphaBytes, "8B 81 9C 00 00 00 C3") || !code.Match(colorBytes, "8B 81 94 00 00 00 C3") ||
        code.Call(linear + 0x30) != alpha || code.Call(linear + 0x40) != color ||
        code.Call(linear + 0x50) != alphaPitch || code.Call(linear + 0x5b) != colorPitch ||
        code.Call(linear + 0x67) != colorBytes || code.Call(oversample + 0x43) != alpha ||
        code.Call(oversample + 0x56) != color || code.Call(oversample + 0x69) != alphaPitch ||
        code.Call(oversample + 0x74) != colorPitch)
        return fail("FreeTransform pixel plane getters");

    const auto tile = code.Call(core + 0x30a);
    if (!code.Match(tile, "48 83 EC 38 4C 8B D1 48 8D 41 28 48 89 44 24 28 45 8B C8 44 8B C2 48 83 C1 38 41 8B 42 10 49 8B 52 08"))
        return fail(SelectTile);
    const auto selectTileData = code.Call(tile + 0x26);
    if (!selectTileData ||
        !code.Match(selectTileData + 0x19c, "89 73 38 89 4B 40 8B 4B 74 03 CF 89 7B 3C 89 4B 44") ||
        !code.Match(selectTileData + 0x1e8, "44 2B 73 3C 44 2B 7B 38 41 8B C6"))
        return fail("FreeTransform tile bounds and pixel coordinates");

    const auto dimensions = code.Find(olderDispatch ?
        "E8 ?? ?? ?? ?? 48 8B CB 89 47 30 E8 ?? ?? ?? ?? 8B 4F 30 44 8B C8 89 47 34 8B 06 99 F7 F9 89 47 18" :
        "E8 ?? ?? ?? ?? 48 8B CB 89 47 28 E8 ?? ?? ?? ?? 8B 4F 28 44 8B C8 89 47 2C");
    const auto tileWidth = dimensions.size() == 1 ? code.Call(dimensions.front()) : 0;
    const auto tileHeight = dimensions.size() == 1 ? code.Call(dimensions.front() + 11) : 0;
    if (!code.Match(tileWidth, "8B 81 C0 00 00 00 C3") || !code.Match(tileHeight, "8B 81 C4 00 00 00 C3"))
        return fail("FreeTransform tile dimensions");

    const std::pair<const char*, uint32_t> entries[] = {
        {Begin, begin}, {End, end}, {Drag, baseDrag.begin}, {DerivedDrag, derivedDrag},
        {Move, move.begin}, {DerivedMove, derivedMove},
        {CanvasRefresh, refresh}, {Wrapper, wrapper}, {QuadCall, quadCall},
        {Nearest, nearest}, {Bilinear, linear}, {Oversample, oversample}, {ToolSlot, tool},
        {ToolModeInstruction, modes.front()}, {ToolSessionInstruction, sessions.front()},
        {ManipulatorModeInstruction, dragMode},
        {SelectTile, tile}, {Alpha, alpha}, {Color, color}, {AlphaPitch, alphaPitch},
        {ColorPitch, colorPitch}, {AlphaBytes, alphaBytes}, {ColorBytes, colorBytes},
        {TileWidth, tileWidth}, {TileHeight, tileHeight}
    };
    for (const auto& [name, address] : entries)
    {
        table[name] = address;
        log << "Located " << name << '\n';
    }

    // Optional timing hooks. Both affine helpers must belong to the dispatcher
    // that calls the verified quadrilateral path.
    const auto quadHelper = code.Containing(quadCall).begin;
    FunctionRange rasterDispatch{};
    for (const auto site : code.Find("4C 8B 4C 24 70 4C 8D 45 10 48 8D 55 20 ?? 8B CE E8"))
    {
        if (!quadHelper || code.Call(site + 16) != quadHelper)
            continue;
        if (rasterDispatch.begin)
        {
            rasterDispatch = {};
            break;
        }
        rasterDispatch = code.Containing(site);
    }
    if (rasterDispatch.begin)
    {
        uint32_t axisRaster = 0, rotatedRaster = 0;
        bool ambiguous = false;
        for (const auto site : code.Find("E8", rasterDispatch.begin, rasterDispatch.end))
        {
            const auto target = code.Call(site);
            if (!target || code.Containing(target).begin != target)
                continue;
            if (code.Match(target, "48 8B C4 55 53 56 57 41 54 41 55 41 56 41 57 48 8D A8 78 FE FF FF 48 81 EC 48 02 00 00 0F 29 70 A8"))
            {
                ambiguous |= axisRaster && axisRaster != target;
                axisRaster = target;
            }
            if (code.Match(target, "48 8B C4 55 53 56 57 41 54 41 55 41 56 48 8D A8 F8 FD FF FF 48 81 EC D0 02 00 00 0F 29 70 B8"))
            {
                ambiguous |= rotatedRaster && rotatedRaster != target;
                rotatedRaster = target;
            }
        }
        if (!ambiguous && axisRaster && rotatedRaster)
        {
            table[AxisRaster] = axisRaster;
            table[RotatedRaster] = rotatedRaster;
            log << "FreeTransform: verified both affine raster timing entries.\n";
        }
    }
    log << "FreeTransform: verified " << (olderDispatch ? "earlier" : "later") << " manipulator and sampler layout.\n";
    return true;
}
