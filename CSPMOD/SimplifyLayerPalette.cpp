#include "SimplifyLayerPalette.h"
#include "CspData.h"
#include "LayerPaletteRefresh.h"
#include "NativeCode.h"

#include <Windows.h>
#include <SDL3/SDL.h>
#include <array>
#include <initializer_list>
#include <limits>
#include <new>

namespace
{
#ifdef _WIN64
constexpr uint32_t gateSize = 14;
constexpr uint32_t firstNameTestSize = 7;
constexpr uint32_t nameBranchSize = 6;
constexpr uint32_t rowBoundsOffset = 0x40;
constexpr uint32_t nameRectOffset = 0x60;
constexpr uint32_t propertyRectOffset = 0x70;
constexpr uint32_t typeIconRectOffset = 0x80;
constexpr uint32_t thumbnailRectOffset = 0xa0;
constexpr uint32_t thumbnailFlagsOffset = 0x1e4;
constexpr uint32_t opacityVisibleOffset = 0x1b0;
constexpr uint32_t opacityValueOffset = 0x1b4;
constexpr uint32_t modeVisibleOffset = 0x1b8;
constexpr uint32_t modeValueOffset = 0x1bc;
// The native row rounds the 0..256 value to an integer percent.
constexpr uint32_t firstFullOpacity = 255;
constexpr uint32_t fullOpacity = 256;
constexpr uint32_t normalMode = 0;
constexpr auto opacityGatePattern =
    "41 83 BE B0 01 00 00 00 0F 84 ?? ?? ?? ?? 48 8D 8D ?? ?? 00 00 E8";
constexpr auto opacityValuePattern =
    "BA 00 01 00 00 41 8B 8E B4 01 00 00 E8 ?? ?? ?? ?? 8B D0 48 8D 8D ?? ?? 00 00 E8";
constexpr auto modeGatePattern =
    "41 83 BE B8 01 00 00 00 0F 84 ?? ?? ?? ?? 48 8D 8D ?? ?? 00 00 E8";
constexpr auto modeValuePattern =
    "41 8B 96 BC 01 00 00 48 8D 8D ?? ?? 00 00 E8 ?? ?? ?? ?? "
    "48 8D 8D ?? ?? 00 00 E8 ?? ?? ?? ?? 85 C0 0F 8E";
constexpr auto nameLayoutPattern =
    "48 8B 45 88 39 45 98 0F 8D ?? ?? ?? ?? 8B 45 44 3B 45 4C "
    "0F 8D ?? ?? ?? ?? 8B 85 BC 02 00 00";
constexpr auto singleLinePattern =
    "8B 85 BC 02 00 00 44 8B 4D AC 41 2B C1 8B 8D B4 02 00 00 "
    "2B C1 99 2B C2 D1 F8 44 8D 04 01 43 8D 04 01";
constexpr auto nameRectTranslationPattern =
    "44 8B 85 7C 08 00 00 41 F7 D8 8B D3 F7 DA 48 8D 8D B0 02 00 00 E8";
constexpr auto translateRectPattern = "01 11 44 01 41 04 01 51 08 44 01 41 0C C3";
constexpr auto propertyIconCallPattern =
    "48 89 44 24 20 4D 8B CC 4D 8B C6 49 8B D7 49 8B CD E8 ?? ?? ?? ?? "
    "41 83 BE DC 01 00 00 00 0F 84 ?? ?? ?? ?? 41 83 BE E0 01 00 00 00";
constexpr auto typeIconSelectorPattern =
    "8B 82 D4 01 00 00 4C 8B C1 84 C0 0F 88 ?? ?? ?? ?? A8 20 0F 85 ?? ?? ?? ?? 8B 82 20 01 00 00";
constexpr auto typeIconPlacementPattern =
    "8B ?? 44 89 ?? 84 00 00 00 03 C1 B9 02 00 00 00 89 ?? 8C 00 00 00";
constexpr auto nameHitPattern =
    "44 3B 44 01 60 7C ?? 44 3B 44 01 68 7D ?? 3B 54 01 64 7C ?? 3B 54 01 6C";
constexpr auto nameEditorPattern =
    "0F 10 46 60 0F 11 45 ?? 44 8B 44 24 ?? 41 F7 D8 8B 54 24 ?? F7 DA "
    "48 8D 4D ?? E8 ?? ?? ?? ?? 0F 57 C0 0F 11 45 ?? 48 8B 07";
constexpr uint32_t nameHitSize = 26;
constexpr uint32_t editorRectLoadSize = 8;
constexpr uint32_t editorTranslateCall = 26;
constexpr uint32_t nameEditorSize = editorTranslateCall + 5;

struct RowNameLayout
{
    const char* tests;
    const char* singleLine;
    const char* rectTranslation;
    const char* fullBounds;
    uint32_t translationCallOffset;
    uint32_t secondTestSize;
    uint32_t nameTopOffset;

