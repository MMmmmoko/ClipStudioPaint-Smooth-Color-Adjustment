#include "LayerPaletteRefresh.h"
#include "CspData.h"
#include "NativeCode.h"

#include <SDL3/SDL.h>

namespace
{
#ifdef _WIN64
constexpr auto drawRowCallPattern =
    "4D 8B C7 49 8B D4 49 8B CD E8 ?? ?? ?? ?? EB 04 8B 7C 24 74";
constexpr auto drawRowCallWithRestore =
    "4C 8B C7 49 8B D6 49 8B CD E8 ?? ?? ?? ?? 0F 10 07 0F 11 85 ?? ?? 00 00";
constexpr auto resetHoverPattern =
    "48 8D 54 24 20 E8 ?? ?? ?? ?? 48 8B D3 48 8B C8 E8 ?? ?? ?? ?? "
    "83 BF 50 03 00 00 FF 74 ?? 48 8B CF C7 87 50 03 00 00 FF FF FF FF E8";
constexpr auto viewSelfPattern =
    "45 33 D2 4C 8B C9 4C 89 12 4C 8B 41 20 4C 89 42 08 4D 85 C0 74 ?? 41 8B 40 08";
constexpr auto invalidatePattern =
    "48 89 5C 24 10 48 89 7C 24 18 55 48 8D 6C 24 A9 48 81 EC A0 00 00 00";
constexpr auto invalidateParentPattern =
    "48 8B 4D D7 48 8B 01 48 8D 55 27 FF 90 A8 02 00 00";

using Draw = void (*)(void*, void*);
using Invalidate = void (*)(void*);
using ControlOperation = void (*)(void*);

struct ViewReference
{
    void* object;
    uint8_t* control;
};

Draw originalDraw = nullptr;
Invalidate invalidate = nullptr;
std::vector<ViewReference> layerLists;

bool IsHostThread(HWND host)
{
    return host && GetWindowThreadProcessId(host, nullptr) == GetCurrentThreadId();
}

volatile LONG* StrongCount(const ViewReference& view)
{
    return reinterpret_cast<volatile LONG*>(view.control + 8);
}

volatile LONG* WeakCount(const ViewReference& view)
{
    return reinterpret_cast<volatile LONG*>(view.control + 12);
}

void ReleaseWeak(const ViewReference& view)
{
    if (InterlockedDecrement(WeakCount(view)) == 0)
        (*reinterpret_cast<ControlOperation**>(view.control))[2](view.control);
}

bool Lock(const ViewReference& view)
{
    auto* count = StrongCount(view);
    for (LONG strong = InterlockedCompareExchange(count, 0, 0); strong > 0;)
    {
        const LONG previous = InterlockedCompareExchange(count, strong + 1, strong);
        if (previous == strong)
            return true;
        strong = previous;
    }
    return false;
}

void ReleaseStrong(const ViewReference& view)
{
    if (InterlockedDecrement(StrongCount(view)) == 0)
    {
        (*reinterpret_cast<ControlOperation**>(view.control))[1](view.control);
        ReleaseWeak(view);
    }
}

void DrawLayerList(void* view, void* paint)
{
    if (IsHostThread(reinterpret_cast<HWND>(CspData::GetNativeWindowHandle())))
    {
        // PWView's native shared-from-this routine promotes the weak reference
        // at +0x18/+0x20. Keep a weak reference so closing a panel can destroy it.
        ViewReference reference{};
        std::memcpy(&reference, static_cast<const uint8_t*>(view) + 0x18, sizeof(reference));
        if (reference.object == view && reference.control)
        {
            const auto found = std::find_if(layerLists.begin(), layerLists.end(), [&](const auto& known) {
                return known.control == reference.control && known.object == reference.object;
            });
            if (found == layerLists.end())
            {
                const auto expired = std::remove_if(layerLists.begin(), layerLists.end(), [](const auto& known) {
                    if (InterlockedCompareExchange(StrongCount(known), 0, 0) != 0)
                        return false;
                    ReleaseWeak(known);
                    return true;
                });
                layerLists.erase(expired, layerLists.end());
                layerLists.push_back(reference);
                InterlockedIncrement(WeakCount(reference));
            }
        }
    }
    originalDraw(view, paint);
}

struct RefreshLocation
{
    uint32_t drawSlot = 0;
    uint32_t invalidate = 0;
};

RefreshLocation LocateRefresh(const uint8_t* image, uintptr_t runtimeBase, uint32_t dataRva,
    uint32_t dataSize, const NativeCode::Code& code, uint32_t rowDraw)
{
    auto drawCalls = code.Find(drawRowCallPattern);
    const auto callsWithRestore = code.Find(drawRowCallWithRestore);
    drawCalls.insert(drawCalls.end(), callsWithRestore.begin(), callsWithRestore.end());
    drawCalls.erase(std::remove_if(drawCalls.begin(), drawCalls.end(), [&](auto call) {
        return code.Call(call + 9) != rowDraw;
    }), drawCalls.end());
    const auto hoverResets = code.Find(resetHoverPattern);
    if (drawCalls.size() != 1 || hoverResets.size() != 1)
        return {};

    const uint32_t draw = code.Containing(drawCalls.front()).begin;
    const uint32_t reset = code.Containing(hoverResets.front()).begin;
    const uint32_t refresh = code.Call(hoverResets.front() + 43);
    const uint32_t getSelf = code.Call(hoverResets.front() + 5);
    if (!draw || !reset || code.Containing(refresh).begin != refresh ||
        (!code.Match(getSelf, viewSelfPattern) &&
         !code.Match(getSelf, "48 83 EC 18 45 33 D2 4C 8B C9 4C 89 12 4C 8B 41 20 4C 89 42 08")) ||
        (!code.Match(refresh, invalidatePattern) &&
         !code.Match(refresh, "48 89 5C 24 10 48 89 74 24 18 57 48 81 EC 80 00 00 00 0F 29 74 24 70")))
        return {};

    const auto refreshRange = code.Containing(refresh);
    const auto framedParent = code.Find(invalidateParentPattern, refreshRange.begin, refreshRange.end);
    const auto stackParent = code.Find("48 8B 01 48 8D 54 24 30 FF 90 A8 02 00 00", refreshRange.begin, refreshRange.end);
    if (framedParent.size() + stackParent.size() != 1)
        return {};

    // URLayerListView draws at slot 45 and clears its hover state at slot 52.
    // Both procedures must belong to the same native vtable.
    constexpr uint32_t slotDistance = 7 * sizeof(uintptr_t);
    uint32_t drawSlot = 0;
    for (uint32_t offset = 0; offset + slotDistance + sizeof(uintptr_t) <= dataSize; offset += sizeof(uintptr_t))
    {
        uintptr_t candidate = 0;
        std::memcpy(&candidate, image + dataRva + offset, sizeof(candidate));
        if (candidate != runtimeBase + draw)
            continue;
        std::memcpy(&candidate, image + dataRva + offset + slotDistance, sizeof(candidate));
        if (candidate != runtimeBase + reset)
            continue;
        if (drawSlot)
            return {};
        drawSlot = dataRva + offset;
    }
    return {drawSlot, refresh};
}
#endif
}

