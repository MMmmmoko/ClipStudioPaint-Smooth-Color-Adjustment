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
constexpr uint32_t opacityValueOffset = 0x1b4;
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
constexpr auto fullRowBoundsPattern =
    "8B 43 48 45 33 ED 89 43 68 8B 43 4C 89 43 6C 8B 43 44 89 43 64";

struct RowNameLayout
{
    const char* tests;
    const char* singleLine;
    const char* rectTranslation;
    const char* fullBounds;
    uint32_t translationCallOffset;
    uint32_t secondTestSize;
    uint32_t nameTopOffset;
    uint32_t scrollOffset;

    uint32_t PatchSize() const { return firstNameTestSize + secondTestSize + 2 * nameBranchSize; }
};

constexpr RowNameLayout nameLayouts[] = {
    {nameLayoutPattern, singleLinePattern, nameRectTranslationPattern, fullRowBoundsPattern,
        21, 6, 0x2b4, 0x87c},
    {"48 8B 45 E8 39 45 C0 0F 8D ?? ?? ?? ?? 8B 85 84 00 00 00 3B 85 8C 00 00 00 "
     "0F 8D ?? ?? ?? ?? 8B 45 5C",
     "8B 45 5C 44 8B 4D A4 41 2B C1 8B 4D 54 2B C1 99 2B C2 D1 F8 44 8D 04 08 43 8D 0C 01",
     "41 0F 10 46 60 0F 11 45 50 44 8B 85 2C 04 00 00 41 F7 D8 8B D7 F7 DA 48 8D 4D 50 E8",
     "8B 46 48 45 33 E4 89 46 68 8B 46 4C 89 46 6C 8B 46 44 89 46 64",
        27, 12, 0x54, 0x42c}
};

struct RowGates
{
    uint32_t opacity;
    uint32_t opacitySkip;
    uint32_t mode;
    uint32_t end;
    uint32_t name;
    uint32_t singleLine;
    const RowNameLayout* nameLayout;
};

struct Relays
{
    std::array<uint8_t, 224> name;
    std::array<uint8_t, 80> opacity;
    std::array<uint8_t, 64> mode;
    struct
    {
        uint8_t versionAndFlags;
        uint8_t prologSize;
        uint8_t codeCount;
        uint8_t frame;
        RUNTIME_FUNCTION parent;
    } unwind;
    RUNTIME_FUNCTION functions[3];
};

volatile LONG* enabledFlag = nullptr;

RowGates Locate(const NativeCode::Code& code)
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

    RowGates gates{opacity, opacitySkip, mode, end, 0, 0, nullptr};
    for (const auto& layout : nameLayouts)
    {
        const auto names = code.Find(layout.tests, function.begin, opacity);
        const auto translations = code.Find(layout.rectTranslation, function.begin, opacity);
        if (names.size() != 1 || translations.size() != 1 || translations.front() >= names.front() ||
            !code.Match(code.Call(translations.front() + layout.translationCallOffset),
                "01 11 44 01 41 04 01 51 08 44 01 41 0C C3") || code.Find(layout.fullBounds).size() != 1)
            continue;
        const auto name = names.front();
        const auto singleLine = code.Relative(name + firstNameTestSize, 2, nameBranchSize);
        if (singleLine > name + layout.PatchSize() && singleLine < opacity &&
            code.Relative(name + layout.PatchSize() - nameBranchSize, 2, nameBranchSize) == singleLine &&
            code.Match(singleLine, layout.singleLine))
        {
            gates.name = name;
            gates.singleLine = singleLine;
            gates.nameLayout = &layout;
            break;
        }
    }
    return gates;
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

uint8_t* BuildNameRelay(uint8_t* relay, const uint8_t* name, const uint8_t* singleLine,
    const uint8_t* flag, const RowNameLayout& layout)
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

    // Reproduce the two native tests for a second text rectangle.
    cursor = std::copy_n(name, firstNameTestSize, cursor);
    auto* oneLineWidth = branch(0x8d); // jge single line
    cursor = std::copy_n(name + firstNameTestSize + nameBranchSize, layout.secondTestSize, cursor);
    auto* oneLineHeight = branch(0x8d);
    cursor = CompareEnabled(cursor, flag);
    auto* disabled = branch(0x84); // je two lines
    emit({0x41, 0x83, 0xbe, 0xbc, 1, 0, 0, 0}); // cmp [r14+1BCh], 0
    auto* otherMode = branch(0x85);
    emit({0x41, 0x8b, 0x86, 0xb4, 1, 0, 0,     // mov eax, [r14+1B4h]
          0x2d, 0xff, 0, 0, 0, 0x83, 0xf8, 1}); // compare opacity with [255, 256]
    auto* otherOpacity = branch(0x87); // ja two lines

    const auto branchIfText = [&emit, &branch, &bind](uint8_t offset) {
        emit({0x49, 0x8b, 0x8e, offset, 1, 0, 0, 0x48, 0x85, 0xc9}); // mov rcx, [r14+offset]; test rcx,rcx
        auto* nullText = branch(0x84);
        emit({0x83, 0x79, 0x18, 0}); // cmp dword ptr [rcx+18h], 0
        auto* hasText = branch(0x8f);
        bind(nullText);
        return hasText;
    };
    auto* substituteText = branchIfText(0x88);
    auto* nameSuffix = branchIfText(0xa0);

    // Give the native single-line calculation the full row's vertical bounds.
    // The name rectangle is stack-local and already in scrolled coordinates.
    emit({0x41, 0x8b, 0x46, 0x44, 0x41, 0x8b, 0x4e, 0x4c, 0x3b, 0xc1});
    auto* invalidBounds = branch(0x8d);
    const auto frameOffset = [&cursor](uint32_t offset) {
        std::memcpy(cursor, &offset, sizeof(offset));
        cursor += sizeof(offset);
    };
    emit({0x8b, 0x95}); // mov edx, [rbp+scrollOffset]
    frameOffset(layout.scrollOffset);
    emit({0x2b, 0xc2, 0x2b, 0xca}); // remove vertical scroll from both bounds
    emit({0x89, 0x85}); // mov [rbp+nameTopOffset], eax
    frameOffset(layout.nameTopOffset);
    emit({0x89, 0x8d}); // mov [rbp+nameBottomOffset], ecx
    frameOffset(layout.nameTopOffset + 8);
    bind(oneLineWidth);
    bind(oneLineHeight);
    WriteJump(cursor, singleLine);
    cursor += gateSize;

    for (auto* fixup : {disabled, otherMode, otherOpacity, substituteText, nameSuffix, invalidBounds})
        bind(fixup);
    WriteJump(cursor, name + layout.PatchSize());
    return cursor + gateSize;
}