    uint32_t PatchSize() const { return firstNameTestSize + secondTestSize + 2 * nameBranchSize; }
};

constexpr RowNameLayout nameLayouts[] = {
    {nameLayoutPattern, singleLinePattern, nameRectTranslationPattern,
     "8B 43 48 45 33 ED 89 43 68 8B 43 4C 89 43 6C 8B 43 44 89 43 64", 21, 6, 0x2b4},
    {"48 8B 45 E8 39 45 C0 0F 8D ?? ?? ?? ?? 8B 85 84 00 00 00 3B 85 8C 00 00 00 "
     "0F 8D ?? ?? ?? ?? 8B 45 5C",
     "8B 45 5C 44 8B 4D A4 41 2B C1 8B 4D 54 2B C1 99 2B C2 D1 F8 44 8D 04 08 43 8D 0C 01",
     "41 0F 10 46 60 0F 11 45 50 44 8B 85 2C 04 00 00 41 F7 D8 8B D7 F7 DA 48 8D 4D 50 E8",
     "8B 46 48 45 33 E4 89 46 68 8B 46 4C 89 46 6C 8B 46 44 89 46 64",
        27, 12, 0x54}
};

struct NameSites
{
    const RowNameLayout* layout;
    uint32_t draw;
    uint32_t singleLine;
    uint32_t hit;
    uint32_t hitInside;
    uint32_t hitOutside;
    uint32_t editor;
};

struct RowGates
{
    uint32_t opacity;
    uint32_t opacitySkip;
    uint32_t mode;
    uint32_t end;
    NameSites name;
};

struct ChainedUnwind
{
    uint8_t versionAndFlags;
    uint8_t prologSize;
    uint8_t codeCount;
    uint8_t frame;
    RUNTIME_FUNCTION parent;
};

struct Relays
{
    std::array<uint8_t, 80> opacity;
    std::array<uint8_t, 64> mode;
    std::array<uint8_t, 128> name;
    std::array<uint8_t, 64> hit;
    std::array<uint8_t, 64> editor;
    ChainedUnwind unwind[3];
    RUNTIME_FUNCTION functions[5];
};

volatile LONG* enabledFlag = nullptr;

template<typename T>
T RowField(const uint8_t* row, uint32_t offset)
{
    T field;
    std::memcpy(&field, row + offset, sizeof(field));
    return field;
}

bool HasText(const uint8_t* row, uint32_t offset)
{
    const auto* text = RowField<const uint8_t*>(row, offset);
    return text && RowField<int>(text, 0x18) > 0;
}

bool HasArea(const RECT& rect)
{
    return rect.left < rect.right && rect.top < rect.bottom;
}

bool HasTypeIconInPropertyLine(const uint8_t* row, const RECT& properties)
{
    if (!(RowField<uint32_t>(row, thumbnailFlagsOffset) & 1))
        return false;

    // The layout can move the type icon out of the thumbnail and into the
    // first line. The text in that line starts after the relocated icon.
    const auto thumbnail = RowField<RECT>(row, thumbnailRectOffset);
    const auto icon = RowField<RECT>(row, typeIconRectOffset);
    return HasArea(thumbnail) && HasArea(icon) && icon.left >= thumbnail.right &&
        icon.top < properties.bottom && icon.bottom > properties.top;
}

int NameVerticalShift(const uint8_t* row) noexcept
{
    if (!enabledFlag || !*enabledFlag)
        return 0;

    // These bits control the icons drawn by the property renderer.
    constexpr uint32_t propertyIconBits = 0x73f;
    const auto properties = RowField<RECT>(row, propertyRectOffset);
    if (!HasArea(properties) || HasTypeIconInPropertyLine(row, properties) ||
        (RowField<uint32_t>(row, 0x1c8) & propertyIconBits) ||
        (RowField<int>(row, 0x1dc) && RowField<int>(row, 0x1e0)) ||
        HasText(row, 0x188) || HasText(row, 0x1a0))
        return 0;

    const auto opacity = RowField<uint32_t>(row, opacityValueOffset);
    if ((RowField<int>(row, opacityVisibleOffset) && (opacity < firstFullOpacity || opacity > fullOpacity)) ||
        (RowField<int>(row, modeVisibleOffset) && RowField<uint32_t>(row, modeValueOffset) != normalMode))
        return 0;

    const auto rowBounds = RowField<RECT>(row, rowBoundsOffset);
    const auto name = RowField<RECT>(row, nameRectOffset);
    const int64_t height = static_cast<int64_t>(name.bottom) - name.top;
    const int64_t available = static_cast<int64_t>(rowBounds.bottom) - rowBounds.top;
    if (!HasArea(name) || height > available || name.top < rowBounds.top || name.bottom > rowBounds.bottom)
        return 0;
    return static_cast<int>(rowBounds.top + (available - height) / 2 - name.top);
}

bool HitName(const uint8_t* row, int y, int x) noexcept
{
    const auto name = RowField<RECT>(row, nameRectOffset);
    if (x < name.left || x >= name.right)
        return false;
    const auto shift = NameVerticalShift(row);
    return y >= name.top + shift && y < name.bottom + shift;
}

void PositionNameEditor(RECT* rect, int x, int y, const uint8_t* row) noexcept
{
    const auto name = RowField<RECT>(row, nameRectOffset);
    y += NameVerticalShift(row);
    *rect = {name.left + x, name.top + y, name.right + x, name.bottom + y};
}

bool VerifyTypeIconLayout(const NativeCode::Code& code, uint32_t drawStart, uint32_t drawEnd, uint32_t fullBounds)
{
    const auto builder = code.Containing(fullBounds);
    if (!builder.begin)
        return false;
    const auto placements = code.Find(typeIconPlacementPattern, builder.begin, fullBounds);
    if (placements.size() != 1)
        return false;

    const auto layoutCalls = code.Find("48 8B ?? 49 8B ?? E8 ?? ?? ?? ?? 83 F8 FF 0F 84",
        builder.begin, placements.front());
    const auto drawCalls = code.Find("49 8B D6 49 8B CD E8", drawStart, drawEnd);
    for (const auto call : layoutCalls)
    {
        const auto selector = code.Call(call + 6);
        if (code.Match(selector, typeIconSelectorPattern) &&
            std::count_if(drawCalls.begin(), drawCalls.end(), [&](uint32_t drawCall) {
                return code.Call(drawCall + 6) == selector;
            }) == 1)
            return true;
    }
    return false;
}

NameSites LocateName(const NativeCode::Code& code, const uint8_t* image,
    const NativeCode::FunctionRange& draw, uint32_t opacity)
{
    const auto iconCalls = code.Find(propertyIconCallPattern, draw.begin, opacity);
    const auto hits = code.Find(nameHitPattern);
    const auto editors = code.Find(nameEditorPattern);
    if (iconCalls.size() != 1 || hits.size() != 1 || editors.size() != 1)
        return {};
    const auto iconDrawEntry = code.Call(iconCalls.front() + 17);
    const auto iconDraw = code.Containing(iconDrawEntry);
    if (!iconDrawEntry || iconDraw.begin != iconDrawEntry ||
        (code.Find("45 8B 90 C8 01 00 00", iconDraw.begin, iconDraw.end).size() != 1 &&
         code.Find("41 8B 88 C8 01 00 00", iconDraw.begin, iconDraw.end).size() != 1))
        return {};

    const auto hit = hits.front();
    const auto editor = editors.front();
    const auto hitFunction = code.Containing(hit);
    const auto editorFunction = code.Containing(editor);
    if (!hitFunction.begin || hitFunction.end - hit < nameHitSize ||
        (!code.Match(hit - 7, "48 69 CF 10 02 00 00") && !code.Match(hit - 7, "48 69 CD 10 02 00 00")) ||
        !editorFunction.begin || editorFunction.end - editor <= nameEditorSize ||
        image[editor + 7] != image[editor + 25] || image[editor + 12] != image[editor + 19] + 4)
        return {};

    // The mouse handler records the hit flags and invokes the inline editor on a name double-click.
    const auto hitCalls = code.Find("48 8B D3 48 8B CE E8 ?? ?? ?? ?? 89 86 E4 02 00 00 A8 01");
    unsigned handlers = 0;
    for (const auto call : hitCalls)
    {
        if (code.Call(call + 6) != hitFunction.begin)
            continue;
        const auto handler = code.Containing(call);
        if (!handler.begin)
            continue;
        for (const auto rename : code.Find("8B 96 08 03 00 00 48 8B CE E8 ?? ?? ?? ?? E9", call, handler.end))
            handlers += code.Call(rename + 9) == editorFunction.begin;
    }
    if (handlers != 1)
        return {};

    const auto shortTarget = [image, hit](uint32_t offset) {
        return hit + offset + 2 + static_cast<int8_t>(image[hit + offset + 1]);
    };
    const auto outside = shortTarget(5);
    const bool fallsThroughOnHit = code.Match(hit + 24, "7D ?? 8B EB 41 8B C6 83 CD 40");
    const auto inside = fallsThroughOnHit ? hit + nameHitSize : shortTarget(24);
    if (outside != shortTarget(12) || outside != shortTarget(18) ||
        outside >= hitFunction.end || inside >= hitFunction.end ||
        outside < hit + nameHitSize || inside < hit + nameHitSize ||
        (fallsThroughOnHit ? outside != shortTarget(24) || !code.Match(outside, "8B EB 33 C0 83 CD 40") :
         !code.Match(hit + 24, "7C 03 45 33 E4 45 85 E4 74 ?? 83 CF 40") || outside != hit + nameHitSize))
        return {};

    for (const auto& layout : nameLayouts)
    {
        const auto names = code.Find(layout.tests, draw.begin, opacity);
        const auto translations = code.Find(layout.rectTranslation, draw.begin, opacity);
        const auto bounds = code.Find(layout.fullBounds);
        const auto translate = code.Call(editor + editorTranslateCall);
        if (names.size() != 1 || translations.size() != 1 || translations.front() >= names.front() ||
            code.Call(translations.front() + layout.translationCallOffset) != translate ||
            !code.Match(translate, translateRectPattern) || bounds.size() != 1 ||
            !VerifyTypeIconLayout(code, draw.begin, opacity, bounds.front()))
            continue;
        const auto name = names.front();
        const auto singleLine = code.Relative(name + firstNameTestSize, 2, nameBranchSize);
        if (singleLine > name + layout.PatchSize() && singleLine < opacity &&
            code.Relative(name + layout.PatchSize() - nameBranchSize, 2, nameBranchSize) == singleLine &&
            code.Match(singleLine, layout.singleLine))
            return {&layout, name, singleLine, hit, inside, outside, editor};
    }
    return {};
}

RowGates Locate(const NativeCode::Code& code, const uint8_t* image)
{
    const auto opacityGates = code.Find(opacityGatePattern);
    if (opacityGates.size() != 1)
        return {};

    const auto opacity = opacityGates.front();
    const auto function = code.Containing(opacity);
    const auto opacitySkip = code.Relative(opacity, 10, gateSize);
    auto mode = opacitySkip;
    if (code.Match(opacitySkip, "44 8B 6D 94"))
        mode += 4; // Preserve the native restoration of the row's text position.
    if (!function.begin || opacitySkip <= opacity || mode >= function.end || !code.Match(mode, modeGatePattern))
        return {};

    const auto end = code.Relative(mode, 10, gateSize);
    if (end <= mode || end >= function.end ||
        (!code.Match(end, "48 8B 9D 78 01 00 00 BF FF FF FF FF") &&
         !code.Match(end, "48 8B 5D 48 BF FF FF FF FF 48 85 DB")))
        return {};

    const auto opacityValues = code.Find(opacityValuePattern, opacity, opacitySkip);
    const auto modeValues = code.Find(modeValuePattern, mode, end);
    if (opacityValues.size() != 1 || modeValues.size() != 1 ||
        !code.Match(code.Call(opacityValues.front() + 12), "6B C1 64") ||
        !code.Match(code.Call(modeValues.front() + 14), "48 89 5C 24 08 57 48 83 EC 30 48 8B F9"))
        return {};

    return {opacity, opacitySkip, mode, end, LocateName(code, image, function, opacity)};
}

uint8_t* AllocateRelays(uintptr_t imageBase, size_t imageSize, const SYSTEM_INFO& system)
{
    const uintptr_t alignment = system.dwAllocationGranularity;
    const uintptr_t size = 2 * system.dwPageSize;
    const uintptr_t limit = imageBase + (std::numeric_limits<uint32_t>::max)() - size;
    uintptr_t address = (imageBase + imageSize + alignment - 1) & ~(alignment - 1);
    // Dynamic unwind entries use the host image base for the chained function record.
    while (address <= limit)
    {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)))
            break;
        const auto end = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
        if (region.State == MEM_FREE && end - address >= size)
        {
            if (auto* memory = VirtualAlloc(reinterpret_cast<void*>(address), size,
                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
                return static_cast<uint8_t*>(memory);
        }
        address = (end + alignment - 1) & ~(alignment - 1);
    }
    return nullptr;
}

