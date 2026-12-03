#include "TimeLapseExport.h"
#include "AddressTable.h"
#include "CSPMOD.h"
#include "DUI/Dialog/TimeLapseExport_Dlg.h"
#include "../Common/AddressGenerator/TimeLapseExportSignatures.h"

#include <codecapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <array>
#include <cstddef>
#include <cstring>

#pragma comment(lib, "mfuuid.lib")

namespace
{
struct NativeDuration
{
    void* vtable;
    int64_t nanoseconds;
};
static_assert(offsetof(NativeDuration, nanoseconds) == 8);

using CopyDuration = NativeDuration* (*)(void*, const NativeDuration*);
CopyDuration copyDuration = nullptr;

constexpr uintptr_t durationEngagedOffset = 0x88;
constexpr uintptr_t durationObjectOffset = 0x90;
constexpr uintptr_t durationValueOffset = 0x98;
constexpr uintptr_t videoSizeOffset = 0xa0;

#ifdef _WIN64
std::array<const void*, 2> writerReturnAddresses{};

constexpr UINT32 RequiredH264Level(UINT32 width, UINT32 height,
    UINT32 fpsNumerator, UINT32 fpsDenominator, UINT32 bitrate)
{
    if (!width || !height || !fpsNumerator || !fpsDenominator)
        return 0;

    const auto columns = (static_cast<uint64_t>(width) + 15) / 16;
    const auto rows = (static_cast<uint64_t>(height) + 15) / 16;
    const auto frame = columns * rows;
    const auto fits = [&](uint64_t maxFrame, uint64_t maxRate, UINT32 maxBitrate) {
        return frame <= maxFrame && columns * columns <= 8 * maxFrame &&
            rows * rows <= 8 * maxFrame && frame * fpsNumerator <= maxRate * fpsDenominator &&
            bitrate <= maxBitrate;
    };
    if (fits(36864, 2073600, 240000000))
        return 0;
    if (fits(139264, 4177920, 240000000))
        return eAVEncH264VLevel6;
    if (fits(139264, 8355840, 480000000))
        return eAVEncH264VLevel6_1;
    if (fits(139264, 16711680, 800000000))
        return eAVEncH264VLevel6_2;
    return 0;
}

static_assert(RequiredH264Level(3072, 3072, 30, 1, 16000000) == 0);
static_assert(RequiredH264Level(3074, 3072, 30, 1, 16000000) == 60);
static_assert(RequiredH264Level(7680, 4320, 30, 1, 16000000) == 60);
static_assert(RequiredH264Level(7680, 4320, 60000, 1001, 16000000) == 61);
static_assert(RequiredH264Level(7680, 4320, 120, 1, 16000000) == 62);
static_assert(RequiredH264Level(8192, 8192, 30, 1, 16000000) == 0);

bool CalledByTimeLapseWriter()
{
    void* frames[16];
    const auto count = CaptureStackBackTrace(0, 16, frames, nullptr);
    for (USHORT i = 0; i < count; ++i)
    {
        if (frames[i] == writerReturnAddresses[0] || frames[i] == writerReturnAddresses[1])
            return true;
    }
    return false;
}

void SetRequiredH264Level(IMFMediaType* mediaType)
{
    GUID subtype{};
    UINT64 frameSize = 0;
    UINT64 frameRate = 0;
    if (FAILED(mediaType->GetGUID(MF_MT_SUBTYPE, &subtype)) || subtype != MFVideoFormat_H264 ||
        FAILED(mediaType->GetUINT64(MF_MT_FRAME_SIZE, &frameSize)) ||
        FAILED(mediaType->GetUINT64(MF_MT_FRAME_RATE, &frameRate)))
        return;

    UINT32 bitrate = 0;
    mediaType->GetUINT32(MF_MT_AVG_BITRATE, &bitrate);
    const auto width = static_cast<UINT32>(frameSize >> 32);
    const auto height = static_cast<UINT32>(frameSize);
    const auto fpsNumerator = static_cast<UINT32>(frameRate >> 32);
    const auto fpsDenominator = static_cast<UINT32>(frameRate);
    const auto level = RequiredH264Level(width, height, fpsNumerator, fpsDenominator, bitrate);
    if (!level || !CalledByTimeLapseWriter())
        return;

    UINT32 previousLevel = 0;
    if (SUCCEEDED(mediaType->GetUINT32(MF_MT_MPEG2_LEVEL, &previousLevel)) &&
        previousLevel != UINT32_MAX && previousLevel >= level)
        return;

    const auto result = mediaType->SetUINT32(MF_MT_MPEG2_LEVEL, level);
    if (FAILED(result))
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "TimeLapseExport: setting H.264 level %u failed: 0x%08lX.",
            level, static_cast<unsigned long>(result));
    else
        SDL_Log("TimeLapseExport: %ux%u at %u/%u fps, H.264 level %u.",
            width, height, fpsNumerator, fpsDenominator, level);
}