void LayerPaletteRefresh::Install(uint8_t* image, uint32_t imageSize, const NativeCode::Code& code, uint32_t rowDraw)
{
#ifdef _WIN64
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto& nt = *reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
    const auto* sections = IMAGE_FIRST_SECTION(&nt);
    for (unsigned index = 0; index < nt.FileHeader.NumberOfSections; ++index)
    {
        const auto& section = sections[index];
        if (std::memcmp(section.Name, ".rdata\0", sizeof(section.Name)) != 0 ||
            section.VirtualAddress >= imageSize || section.VirtualAddress % sizeof(void*))
            continue;
        const auto size = (std::min)({section.Misc.VirtualSize, section.SizeOfRawData,
            static_cast<DWORD>(imageSize - section.VirtualAddress)});
        const auto location = LocateRefresh(image, reinterpret_cast<uintptr_t>(image),
            section.VirtualAddress, size, code, rowDraw);
        if (location.drawSlot)
        {
            auto* slot = reinterpret_cast<void* volatile*>(image + location.drawSlot);
            DWORD oldProtection = 0;
            if (VirtualProtect(image + location.drawSlot, sizeof(void*), PAGE_READWRITE, &oldProtection))
            {
                originalDraw = reinterpret_cast<Draw>(*slot);
                invalidate = reinterpret_cast<Invalidate>(image + location.invalidate);
                InterlockedExchangePointer(slot, reinterpret_cast<void*>(&DrawLayerList));
                DWORD ignored = 0;
                VirtualProtect(image + location.drawSlot, sizeof(void*), oldProtection, &ignored);
                SDL_Log("LayerPaletteRefresh: verified draw slot at 0x%X and invalidation at 0x%X.",
                    location.drawSlot, location.invalidate);
                return;
            }
        }
        break;
    }
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "LayerPaletteRefresh: native refresh unavailable.");
#endif
}

bool LayerPaletteRefresh::Request(HWND host)
{
#ifdef _WIN64
    if (!invalidate || !IsHostThread(host))
        return false;

    // Hold each view during the call. A native refresh can invoke the draw
    // callback, which may change the tracking list.
    std::vector<ViewReference> live;
    live.reserve(layerLists.size());
    const auto expired = std::remove_if(layerLists.begin(), layerLists.end(), [&](const auto& view) {
        if (Lock(view))
        {
            live.push_back(view);
            return false;
        }
        ReleaseWeak(view);
        return true;
    });
    layerLists.erase(expired, layerLists.end());
    for (const auto& view : live)
    {
        invalidate(view.object);
        ReleaseStrong(view);
    }
    if (!live.empty())
    {
        SDL_Log("LayerPaletteRefresh: invalidated %u layer list view(s).",
            static_cast<unsigned>(live.size()));
        return true;
    }
#endif
    return false;
}