void WriteJump(uint8_t* output, const uint8_t* target)
{
    const uint8_t indirectJump[] = {0xff, 0x25, 0, 0, 0, 0};
    std::memcpy(output, indirectJump, sizeof(indirectJump));
    std::memcpy(output + sizeof(indirectJump), &target, sizeof(target));
}

uint8_t* CompareEnabled(uint8_t* output, const uint8_t* flag)
{
    const uint8_t comparison[] = {0x83, 0x3d, 0, 0, 0, 0, 0}; // cmp dword ptr [rip+disp32], 0
    const auto displacement = static_cast<int32_t>(
        reinterpret_cast<uintptr_t>(flag) - reinterpret_cast<uintptr_t>(output + sizeof(comparison)));
    std::memcpy(output, comparison, sizeof(comparison));
    std::memcpy(output + 2, &displacement, sizeof(displacement));
    return output + sizeof(comparison);
}

uint8_t* BuildRelay(uint8_t* relay, const uint8_t* gate, const uint8_t* skip,
    const uint8_t* flag, uint32_t valueOffset, uint32_t hideValue, bool opacity)
{
    // Retain the native cmp and both of its destinations. No registers or stack
    // slots are touched by the added predicates.
    std::memcpy(relay, gate, 8);
    auto* cursor = relay + 8;
    const auto branch = [&cursor](uint8_t opcode) {
        *cursor++ = opcode;
        return cursor++;
    };
    auto* nativeSkip = branch(0x74); // je skip
    cursor = CompareEnabled(cursor, flag);
    auto* disabled = branch(0x74); // je continue

    const auto compareValue = [&cursor, valueOffset](uint32_t value) {
        *cursor++ = 0x41; // cmp dword ptr [r14+disp32], imm32
        *cursor++ = 0x81;
        *cursor++ = 0xbe;
        std::memcpy(cursor, &valueOffset, sizeof(valueOffset));
        cursor += sizeof(valueOffset);
        std::memcpy(cursor, &value, sizeof(value));
        cursor += sizeof(value);
    };
    compareValue(hideValue);
    auto* hide = branch(0x74); // je skip
    uint8_t* hideFull = nullptr;
    if (opacity)
    {
        compareValue(fullOpacity);
        hideFull = branch(0x74);
    }

    *disabled = static_cast<uint8_t>(cursor - (disabled + 1));
    WriteJump(cursor, gate + gateSize);
    cursor += gateSize;
    *nativeSkip = static_cast<uint8_t>(cursor - (nativeSkip + 1));
    *hide = static_cast<uint8_t>(cursor - (hide + 1));
    if (hideFull)
        *hideFull = static_cast<uint8_t>(cursor - (hideFull + 1));
    WriteJump(cursor, skip);
    return cursor + gateSize;
}