bool InstallGates(uint8_t* image, uint32_t imageSize, const RowGates& gates)
{
    DWORD64 unwindBase = 0;
    const auto imageBase = reinterpret_cast<uintptr_t>(image);
    const auto* parent = RtlLookupFunctionEntry(imageBase + gates.opacity, &unwindBase, nullptr);
    if (!parent || unwindBase != imageBase || parent->EndAddress <= gates.end ||
        parent->UnwindData > imageSize - 4)
        return false;

    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    auto* memory = AllocateRelays(imageBase, imageSize, system);
    if (!memory)
        return false;

    auto* relays = new (memory) Relays{};
    auto* flag = memory + system.dwPageSize;
    auto* enabled = new (flag) LONG{0};
    const auto* opacityEnd = BuildRelay(relays->opacity.data(), image + gates.opacity,
        image + gates.opacitySkip, flag, opacityValueOffset, firstFullOpacity, true);
    const auto* modeEnd = BuildRelay(relays->mode.data(), image + gates.mode,
        image + gates.end, flag, modeValueOffset, normalMode, false);

    const auto rva = [imageBase](const void* address) {
        return static_cast<DWORD>(reinterpret_cast<uintptr_t>(address) - imageBase);
    };
    relays->unwind = {0x21, 0, 0, image[parent->UnwindData + 3], *parent}; // Version 1, UNW_FLAG_CHAININFO
    DWORD relayCount = 0;
    if (gates.name)
    {
        const auto* nameEnd = BuildNameRelay(relays->name.data(), image + gates.name,
            image + gates.singleLine, flag, *gates.nameLayout);
        relays->functions[relayCount++] = {rva(relays->name.data()), rva(nameEnd), rva(&relays->unwind)};
    }
    relays->functions[relayCount++] = {rva(relays->opacity.data()), rva(opacityEnd), rva(&relays->unwind)};
    relays->functions[relayCount++] = {rva(relays->mode.data()), rva(modeEnd), rva(&relays->unwind)};

    DWORD oldProtection = 0;
    if (!VirtualProtect(memory, system.dwPageSize, PAGE_EXECUTE_READ, &oldProtection) ||
        !FlushInstructionCache(GetCurrentProcess(), memory, system.dwPageSize) ||
        !RtlAddFunctionTable(relays->functions, relayCount, imageBase))
    {
        VirtualFree(memory, 0, MEM_RELEASE);
        return false;
    }

    auto* const start = image + (gates.name ? gates.name : gates.opacity);
    const size_t span = image + gates.mode + gateSize - start;
    if (!VirtualProtect(start, span, PAGE_EXECUTE_READWRITE, &oldProtection))
    {
        RtlDeleteFunctionTable(relays->functions);
        VirtualFree(memory, 0, MEM_RELEASE);
        return false;
    }
    if (gates.name)
    {
        WriteJump(image + gates.name, relays->name.data());
        std::memset(image + gates.name + gateSize, 0x90, gates.nameLayout->PatchSize() - gateSize);
    }
    WriteJump(image + gates.opacity, relays->opacity.data());
    WriteJump(image + gates.mode, relays->mode.data());
    FlushInstructionCache(GetCurrentProcess(), start, span);
    DWORD ignored = 0;
    VirtualProtect(start, span, oldProtection, &ignored);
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
        const auto gates = Locate(code);
        if (gates.opacity && InstallGates(image, imageSize, gates))
        {
            SDL_Log("SimplifyLayerPalette: verified row drawing gates at 0x%X and 0x%X.",
                gates.opacity, gates.mode);
            if (gates.name)
                SDL_Log("SimplifyLayerPalette: verified single-line name layout at 0x%X.", gates.name);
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