HRESULT AddVideoStream(uint8_t* writerState, IMFMediaType* mediaType)
{
    auto* writer = *reinterpret_cast<IMFSinkWriter**>(writerState + 0xd0);
    auto* streamIndex = reinterpret_cast<DWORD*>(writerState + 0xd8);
    if (TimeLapseExport_hook::IsEnabled() && mediaType)
        SetRequiredH264Level(mediaType);
    return writer->AddStream(mediaType, streamIndex);
}

bool InstallVideoStreamCall()
{
    using namespace TimeLapseExportSignatures;
    auto* address = AddressTable::GetAddress("TimeLapseExport_AddStream");
    writerReturnAddresses = {
        AddressTable::GetAddress("TimeLapseExport_WriterReturn"),
        AddressTable::GetAddress("TimeLapseExport_WriterReturnAlt")
    };
    if (!address || !writerReturnAddresses[0] ||
        (std::memcmp(address, addStream, sizeof(addStream)) != 0 &&
         std::memcmp(address, addStreamReordered, sizeof(addStreamReordered)) != 0))
        return false;

    // The native call already reserves Win64 shadow space. Keep its initial stack
    // state and return to the original SetInputMediaType sequence.
    std::array<uint8_t, addStreamPatchSize> patch{
        0x48, 0x8b, 0x4e, 0x10,             // mov rcx, [rsi+10h]
        0x48, 0x8b, 0x54, 0x24, 0x30,       // mov rdx, [rsp+30h]
        0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, // mov rax, AddVideoStream
        0xff, 0xd0,                         // call rax
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90
    };
    const auto callback = reinterpret_cast<uintptr_t>(&AddVideoStream);
    std::memcpy(patch.data() + 11, &callback, sizeof(callback));
    DWORD protection;
    if (!VirtualProtect(address, patch.size(), PAGE_EXECUTE_READWRITE, &protection))
        return false;
    std::memcpy(address, patch.data(), patch.size());
    FlushInstructionCache(GetCurrentProcess(), address, patch.size());
    DWORD ignored;
    VirtualProtect(address, patch.size(), protection, &ignored);
    return true;
}
#endif
}

void TimeLapseExport_hook::Init()
{
    if (auto* address = AddressTable::GetAddress("TimeLapseExport_Func"))
        isAvailable = CSPMOD::Hook(address, Hook_TimeLapseExport,
            reinterpret_cast<void**>(&orig_TimeLapseExport));
    if (!isAvailable)
        return;

    copyDuration = reinterpret_cast<CopyDuration>(AddressTable::GetAddress("TimeLapseExport_DurationCopy"));
    if (!copyDuration)
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "TimeLapseExport: original-duration override unavailable.");
#ifdef _WIN64
    if (!InstallVideoStreamCall())
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "TimeLapseExport: H.264 level adjustment unavailable.");
#endif
}

void TimeLapseExport_hook::Enable()
{
    if (isAvailable)
        isEnabled.store(true, std::memory_order_relaxed);
}

void TimeLapseExport_hook::Disable()
{
    isEnabled.store(false, std::memory_order_relaxed);
}

int64_t TimeLapseExport_hook::Hook_TimeLapseExport(uintptr_t arg0, uintptr_t arg1)
{
    if (!IsEnabled() || !arg0 || !arg1 || !*reinterpret_cast<const uintptr_t*>(arg1))
        return orig_TimeLapseExport(arg0, arg1);

    auto& hasDuration = *reinterpret_cast<uint8_t*>(arg0 + durationEngagedOffset);
    auto& nativeDuration = *reinterpret_cast<int64_t*>(arg0 + durationValueOffset);
    auto& nativeSize = *reinterpret_cast<uint32_t*>(arg0 + videoSizeOffset);
    if (!hasDuration && !copyDuration)
        return orig_TimeLapseExport(arg0, arg1);

    uint32_t size = nativeSize;
    uint64_t duration = hasDuration ? static_cast<uint64_t>(nativeDuration) : 0;
    if (!TimeLapseExport_Dlg::ShowModalDlg(&size, &duration))
    {
        nativeSize = 0;
        if (hasDuration)
            nativeDuration = 0;
        return 0;
    }

    nativeSize = size;
    if (duration && !hasDuration)
    {
        // The native constructor installs the vtable and copies the nanosecond value.
        const NativeDuration input{ nullptr, static_cast<int64_t>(duration) };
        copyDuration(reinterpret_cast<void*>(arg0 + durationObjectOffset), &input);
        hasDuration = 1;
    }
    else if (hasDuration)
        nativeDuration = static_cast<int64_t>(duration);
    SDL_Log("TimeLapseExport: requested size %u px, duration %llu ns (0 = original).",
        size, static_cast<unsigned long long>(duration));
    return orig_TimeLapseExport(arg0, arg1);
}