uint8_t* WriteCall(uint8_t* output, uintptr_t target)
{
    const uint8_t moveTarget[] = {0x48, 0xb8}; // mov rax, imm64
    const uint8_t call[] = {0xff, 0xd0};
    std::memcpy(output, moveTarget, sizeof(moveTarget));
    std::memcpy(output + sizeof(moveTarget), &target, sizeof(target));
    std::memcpy(output + sizeof(moveTarget) + sizeof(target), call, sizeof(call));
    return output + sizeof(moveTarget) + sizeof(target) + sizeof(call);
}

uint8_t* BuildNameRelay(uint8_t* relay, const uint8_t* name, const uint8_t* singleLine, const RowNameLayout& layout)
{
    auto* cursor = relay;
    const auto emit = [&cursor](std::initializer_list<uint8_t> bytes) {
        cursor = std::copy(bytes.begin(), bytes.end(), cursor);
    };
    const auto branch = [&cursor, &emit](uint8_t opcode) {
        emit({0x0f, opcode, 0, 0, 0, 0});
        return cursor - 4;
    };
    const auto bind = [&cursor](uint8_t* fixup) {
        const auto displacement = static_cast<int32_t>(cursor - (fixup + 4));
        std::memcpy(fixup, &displacement, sizeof(displacement));
    };

    // Retain the native single-line path when there is no property rectangle.
    cursor = std::copy_n(name, firstNameTestSize, cursor);
    auto* oneLineWidth = branch(0x8d);
    cursor = std::copy_n(name + firstNameTestSize + nameBranchSize, layout.secondTestSize, cursor);
    auto* oneLineHeight = branch(0x8d);

    // The x bounds can be live in r10/r11. Save them above the helper's home
    // space in the outgoing argument slots that the text draw overwrites.
    emit({0x4c, 0x89, 0x54, 0x24, 0x20, 0x4c, 0x89, 0x5c, 0x24, 0x28,
          0x49, 0x8b, 0xce}); // mov rcx, r14 (row)
    cursor = WriteCall(cursor, reinterpret_cast<uintptr_t>(&NameVerticalShift));
    emit({0x4c, 0x8b, 0x54, 0x24, 0x20, 0x4c, 0x8b, 0x5c, 0x24, 0x28, 0x85, 0xc0});
    auto* noShift = branch(0x84);

    // The rectangle has already been translated to viewport coordinates.
    for (const uint32_t offset : {layout.nameTopOffset, layout.nameTopOffset + 8})
    {
        emit({0x01, 0x85}); // add [rbp + disp32], eax
        std::memcpy(cursor, &offset, sizeof(offset));
        cursor += sizeof(offset);
    }
    bind(oneLineWidth);
    bind(oneLineHeight);
    WriteJump(cursor, singleLine);
    cursor += gateSize;

    bind(noShift);
    WriteJump(cursor, name + layout.PatchSize());
    return cursor + gateSize;
}

uint8_t* BuildHitRelay(uint8_t* relay, const uint8_t* inside, const uint8_t* outside)
{
    const uint8_t row[] = {0x48, 0x8d, 0x0c, 0x01}; // lea rcx, [rcx+rax]; y/x already in edx/r8d
    auto* cursor = std::copy(std::begin(row), std::end(row), relay);
    cursor = WriteCall(cursor, reinterpret_cast<uintptr_t>(&HitName));
    const uint8_t branch[] = {0x84, 0xc0, 0x74, gateSize}; // test al, al; jz outside
    cursor = std::copy(std::begin(branch), std::end(branch), cursor);
    WriteJump(cursor, inside);
    WriteJump(cursor + gateSize, outside);
    return cursor + 2 * gateSize;
}

uint8_t* BuildEditorRelay(uint8_t* relay, const uint8_t* editor)
{
    // Reuse the native setup for the destination and scroll offsets.
    auto* cursor = std::copy(editor + editorRectLoadSize, editor + editorTranslateCall, relay);
    const uint8_t row[] = {0x4c, 0x8b, 0xce}; // mov r9, rsi
    cursor = std::copy(std::begin(row), std::end(row), cursor);
    cursor = WriteCall(cursor, reinterpret_cast<uintptr_t>(&PositionNameEditor));
    WriteJump(cursor, editor + nameEditorSize);
    return cursor + gateSize;
}

struct Patch
{
    uint8_t* site;
    size_t size;
    const uint8_t* relay;
    DWORD protection;
};

bool InstallGates(uint8_t* image, uint32_t imageSize, const RowGates& gates)
{
    const auto imageBase = reinterpret_cast<uintptr_t>(image);
    const auto parentAt = [imageBase, imageSize](uint32_t site) -> const RUNTIME_FUNCTION* {
        DWORD64 unwindBase = 0;
        const auto* parent = RtlLookupFunctionEntry(imageBase + site, &unwindBase, nullptr);
        return parent && unwindBase == imageBase && parent->UnwindData <= imageSize - 4 ? parent : nullptr;
    };
    const auto* draw = parentAt(gates.opacity);
    if (!draw || draw->EndAddress <= gates.end)
        return false;

    const auto& name = gates.name;
    const auto* hit = name.layout ? parentAt(name.hit) : nullptr;
    const auto* editor = name.layout ? parentAt(name.editor) : nullptr;
    if (name.layout && (!hit || !editor || draw->BeginAddress > name.draw ||
        hit->EndAddress <= (std::max)(name.hitInside, name.hitOutside) ||
        editor->EndAddress <= name.editor + nameEditorSize))
        return false;

    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    auto* memory = AllocateRelays(imageBase, imageSize, system);
    if (!memory)
        return false;

    auto* relays = new (memory) Relays{};
    auto* flag = memory + system.dwPageSize;
    auto* enabled = new (flag) LONG{0};
    const auto rva = [imageBase](const void* address) {
        return static_cast<DWORD>(reinterpret_cast<uintptr_t>(address) - imageBase);
    };
    const auto chain = [image](const RUNTIME_FUNCTION& parent) -> ChainedUnwind {
        return {0x21, 0, 0, image[parent.UnwindData + 3], parent}; // Version 1, UNW_FLAG_CHAININFO
    };
    Patch patches[5]{};
    DWORD count = 0;
    const auto add = [&](uint32_t site, uint32_t size, const uint8_t* relay, const uint8_t* relayEnd,
        const ChainedUnwind& unwind) {
        patches[count] = {image + site, size, relay, 0};
        relays->functions[count++] = {rva(relay), rva(relayEnd), rva(&unwind)};
    };

    relays->unwind[0] = chain(*draw);
    const auto* opacityEnd = BuildRelay(relays->opacity.data(), image + gates.opacity,
        image + gates.opacitySkip, flag, opacityValueOffset, firstFullOpacity, true);
    add(gates.opacity, gateSize, relays->opacity.data(), opacityEnd, relays->unwind[0]);
    const auto* modeEnd = BuildRelay(relays->mode.data(), image + gates.mode,
        image + gates.end, flag, modeValueOffset, normalMode, false);
    add(gates.mode, gateSize, relays->mode.data(), modeEnd, relays->unwind[0]);

    if (name.layout)
    {
        const auto* nameEnd = BuildNameRelay(relays->name.data(), image + name.draw,
            image + name.singleLine, *name.layout);
        add(name.draw, name.layout->PatchSize(), relays->name.data(), nameEnd, relays->unwind[0]);
        relays->unwind[1] = chain(*hit);
        const auto* hitEnd = BuildHitRelay(relays->hit.data(), image + name.hitInside, image + name.hitOutside);
        add(name.hit, nameHitSize, relays->hit.data(), hitEnd, relays->unwind[1]);
        relays->unwind[2] = chain(*editor);
        const auto* editorEnd = BuildEditorRelay(relays->editor.data(), image + name.editor);
        add(name.editor, nameEditorSize, relays->editor.data(), editorEnd, relays->unwind[2]);
    }

    DWORD oldProtection = 0;
    if (!VirtualProtect(memory, system.dwPageSize, PAGE_EXECUTE_READ, &oldProtection) ||
        !FlushInstructionCache(GetCurrentProcess(), memory, system.dwPageSize) ||
        !RtlAddFunctionTable(relays->functions, count, imageBase))
    {
        VirtualFree(memory, 0, MEM_RELEASE);
        return false;
    }

    // Prepare every write before changing any site. Restore permissions in
    // reverse order because multiple sites can share a page.
    DWORD writable = 0;
    for (; writable < count; ++writable)
    {
        auto& patch = patches[writable];
        if (!VirtualProtect(patch.site, patch.size, PAGE_EXECUTE_READWRITE, &patch.protection))
            break;
    }
    const bool installed = writable == count;
    if (installed)
    {
        for (DWORD i = 0; i < count; ++i)
        {
            const auto& patch = patches[i];
            WriteJump(patch.site, patch.relay);
            std::memset(patch.site + gateSize, 0x90, patch.size - gateSize);
            FlushInstructionCache(GetCurrentProcess(), patch.site, patch.size);
        }
    }
    while (writable)
    {
        const auto& patch = patches[--writable];
        DWORD ignored = 0;
        VirtualProtect(patch.site, patch.size, patch.protection, &ignored);
    }
    if (!installed)
    {
        RtlDeleteFunctionTable(relays->functions);
        VirtualFree(memory, 0, MEM_RELEASE);
        return false;
    }
    enabledFlag = enabled;
    return true;
}
#endif
}

void SimplifyLayerPalette::Install()
{
#ifdef _WIN64
    auto* image = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!image || Available())
        return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto& nt = *reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
    const uint32_t imageSize = nt.OptionalHeader.SizeOfImage;
    const auto& unwind = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!unwind.VirtualAddress || unwind.VirtualAddress >= imageSize ||
        unwind.Size > imageSize - unwind.VirtualAddress || !unwind.Size ||
        unwind.Size % sizeof(NativeCode::FunctionRange))
        return;

    const auto* sections = IMAGE_FIRST_SECTION(&nt);
    for (unsigned index = 0; index < nt.FileHeader.NumberOfSections; ++index)
    {
        const auto& section = sections[index];
        if (std::memcmp(section.Name, ".text\0\0", sizeof(section.Name)) != 0 ||
            section.VirtualAddress >= imageSize)
            continue;
        const auto size = (std::min)({section.Misc.VirtualSize, section.SizeOfRawData,
            static_cast<DWORD>(imageSize - section.VirtualAddress)});
        const NativeCode::Code code(image, imageSize, section.VirtualAddress, size,
            reinterpret_cast<const NativeCode::FunctionRange*>(image + unwind.VirtualAddress),
            unwind.Size / sizeof(NativeCode::FunctionRange));
        auto gates = Locate(code, image);
        if (gates.name.layout && !InstallGates(image, imageSize, gates))
            gates.name = {};
        if (gates.opacity && (Available() || InstallGates(image, imageSize, gates)))
        {
            SDL_Log("SimplifyLayerPalette: verified row drawing gates at 0x%X and 0x%X.",
                gates.opacity, gates.mode);
            if (gates.name.layout)
                SDL_Log("SimplifyLayerPalette: verified name drawing, hit test and editor at 0x%X, 0x%X and 0x%X.",
                    gates.name.draw, gates.name.hit, gates.name.editor);
            else
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "SimplifyLayerPalette: centered name layout unavailable.");
            LayerPaletteRefresh::Install(image, imageSize, code, code.Containing(gates.opacity).begin);
            return;
        }
        break;
    }
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "SimplifyLayerPalette: row drawing gates unavailable.");
#endif
}

bool SimplifyLayerPalette::Available()
{
#ifdef _WIN64
    return enabledFlag != nullptr;
#else
    return false;
#endif
}

void SimplifyLayerPalette::SetEnabled(bool enabled)
{
#ifdef _WIN64
    const LONG value = enabled ? 1 : 0;
    if (!enabledFlag || InterlockedExchange(enabledFlag, value) == value)
        return;
    SDL_Log("SimplifyLayerPalette: %s.", enabled ? "enabled" : "disabled");
    if (const auto window = reinterpret_cast<HWND>(CspData::GetNativeWindowHandle());
        window && !LayerPaletteRefresh::Request(window))
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
#endif
}
