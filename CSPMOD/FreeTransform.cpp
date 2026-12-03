#include "pch.h"
#include "FreeTransform.h"
#include "FreeTransformLocator.h"
#include "AddressTable.h"
#include "CSPMOD.h"
#include "FreeTransformCS.h"

#include <d3d11.h>
#include <intrin.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma intrinsic(_ReturnAddress)

namespace
{
using Microsoft::WRL::ComPtr;

struct Rect
{
    int left, top, right, bottom;
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
};

struct SharedImage
{
    void* image;
    void* control;
};

struct SharedCanvas
{
    void* canvas;
    uint8_t* control;
};

using BeginFunc = unsigned(*)(void*, int, void*);
using EndFunc = void(*)(void*, void*, void*, int);
using DragFunc = void(*)(void*, const void*);
using ReleaseFunc = int(*)(void*, const void*);
using CanvasRefreshFunc = void(*)(SharedCanvas*, const Rect*);
using TransformFunc = int(*)(SharedImage*, SharedImage*, const Rect*, const double*, const Rect*, int, int);
using RotatedRasterFunc = void(*)(void*, SharedImage*, SharedImage*, uint64_t, uint64_t,
    const Rect*, double, double, int, const Rect*);
using AxisRasterFunc = void(*)(void*, SharedImage*, SharedImage*, uint64_t, uint64_t,
    const Rect*, double, double, int, const Rect*, int);
using NearestFunc = void(*)(void*, void*, int, int, int, int, const double*);
using LinearFunc = void(*)(void*, void*, int, int, int, int, const double*, int);
using SelectTileFunc = int(*)(void*, int, int);
using PixelFunc = uint8_t*(*)(void*);
using SizeFunc = int(*)(const void*);

BeginFunc originalBegin = nullptr;
EndFunc originalEnd = nullptr;
DragFunc originalDrag = nullptr;
DragFunc originalDerivedDrag = nullptr;
ReleaseFunc originalRelease = nullptr;
ReleaseFunc originalDerivedRelease = nullptr;
const void* nativeReleaseEntry = nullptr;
const void* nativeDerivedReleaseEntry = nullptr;
DragFunc originalMove = nullptr;
DragFunc originalDerivedMove = nullptr;
CanvasRefreshFunc refreshCanvas = nullptr;
TransformFunc originalTransform = nullptr;
RotatedRasterFunc originalRotatedRaster = nullptr;
AxisRasterFunc originalAxisRaster = nullptr;
NearestFunc originalNearest = nullptr;
LinearFunc originalLinear = nullptr;
SelectTileFunc selectTile = nullptr;
PixelFunc alphaPixels = nullptr;
PixelFunc colorPixels = nullptr;
SizeFunc alphaPitch = nullptr;
SizeFunc colorPitch = nullptr;
SizeFunc alphaBytes = nullptr;
SizeFunc colorBytes = nullptr;
SizeFunc tileWidth = nullptr;
SizeFunc tileHeight = nullptr;

const uint8_t* quadReturn = nullptr;
const uint8_t* toolSlot = nullptr;
uint32_t modeOffset = 0;
uint32_t manipulatorModeOffset = 0;
uint32_t sessionOffset = 0;
std::atomic<bool> enabled{false};
std::atomic<bool> installed{false};
std::atomic<bool> beginPending{false};
std::atomic<const void*> activeSession{nullptr};
std::atomic<bool> freeDragMode{false};
bool nativePreview = false;
// Odd values identify active native drags. Each new drag gets a new value.
std::atomic<uint64_t> nativeDragState{0};

void SetNativeDragActive(bool active)
{
    auto state = nativeDragState.load();
    while (static_cast<bool>(state & 1) != active && !nativeDragState.compare_exchange_weak(state, state + 1))
    {
    }
}

bool NativeDragActive(uint64_t state)
{
    return (state & 1) && nativeDragState.load() == state;
}

struct DragRefresh
{
    Rect dirty{};
    std::chrono::steady_clock::time_point next{};
    uint64_t nativeDrag = 0;
    bool refreshing = false;
};

thread_local DragRefresh dragRefresh;
thread_local unsigned derivedDragDepth = 0;

constexpr int maxDimension = 8192;
constexpr int maxCoordinate = 1 << 20;
constexpr int64_t maxPixels = 8 * 1024 * 1024;
constexpr int64_t minOutputPixels = 16 * 1024;
constexpr auto dragRefreshInterval = std::chrono::milliseconds(16);

template<typename T>
T Read(const void* base, size_t offset = 0)
{
    T value;
    memcpy(&value, static_cast<const uint8_t*>(base) + offset, sizeof(value));
    return value;
}

// Opt-in measurement. Keep file I/O off the preview path and write on release.
using PreviewClock = std::chrono::steady_clock;
struct PreviewCounts
{
    unsigned refreshes = 0;
    unsigned quadCalls = 0;
    unsigned eligibleCalls = 0;
    unsigned gpuBatches = 0;
    unsigned cpuFallbackTiles = 0;
};

struct SamplingMeasurement
{
    uint64_t sourcePixels = 0;
    uint64_t gpuPixels = 0;
    uint64_t cpuPixels = 0;
    bool matrixSeen = false;
    bool projective = false;
    PreviewClock::duration sourceReadTime{};
    PreviewClock::duration gpuTime{};
    PreviewClock::duration gpuMapTime{};
    PreviewClock::duration cpuTime{};
};

struct RasterMeasurement
{
    unsigned calls = 0;
    PreviewClock::duration time{};
};

struct DragMeasurement
{
    unsigned inputs = 0;
    unsigned affine = 0;
    unsigned projective = 0;
    uint64_t dirtyPixels = 0;
    PreviewClock::duration inputTime{};
    PreviewClock::duration maxInputTime{};
    PreviewClock::duration quadTime{};
    SamplingMeasurement sampling;
    RasterMeasurement axisRaster, rotatedRaster;
};

wchar_t previewLogPath[1024]{};
std::mutex previewMeasurementMutex;
std::atomic<const void*> measuredSession{nullptr};
std::atomic<unsigned> activeMeasurementId{0};
PreviewClock::time_point measurementStart;
const char* measuredGesture = nullptr;
int measuredHandle = 0;
bool measuredCtrl = false;
unsigned measurementId = 0;
PreviewCounts measurementTotal;
DragMeasurement dragMeasurement;
enum class PreviewFailure { DestinationFormat, DestinationPlanes, OutputSize, SamplerLayout, SourceBounds,
    SourceWork, SourcePlanes, Device, GpuBusy, Compute, Allocation, OutputMismatch, Quality, Count };
constexpr const char* previewFailureNames[] = {"destination_format", "destination_planes", "output_size",
    "sampler_layout", "source_bounds", "source_work", "source_planes", "device", "gpu_busy", "compute", "allocation",
    "output_mismatch", "quality"};
static_assert(std::size(previewFailureNames) == static_cast<size_t>(PreviewFailure::Count));
std::array<unsigned, std::size(previewFailureNames)> measurementFailures;
struct SamplerLayout
{
    int boundsMode, flags, channels, defaultAlpha, destinationBytes;
};
SamplerLayout rejectedSampler{};
PreviewClock::duration totalRefreshTime;
PreviewClock::duration longestRefresh;
std::array<PreviewCounts, 60> measurementSeconds;

void StartPreviewMeasurement(const void* session, const char* gesture, int handle, PreviewClock::time_point now)
{
    if (!previewLogPath[0] || measuredSession.load())
        return;
    std::lock_guard lock(previewMeasurementMutex);
    if (measuredSession.load())
        return;
    measuredGesture = gesture;
    measuredHandle = handle;
    measuredCtrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    measurementStart = now;
    measurementTotal = {};
    dragMeasurement = {};
    totalRefreshTime = {};
    longestRefresh = {};
    measurementFailures.fill(0);
    rejectedSampler = {};
    measurementSeconds.fill({});
    activeMeasurementId.store(++measurementId);
    measuredSession.store(session);
}

void MeasureInput(const void* session, PreviewClock::duration elapsed, const Rect& dirty)
{
    if (measuredSession.load() != session)
        return;
    std::lock_guard lock(previewMeasurementMutex);
    if (measuredSession.load() == session)
    {
        ++dragMeasurement.inputs;
        dragMeasurement.inputTime += elapsed;
        dragMeasurement.maxInputTime = (std::max)(dragMeasurement.maxInputTime, elapsed);
        dragMeasurement.dirtyPixels += static_cast<uint64_t>(dirty.Width()) * dirty.Height();
    }
}

void MeasureSampling(unsigned id, const SamplingMeasurement& sample, PreviewClock::duration elapsed)
{
    std::lock_guard lock(previewMeasurementMutex);
    if (activeMeasurementId.load() != id)
        return;
    dragMeasurement.quadTime += elapsed;
    dragMeasurement.affine += sample.matrixSeen && !sample.projective;
    dragMeasurement.projective += sample.matrixSeen && sample.projective;
    auto& total = dragMeasurement.sampling;
    total.sourcePixels += sample.sourcePixels;
    total.gpuPixels += sample.gpuPixels;
    total.cpuPixels += sample.cpuPixels;
    total.sourceReadTime += sample.sourceReadTime;
    total.gpuTime += sample.gpuTime;
    total.gpuMapTime += sample.gpuMapTime;
    total.cpuTime += sample.cpuTime;
}

unsigned CurrentMeasurementId(const void* session)
{
    const auto id = activeMeasurementId.load();
    return id && session && measuredSession.load() == session ? id : 0;
}

template<typename Call>
void ProfileRaster(RasterMeasurement DragMeasurement::*path, Call call)
{
    const auto id = CurrentMeasurementId(activeSession.load());
    const auto start = id ? PreviewClock::now() : PreviewClock::time_point{};
    call();
    if (id)
    {
        const auto elapsed = PreviewClock::now() - start;
        std::lock_guard lock(previewMeasurementMutex);
        if (activeMeasurementId.load() == id)
        {
            auto& raster = dragMeasurement.*path;
            ++raster.calls;
            raster.time += elapsed;
        }
    }
}

void CountPreview(const void* session, unsigned PreviewCounts::*counter, unsigned count = 1,
    PreviewClock::duration refreshTime = {})
{
    if (!session || measuredSession.load() != session)
        return;
    std::lock_guard lock(previewMeasurementMutex);
    if (measuredSession.load() != session)
        return;
    const auto elapsed = PreviewClock::now() - measurementStart;
    const auto second = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
    measurementTotal.*counter += count;
    totalRefreshTime += refreshTime;
    longestRefresh = (std::max)(longestRefresh, refreshTime);
    if (second >= 0 && static_cast<size_t>(second) < measurementSeconds.size())
        measurementSeconds[static_cast<size_t>(second)].*counter += count;
}

void CountPreviewFailure(const void* session, PreviewFailure reason, const SamplerLayout* sampler = nullptr)
{
    if (measuredSession.load() != session)
        return;
    std::lock_guard lock(previewMeasurementMutex);
    if (measuredSession.load() == session)
    {
        ++measurementFailures[static_cast<size_t>(reason)];
        if (sampler)
            rejectedSampler = *sampler;
    }
}

void FinishPreviewMeasurement()
{
    if (!measuredSession.load())
        return;
    const auto end = PreviewClock::now();
    std::lock_guard lock(previewMeasurementMutex);
    if (!measuredSession.exchange(nullptr))
        return;
    const unsigned id = activeMeasurementId.exchange(0);
    const double seconds = std::chrono::duration<double>(end - measurementStart).count();
    if (seconds <= 0)
        return;
    FILE* log = nullptr;
    if (_wfopen_s(&log, previewLogPath, L"a") != 0)
    {
        SDL_Log("Could not write the Free Transform preview measurement.");
        return;
    }
    fprintf(log, "drag=%u gesture=%s elapsed=%.6f refreshes=%u gpu_batches=%u quad_calls=%u eligible_calls=%u "
        "cpu_fallback_tiles=%u refresh_total_ms=%.2f refresh_max_ms=%.2f\n",
        id, measuredGesture, seconds, measurementTotal.refreshes, measurementTotal.gpuBatches,
        measurementTotal.quadCalls, measurementTotal.eligibleCalls, measurementTotal.cpuFallbackTiles,
        std::chrono::duration<double, std::milli>(totalRefreshTime).count(),
        std::chrono::duration<double, std::milli>(longestRefresh).count());
    const auto ms = [](PreviewClock::duration elapsed) { return std::chrono::duration<double, std::milli>(elapsed).count(); };
    const auto& work = dragMeasurement;
    const auto& sampling = work.sampling;
    fprintf(log, "drag=%u handle=%d ctrl=%d input_calls=%u input_total_ms=%.3f input_max_ms=%.3f dirty_pixels=%llu "
        "quad_total_ms=%.3f affine_batches=%u projective_batches=%u source_pixels=%llu gpu_pixels=%llu "
        "cpu_tile_pixels=%llu source_read_ms=%.3f gpu_total_ms=%.3f gpu_map_ms=%.3f\n",
        id, measuredHandle, static_cast<int>(measuredCtrl), work.inputs, ms(work.inputTime), ms(work.maxInputTime),
        static_cast<unsigned long long>(work.dirtyPixels), ms(work.quadTime), work.affine, work.projective,
        static_cast<unsigned long long>(sampling.sourcePixels), static_cast<unsigned long long>(sampling.gpuPixels),
        static_cast<unsigned long long>(sampling.cpuPixels), ms(sampling.sourceReadTime),
        ms(sampling.gpuTime), ms(sampling.gpuMapTime));
    fprintf(log, "drag=%u axis_raster_hook=%d rotated_raster_hook=%d axis_raster_calls=%u axis_raster_ms=%.3f "
        "rotated_raster_calls=%u rotated_raster_ms=%.3f quad_cpu_tile_ms=%.3f\n", id,
        static_cast<int>(originalAxisRaster != nullptr), static_cast<int>(originalRotatedRaster != nullptr),
        work.axisRaster.calls, ms(work.axisRaster.time),
        work.rotatedRaster.calls, ms(work.rotatedRaster.time), ms(sampling.cpuTime));
    for (size_t i = 0; i < measurementFailures.size(); ++i)
        if (measurementFailures[i])
            fprintf(log, "drag=%u fallback=%s count=%u\n", id, previewFailureNames[i], measurementFailures[i]);
    if (measurementFailures[static_cast<size_t>(PreviewFailure::SamplerLayout)])
        fprintf(log, "drag=%u sampler_bounds_mode=%d sampler_flags=%d sampler_channels=%d sampler_default_alpha=%d "
            "destination_bytes=%d\n", id, rejectedSampler.boundsMode, rejectedSampler.flags, rejectedSampler.channels,
            rejectedSampler.defaultAlpha, rejectedSampler.destinationBytes);
    for (size_t i = 0; i < measurementSeconds.size() && static_cast<double>(i) < seconds; ++i)
    {
        const auto& sample = measurementSeconds[i];
        fprintf(log, "drag=%u second=%zu elapsed=%.6f refreshes=%u gpu_batches=%u quad_calls=%u eligible_calls=%u "
            "cpu_fallback_tiles=%u\n", id, i + 1, (std::min)(1.0, seconds - static_cast<double>(i)),
            sample.refreshes, sample.gpuBatches, sample.quadCalls, sample.eligibleCalls, sample.cpuFallbackTiles);
    }
    fclose(log);
}

void CheckPreviewDragEnd(const void* event, bool move)
{
    if (measuredSession.load() && event && derivedDragDepth == 0 &&
        (Read<int>(event, move ? 0x28 : 0x68) != 0 || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)))
        FinishPreviewMeasurement();
}

template<typename T>
bool TryRead(const void* base, size_t offset, T& value)
{
    SIZE_T bytesRead = 0;
    return ReadProcessMemory(GetCurrentProcess(), static_cast<const uint8_t*>(base) + offset,
        &value, sizeof(value), &bytesRead) && bytesRead == sizeof(value);
}

const void* GetSession(int* currentMode = nullptr)
{
    const uint8_t* tool = Read<const uint8_t*>(toolSlot);
    const void* session = nullptr;
    int mode = 0;
    if (tool && TryRead(tool, modeOffset, mode))
        TryRead(tool, sessionOffset, session);
    if (currentMode)
        *currentMode = mode;
    return session;
}

bool ValidDirtyRegion(const Rect& rect)
{
    return rect.left >= -maxCoordinate && rect.top >= -maxCoordinate &&
        rect.right <= maxCoordinate && rect.bottom <= maxCoordinate &&
        rect.left < rect.right && rect.top < rect.bottom;
}

bool ValidRect(const Rect& rect, int64_t minimumPixels = 1)
{
    if (!ValidDirtyRegion(rect))
        return false;

    const int64_t area = static_cast<int64_t>(rect.Width()) * rect.Height();
    return rect.Width() <= maxDimension && rect.Height() <= maxDimension &&
        area >= minimumPixels && area <= maxPixels;
}

Rect Intersect(const Rect& left, const Rect& right)
{
    return {(std::max)(left.left, right.left), (std::max)(left.top, right.top),
        (std::min)(left.right, right.right), (std::min)(left.bottom, right.bottom)};
}

bool Contains(const Rect& outer, const Rect& inner)
{
    return outer.left <= inner.left && outer.top <= inner.top &&
        outer.right >= inner.right && outer.bottom >= inner.bottom;
}

struct Pixel
{
    uint32_t color;
    uint32_t alpha;
};

static_assert(sizeof(Pixel) == 8);

struct TransformConstants
{
    float sourceX[4]{};
    float sourceY[4]{};
    float denominator[4]{};
    int sourceOrigin[2]{};
    unsigned sourceSize[2]{};
    unsigned outputSize[2]{};
    unsigned bilinear = 0;
    unsigned padding = 0;
};

static_assert(sizeof(TransformConstants) == 80);

bool CanPackSource(const TransformConstants& constants)
{
    const auto sourcePixels = static_cast<uint64_t>(constants.sourceSize[0]) * constants.sourceSize[1];
    const auto outputPixels = static_cast<uint64_t>(constants.outputSize[0]) * constants.outputSize[1];
    // The native sampler needs at most four neighboring texels for bilinear
    // output. Packing a much larger rectangle defeats the GPU preview.
    return sourcePixels <= 4 * outputPixels;
}

bool SourceBounds(const Rect& source, const Rect& output, const double* matrix,
    Rect& input, TransformConstants& constants)
{
    double minX = maxCoordinate, maxX = -maxCoordinate;
    double minY = maxCoordinate, maxY = -maxCoordinate;
    int sign = 0;
    const int xs[] = {output.left, output.right - 1};
    const int ys[] = {output.top, output.bottom - 1};
    for (const int x : xs)
    {
        for (const int y : ys)
        {
            const double w = matrix[6] * x + matrix[7] * y + 1;
            if (!std::isfinite(w) || std::abs(w) < 1e-3 || (sign && sign != (w > 0 ? 1 : -1)))
                return false;
            sign = w > 0 ? 1 : -1;
            const double u = (matrix[0] * x + matrix[1] * y + matrix[2]) / w;
            const double v = (matrix[3] * x + matrix[4] * y + matrix[5]) / w;
            if (!std::isfinite(u) || !std::isfinite(v) ||
                std::abs(u) >= maxCoordinate - 4 || std::abs(v) >= maxCoordinate - 4)
                return false;
            minX = (std::min)(minX, u);
            minY = (std::min)(minY, v);
            maxX = (std::max)(maxX, u);
            maxY = (std::max)(maxY, v);
        }
    }
    input = Intersect(source, {static_cast<int>(std::floor(minX)) - 1,
        static_cast<int>(std::floor(minY)) - 1, static_cast<int>(std::ceil(maxX)) + 2,
        static_cast<int>(std::ceil(maxY)) + 2});
    if (!ValidRect(input))
        return false;

    const auto setRow = [&output](float* row, double x, double y, double offset) {
        row[0] = static_cast<float>(x);
        row[1] = static_cast<float>(y);
        row[2] = static_cast<float>(x * output.left + y * output.top + offset);
        return std::isfinite(row[0]) && std::isfinite(row[1]) && std::isfinite(row[2]);
    };
    if (!setRow(constants.sourceX, matrix[0], matrix[1], matrix[2]) ||
        !setRow(constants.sourceY, matrix[3], matrix[4], matrix[5]) ||
        !setRow(constants.denominator, matrix[6], matrix[7], 1))
        return false;
    constants.sourceOrigin[0] = input.left;
    constants.sourceOrigin[1] = input.top;
    constants.sourceSize[0] = static_cast<unsigned>(input.Width());
    constants.sourceSize[1] = static_cast<unsigned>(input.Height());
    constants.outputSize[0] = static_cast<unsigned>(output.Width());
    constants.outputSize[1] = static_cast<unsigned>(output.Height());
    return true;
}

bool BufferRange(const void* data, size_t size, bool writable)
{
    if (!data || !size)
        return false;
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(data, &region, sizeof(region)) || region.State != MEM_COMMIT ||
        (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;

    const DWORD protection = region.Protect & 0xff;
    if (writable && protection != PAGE_READWRITE && protection != PAGE_WRITECOPY &&
        protection != PAGE_EXECUTE_READWRITE && protection != PAGE_EXECUTE_WRITECOPY)
        return false;

    const auto offset = reinterpret_cast<uintptr_t>(data) - reinterpret_cast<uintptr_t>(region.BaseAddress);
    return offset <= region.RegionSize && size <= region.RegionSize - offset;
}

bool Planes(void* view, int width, int height, int colorSize, bool writable,
    uint8_t*& alpha, uint8_t*& color, int& aPitch, int& cPitch)
{
    alpha = alphaPixels(view);
    color = colorPixels(view);
    aPitch = alphaPitch(view);
    cPitch = colorPitch(view);
    return aPitch >= width && cPitch >= colorSize * width &&
        BufferRange(alpha, static_cast<size_t>(height - 1) * aPitch + width, writable) &&
        BufferRange(color, static_cast<size_t>(height - 1) * cPitch + colorSize * width, writable);
}

bool ReadSource(void* view, const Rect& bounds, int colorSize, std::vector<Pixel>& pixels)
{
    const void* image = Read<const void*>(view, 8);
    if (!image || bounds.left < 0 || bounds.top < 0)
        return false;
    const int stepX = tileWidth(image), stepY = tileHeight(image);
    if (stepX <= 0 || stepY <= 0 || stepX > maxDimension || stepY > maxDimension)
        return false;

    pixels.assign(static_cast<size_t>(bounds.Width()) * bounds.Height(), {0xffffffffu, 0});
    for (int y = bounds.top; y < bounds.bottom;)
    {
        const int bottom = (std::min)(bounds.bottom, y + stepY - y % stepY);
        for (int x = bounds.left; x < bounds.right;)
        {
            const int right = (std::min)(bounds.right, x + stepX - x % stepX);
            const int width = right - x, height = bottom - y;
            selectTile(view, x, y);
            if (alphaPixels(view))
            {
                uint8_t* alpha;
                uint8_t* color;
                int aPitch, cPitch;
                const Rect tile = Read<Rect>(view, 0x70);
                if (alphaBytes(view) != 1 || colorBytes(view) != colorSize ||
                    !Contains(tile, {x, y, right, bottom}) ||
                    !Planes(view, width, height, colorSize, false, alpha, color, aPitch, cPitch))
                    return false;

                for (int row = 0; row < height; ++row)
                {
                    auto* output = pixels.data() + static_cast<size_t>(y + row - bounds.top) *
                        bounds.Width() + (x - bounds.left);
                    for (int col = 0; col < width; ++col)
                    {
                        const auto* source = color + colorSize * col;
                        uint32_t packed = 0;
                        if (colorSize == 4)
                            memcpy(&packed, source, sizeof(packed));
                        else
                            packed = source[0] | (static_cast<uint32_t>(source[1]) << 8) |
                                (static_cast<uint32_t>(source[2]) << 16);
                        output[col] = {packed, alpha[col]};
                    }
                    alpha += aPitch;
                    color += cPitch;
                }
            }
            x = right;
        }
        y = bottom;
    }
    return true;
}

class Compute
{
public:
    bool Available()
    {
        std::call_once(initialization, [this] { ready = Initialize(); });
        return ready && SUCCEEDED(device->GetDeviceRemovedReason());
    }

    std::optional<PreviewFailure> TryRender(const TransformConstants& parameters, void* preparedSourceView,
        const Rect& sourceBounds, int colorSize,
        std::vector<Pixel>& result, SamplingMeasurement* measurement)
    {
        if (!Available())
            return PreviewFailure::Device;

        // Native workers may submit several layers at once. Claim the shared
        // context before packing pixels and let competing workers sample natively.
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock)
            return PreviewFailure::GpuBusy;

        const auto textureStart = measurement ? PreviewClock::now() : PreviewClock::time_point{};
        const bool texturesReady = Textures(parameters);
        if (measurement)
            measurement->gpuTime += PreviewClock::now() - textureStart;
        if (!texturesReady)
            return PreviewFailure::Compute;

        std::vector<Pixel> source;
        const auto readStart = measurement ? PreviewClock::now() : PreviewClock::time_point{};
        const bool read = ReadSource(preparedSourceView, sourceBounds, colorSize, source);
        if (measurement)
            measurement->sourceReadTime += PreviewClock::now() - readStart;
        if (!read)
            return PreviewFailure::SourcePlanes;

        const auto renderStart = measurement ? PreviewClock::now() : PreviewClock::time_point{};
        const bool rendered = Dispatch(parameters, source, result, measurement);
        if (measurement)
        {
            measurement->sourcePixels += source.size();
            measurement->gpuTime += PreviewClock::now() - renderStart;
            if (rendered)
                measurement->gpuPixels += result.size();
        }
        if (!rendered)
            return PreviewFailure::Compute;
        return std::nullopt;
    }

private:
    bool Dispatch(const TransformConstants& parameters, const std::vector<Pixel>& source,
        std::vector<Pixel>& result, SamplingMeasurement* measurement)
    {
        const D3D11_BOX sourceBox{0, 0, 0, parameters.sourceSize[0], parameters.sourceSize[1], 1};
        context->UpdateSubresource(input.Get(), 0, &sourceBox, source.data(), parameters.sourceSize[0] * sizeof(Pixel), 0);
        context->UpdateSubresource(constants.Get(), 0, nullptr, &parameters, 0, 0);
        context->CSSetShader(shader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
        context->CSSetShaderResources(0, 1, sourceView.GetAddressOf());
        context->CSSetUnorderedAccessViews(0, 1, outputView.GetAddressOf(), nullptr);
        context->Dispatch((parameters.outputSize[0] + 15) / 16, (parameters.outputSize[1] + 15) / 16, 1);
        ID3D11UnorderedAccessView* noOutput = nullptr;
        context->CSSetUnorderedAccessViews(0, 1, &noOutput, nullptr);
        const D3D11_BOX outputBox{0, 0, 0, parameters.outputSize[0], parameters.outputSize[1], 1};
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, output.Get(), 0, &outputBox);

        const size_t width = parameters.outputSize[0], height = parameters.outputSize[1];
        result.resize(width * height);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto mapStart = measurement ? PreviewClock::now() : PreviewClock::time_point{};
        const HRESULT mapResult = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (measurement)
            measurement->gpuMapTime += PreviewClock::now() - mapStart;
        if (FAILED(mapResult))
            return false;
        const auto* row = static_cast<const uint8_t*>(mapped.pData);
        for (size_t y = 0; y < height; ++y)
            memcpy(result.data() + y * width, row + y * mapped.RowPitch, width * sizeof(Pixel));
        context->Unmap(staging.Get(), 0);
        return true;
    }

    bool Initialize()
    {
        const D3D_FEATURE_LEVEL required = D3D_FEATURE_LEVEL_11_0;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &required, 1,
            D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
        {
            SDL_Log("Free Transform GPU preview: D3D11 device unavailable.");
            return false;
        }
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = sizeof(TransformConstants);
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateBuffer(&desc, nullptr, constants.GetAddressOf())) ||
            FAILED(device->CreateComputeShader(FreeTransformCS, sizeof(FreeTransformCS), nullptr, shader.GetAddressOf())))
        {
            SDL_Log("Free Transform GPU preview: compute shader unavailable.");
            return false;
        }
        return true;
    }

    bool Textures(const TransformConstants& parameters)
    {
        const auto dimension = [](unsigned length) {
            unsigned rounded = 64;
            while (rounded < length)
                rounded *= 2;
            return rounded;
        };
        D3D11_TEXTURE2D_DESC desc{};
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R32G32_UINT;
        desc.SampleDesc.Count = 1;
        desc.Width = dimension(parameters.sourceSize[0]);
        desc.Height = dimension(parameters.sourceSize[1]);
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (!sourceView || inputWidth != desc.Width || inputHeight != desc.Height)
        {
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11ShaderResourceView> view;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) ||
                FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())))
                return false;
            input = std::move(texture);
            sourceView = std::move(view);
            inputWidth = desc.Width;
            inputHeight = desc.Height;
        }

        desc.Width = dimension(parameters.outputSize[0]);
        desc.Height = dimension(parameters.outputSize[1]);
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        if (!outputView || outputWidth != desc.Width || outputHeight != desc.Height)
        {
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11Texture2D> readback;
            ComPtr<ID3D11UnorderedAccessView> view;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) ||
                FAILED(device->CreateUnorderedAccessView(texture.Get(), nullptr, view.GetAddressOf())))
                return false;
            desc.BindFlags = 0;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, readback.GetAddressOf())))
                return false;
            output = std::move(texture);
            staging = std::move(readback);
            outputView = std::move(view);
            outputWidth = desc.Width;
            outputHeight = desc.Height;
        }
        return true;
    }

    std::mutex mutex;
    std::once_flag initialization;
    bool ready = false;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> shader;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11Texture2D> input, output, staging;
    ComPtr<ID3D11ShaderResourceView> sourceView;
    ComPtr<ID3D11UnorderedAccessView> outputView;
    unsigned inputWidth = 0, inputHeight = 0, outputWidth = 0, outputHeight = 0;
};

Compute& PreviewDevice()
{
    static Compute gpu;
    return gpu;
}

struct Preview
{
    const void* session = nullptr;
    uint64_t nativeDrag = 0;
    SamplingMeasurement* measurement = nullptr;
    Rect output{};
    void* nativeContext = nullptr;
    bool attempted = false;
    bool rendered = false;
    bool bilinear = false;
    int colorSize = 0;
    int writtenColorBytes = 0;
    unsigned cpuFallbackTiles = 0;
    std::vector<Pixel> pixels;
};

thread_local Preview* preview = nullptr;

class PreviewScope
{
public:
    explicit PreviewScope(Preview* next) : previous(preview) { preview = next; }
    ~PreviewScope() { preview = previous; }
private:
    Preview* previous;
};

bool PreparePreview(Preview& frame, void* state, const double* matrix, bool bilinear)
{
    const auto fail = [&](PreviewFailure reason) {
        CountPreviewFailure(frame.session, reason);
        return false;
    };
    // Layout checked by the sampler constructor and pixel-view call signatures.
    const SamplerLayout layout{Read<int>(state, 0x288), Read<int>(state, 0x28c), Read<int>(state, 0x294),
        Read<int>(state, 0x298), frame.colorSize};
    const bool paddedColor = bilinear && layout.channels == 3 && frame.colorSize == 4 &&
        manipulatorModeOffset == FreeTransform::earlierManipulatorModeOffset;
    if (layout.boundsMode != 1 || layout.flags != 0 || (layout.channels != 3 && layout.channels != 4) ||
        (bilinear && layout.channels != frame.colorSize && !paddedColor) || layout.defaultAlpha != 0)
    {
        CountPreviewFailure(frame.session, PreviewFailure::SamplerLayout, &layout);
        return false;
    }

    auto* sourceView = static_cast<uint8_t*>(state) + 8;
    const int sourceColorBytes = paddedColor ? colorBytes(sourceView) : frame.colorSize;
    if (sourceColorBytes != 3 && sourceColorBytes != 4)
        return fail(PreviewFailure::SourcePlanes);
    frame.writtenColorBytes = paddedColor ? layout.channels : frame.colorSize;
    const Rect clip = Intersect(Read<Rect>(state, 0x278), Read<Rect>(sourceView, 0x28));
    Rect input{};
    TransformConstants constants{};
    if (!SourceBounds(clip, frame.output, matrix, input, constants))
        return fail(PreviewFailure::SourceBounds);
    if (!CanPackSource(constants))
        return fail(PreviewFailure::SourceWork);

    constants.bilinear = bilinear ? 1u : 0u;
    const auto failure = PreviewDevice().TryRender(constants, sourceView, input, sourceColorBytes,
        frame.pixels, frame.measurement);
    return !failure || fail(*failure);
}

bool TryBlit(void* state, void* destination, int x, int y, int width, int height,
    const double* matrix, bool bilinear)
{
    if (!enabled || !preview || preview->session != activeSession.load() ||
        (nativePreview && !NativeDragActive(preview->nativeDrag)) ||
        !destination || !state || !matrix || width <= 0 || height <= 0 ||
        width > maxDimension || height > maxDimension || x < -maxCoordinate || x > maxCoordinate ||
        y < -maxCoordinate || y > maxCoordinate)
        return false;
    const Rect tile{x, y, x + width, y + height};
    auto& frame = *preview;
    if (frame.attempted && !frame.rendered)
        return false;
    if (frame.measurement && !frame.measurement->matrixSeen)
    {
        frame.measurement->matrixSeen = true;
        frame.measurement->projective = std::abs(matrix[6]) > 1e-12 || std::abs(matrix[7]) > 1e-12;
    }
    const auto fail = [&](PreviewFailure reason) {
        CountPreviewFailure(frame.session, reason);
        return false;
    };
    const int colorSize = colorBytes(destination);
    if (alphaBytes(destination) != 1 || (colorSize != 3 && colorSize != 4))
        return fail(PreviewFailure::DestinationFormat);

    uint8_t* alpha;
    uint8_t* color;
    int aPitch, cPitch;
    if (!Planes(destination, width, height, colorSize, true, alpha, color, aPitch, cPitch))
        return fail(PreviewFailure::DestinationPlanes);

    if (!frame.attempted)
    {
        // The native destination view already contains the clipped output region.
        frame.output = Read<Rect>(destination, 0x28);
        if (!ValidRect(frame.output, minOutputPixels) || !Contains(frame.output, tile))
            frame.output = tile;
        if (!ValidRect(frame.output, minOutputPixels))
            return fail(PreviewFailure::OutputSize);
        frame.attempted = true;
        frame.colorSize = colorSize;
        frame.nativeContext = state;
        frame.bilinear = bilinear;
        try
        {
            frame.rendered = PreparePreview(frame, state, matrix, bilinear);
        }
        catch (const std::bad_alloc&)
        {
            frame.rendered = false;
            CountPreviewFailure(frame.session, PreviewFailure::Allocation);
        }
        if (frame.rendered)
        {
            CountPreview(frame.session, &PreviewCounts::gpuBatches);
            static std::atomic<bool> logged{false};
            if (!logged.exchange(true))
                SDL_Log("Free Transform GPU preview: rendered native raster tiles with D3D11.");
        }
    }
    if (!frame.rendered)
        return false;
    if (frame.nativeContext != state || frame.bilinear != bilinear ||
        frame.colorSize != colorSize || !Contains(frame.output, tile) ||
        !enabled || frame.session != activeSession.load() ||
        (nativePreview && !NativeDragActive(frame.nativeDrag)))
        return fail(PreviewFailure::OutputMismatch);

    for (int row = 0; row < height; ++row)
    {
        const auto* source = frame.pixels.data() + static_cast<size_t>(y - frame.output.top + row) *
            frame.output.Width() + (x - frame.output.left);
        for (int col = 0; col < width; ++col)
        {
            const auto& pixel = source[col];
            auto* output = color + colorSize * col;
            if (frame.writtenColorBytes == 4)
                memcpy(output, &pixel.color, sizeof(pixel.color));
            else
            {
                output[0] = static_cast<uint8_t>(pixel.color);
                output[1] = static_cast<uint8_t>(pixel.color >> 8);
                output[2] = static_cast<uint8_t>(pixel.color >> 16);
            }
            alpha[col] = static_cast<uint8_t>(pixel.alpha);
        }
        alpha += aPitch;
        color += cPitch;
    }
    return true;
}

unsigned BeginHook(void* canvas, int mode, void* event)
{
    if (nativePreview && installed)
    {
        SetNativeDragActive(false);
        FinishPreviewMeasurement();
        activeSession.store(nullptr);
        beginPending.store(false);
    }
    const unsigned result = originalBegin(canvas, mode, event);
    if (installed && result)
    {
        const auto session = GetSession();
        dragRefresh = {};
        beginPending.store(!session);
        activeSession.store(session);
        freeDragMode.store(false);
        if (enabled && (mode == 4 || (nativePreview && mode >= 1 && mode <= 3)))
            PreviewDevice().Available();
    }
    return result;
}

void EndHook(void* document, void* canvas, void* data, int cancel)
{
    if (nativePreview)
        SetNativeDragActive(false);
    FinishPreviewMeasurement();
    activeSession.store(nullptr);
    beginPending.store(false);
    freeDragMode.store(false);
    originalEnd(document, canvas, data, cancel);
}

void RefreshDirtyRegion(const void* session, SharedCanvas canvas, const Rect& dirty, PreviewClock::time_point now)
{
    auto& pending = dragRefresh.dirty;
    pending = pending.left == pending.right ? dirty :
        Rect{(std::min)(pending.left, dirty.left), (std::min)(pending.top, dirty.top),
             (std::max)(pending.right, dirty.right), (std::max)(pending.bottom, dirty.bottom)};
    if (now < dragRefresh.next)
        return;

    const auto region = pending;
    pending = {};
    dragRefresh.next = now + dragRefreshInterval;
    dragRefresh.refreshing = true;
    // The release path takes a by-value native shared pointer and consumes its reference.
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(canvas.control + 8));
    refreshCanvas(&canvas, &region);
    dragRefresh.refreshing = false;
    if (previewLogPath[0])
        CountPreview(session, &PreviewCounts::refreshes, 1, PreviewClock::now() - now);
}

void RequestDragRefresh(const void* session, void* manipulator, const void* event, bool move,
    PreviewClock::duration inputTime)
{
    if (!enabled || !event || dragRefresh.refreshing)
        return;
    int mode = 0;
    const auto currentSession = GetSession(&mode);
    if (!session && currentSession && beginPending.exchange(false))
    {
        session = currentSession;
        activeSession.store(session);
    }
    if (!session || session != activeSession.load() || session != currentSession)
        return;
    // The tool may open in its generic mode before the palette switches its manipulator
    // to Free Transform. Scope the preview to the current tool or manipulator mode.
    const auto manipulatorMode = Read<int>(manipulator, manipulatorModeOffset);
    const bool isFree = mode == 4 || manipulatorMode == 4;
    freeDragMode.store(isFree);
    const bool earlierLayout = manipulatorModeOffset == FreeTransform::earlierManipulatorModeOffset;
    const bool held = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (Read<int>(event, move ? 0x28 : 0x68) != 0 || (earlierLayout && !held))
    {
        if (earlierLayout)
            dragRefresh.dirty = {};
        return;
    }
    // The native scale branch handles actions 5 through 12, including corner
    // drags with the opposite corner fixed. It uses the common transform modes.
    const int handle = move ? 0 : Read<int>(event, 0x30);
    const bool moving = move && mode == 1 && manipulatorMode == 1 && held;
    const bool rotating = !move && handle == 4 && held && (mode == 1 || mode == 3) &&
        (manipulatorMode == 1 || manipulatorMode == 3);
    const bool scaling = !move && handle >= 5 && handle <= 12 && held &&
        (mode == 1 || mode == 2) && (manipulatorMode == 1 || manipulatorMode == 2);
    if (!isFree && !moving && !rotating && !scaling)
        return;
    const auto dirty = Read<Rect>(event, move ? 0x30 : 0x70);
    if (!ValidDirtyRegion(dirty))
        return;
    auto canvas = Read<SharedCanvas>(event);
    if (!canvas.canvas || !canvas.control)
        return;
    const auto now = std::chrono::steady_clock::now();
    if (previewLogPath[0] && held)
    {
        StartPreviewMeasurement(session, move ? "move" : (handle == 4 ? "rotate" : (isFree ? "quad" : "scale")),
            handle, now);
        MeasureInput(session, inputTime, dirty);
    }
    RefreshDirtyRegion(session, canvas, dirty, now);
}

void CallDrag(DragFunc original, void* manipulator, const void* event, bool move, bool derived)
{
    CheckPreviewDragEnd(event, move);
    const auto session = activeSession.load();
    const bool requestRefresh = derived || derivedDragDepth == 0;
    const bool measure = requestRefresh && previewLogPath[0];
    const auto start = measure ? PreviewClock::now() : PreviewClock::time_point{};
    if (derived)
        ++derivedDragDepth;
    original(manipulator, event);
    if (derived)
        --derivedDragDepth;
    if (requestRefresh)
        RequestDragRefresh(session, manipulator, event, move, measure ? PreviewClock::now() - start : PreviewClock::duration{});
}

void DragHook(void* manipulator, const void* event)
{
    CallDrag(originalDrag, manipulator, event, false, false);
}

void DerivedDragHook(void* manipulator, const void* event)
{
    CallDrag(originalDerivedDrag, manipulator, event, false, true);
}

void MoveHook(void* manipulator, const void* event)
{
    CallDrag(originalMove, manipulator, event, true, false);
}

void DerivedMoveHook(void* manipulator, const void* event)
{
    CallDrag(originalDerivedMove, manipulator, event, true, true);
}

void CallNativeDrag(DragFunc original, void* manipulator, const void* event, bool move, bool derived)
{
    if (derivedDragDepth || dragRefresh.refreshing)
    {
        original(manipulator, event);
        return;
    }
    const auto handle = !move && event ? Read<int>(event, 0x30) : 0;
    const auto* vtable = Read<const void* const*>(manipulator);
    const auto release = vtable[FreeTransform::nativeReleaseSlot];
    const bool dragging = enabled && event && Read<int>(event, move ? 0x28 : 0x68) == 0 &&
        (move || (handle >= 4 && handle <= 12)) &&
        (release == nativeReleaseEntry || release == nativeDerivedReleaseEntry);
    int mode = 0;
    const auto current = dragging ? GetSession(&mode) : nullptr;
    auto session = activeSession.load();
    if (!session && current && beginPending.exchange(false))
    {
        session = current;
        activeSession.store(session);
    }
    const bool eligible = current && current == session && mode >= 1 && mode <= 4;
    SetNativeDragActive(eligible);
    const auto state = nativeDragState.load();
    const bool measure = eligible && previewLogPath[0];
    const auto start = measure ? PreviewClock::now() : PreviewClock::time_point{};
    if (measure)
        StartPreviewMeasurement(session, move ? "move" : (handle == 4 ? "rotate" : "transform"), handle, start);
    else if (!eligible)
        FinishPreviewMeasurement();
    // The derived callback calls the base one before finishing layer and dirty-area updates.
    if (derived)
        ++derivedDragDepth;
    original(manipulator, event);
    if (derived)
        --derivedDragDepth;
    if (!eligible || !enabled || !NativeDragActive(state) || session != activeSession.load() || session != GetSession())
        return;

    const auto dirty = Read<Rect>(event, move ? 0x30 : 0x70);
    const auto now = PreviewClock::now();
    const bool valid = ValidDirtyRegion(dirty);
    if (measure)
        MeasureInput(session, now - start, valid ? dirty : Rect{});
    const auto canvas = Read<SharedCanvas>(event);
    if (!valid || !canvas.canvas || !canvas.control)
        return;
    if (dragRefresh.nativeDrag != state)
    {
        dragRefresh = {};
        dragRefresh.nativeDrag = state;
    }
    RefreshDirtyRegion(session, canvas, dirty, now);
}

void NativeDragHook(void* manipulator, const void* event)
{
    CallNativeDrag(originalDrag, manipulator, event, false, false);
}

void NativeDerivedDragHook(void* manipulator, const void* event)
{
    CallNativeDrag(originalDerivedDrag, manipulator, event, false, true);
}

void NativeMoveHook(void* manipulator, const void* event)
{
    CallNativeDrag(originalMove, manipulator, event, true, false);
}

void NativeDerivedMoveHook(void* manipulator, const void* event)
{
    CallNativeDrag(originalDerivedMove, manipulator, event, true, true);
}

int NativeReleaseHook(void* manipulator, const void* event)
{
    SetNativeDragActive(false);
    FinishPreviewMeasurement();
    return originalRelease(manipulator, event);
}

int NativeDerivedReleaseHook(void* manipulator, const void* event)
{
    SetNativeDragActive(false);
    FinishPreviewMeasurement();
    return originalDerivedRelease(manipulator, event);
}

int TransformHook(SharedImage* destination, SharedImage* source, const Rect* sourceClip,
    const double* quad, const Rect* outputClip, int quality, int flags)
{
    Preview frame;
    const auto session = activeSession.load();
    const bool fromQuad = _ReturnAddress() == quadReturn;
    SamplingMeasurement sampling;
    const auto id = fromQuad ? CurrentMeasurementId(session) : 0;
    const bool measure = id != 0;
    const auto start = measure ? PreviewClock::now() : PreviewClock::time_point{};
    if (measure)
        frame.measurement = &sampling;
    if (fromQuad)
        CountPreview(session, &PreviewCounts::quadCalls);
    int mode = 0;
    const auto dragState = nativePreview ? nativeDragState.load() : 0;
    // GPU preview supports the native nearest and bilinear modes at full resolution.
    if (enabled && session && fromQuad && flags == 0 && (quality == 0 || quality == 1) &&
        destination && source && destination->image != source->image && quad && outputClip &&
        session == GetSession(&mode) && (nativePreview ?
            (mode >= 1 && mode <= 4 && NativeDragActive(dragState)) : (mode == 4 || freeDragMode.load())))
    {
        frame.session = session;
        frame.nativeDrag = dragState;
    }

    if (measure && frame.session)
        CountPreview(session, &PreviewCounts::eligibleCalls);
    PreviewScope scope(frame.session ? &frame : nullptr);
    const int result = originalTransform(destination, source, sourceClip, quad, outputClip, quality, flags);
    if (measure)
    {
        MeasureSampling(id, sampling, PreviewClock::now() - start);
        if (frame.cpuFallbackTiles)
            CountPreview(session, &PreviewCounts::cpuFallbackTiles, frame.cpuFallbackTiles);
    }
    return result;
}

void AxisRasterHook(void* geometry, SharedImage* destination, SharedImage* source, uint64_t point1, uint64_t point2,
    const Rect* rect1, double scale1, double scale2, int flag1, const Rect* rect2, int flag2)
{
    ProfileRaster(&DragMeasurement::axisRaster, [&] {
        originalAxisRaster(geometry, destination, source, point1, point2, rect1, scale1, scale2, flag1, rect2, flag2);
    });
}

void RotatedRasterHook(void* geometry, SharedImage* destination, SharedImage* source, uint64_t point1, uint64_t point2,
    const Rect* rect1, double scale1, double scale2, int flag1, const Rect* rect2)
{
    ProfileRaster(&DragMeasurement::rotatedRaster, [&] {
        originalRotatedRaster(geometry, destination, source, point1, point2, rect1, scale1, scale2, flag1, rect2);
    });
}

template<typename Call>
void SampleNativeTile(int width, int height, Call call)
{
    if (preview)
        ++preview->cpuFallbackTiles;
    auto* measurement = preview ? preview->measurement : nullptr;
    const auto start = measurement ? PreviewClock::now() : PreviewClock::time_point{};
    call();
    if (measurement)
    {
        measurement->cpuTime += PreviewClock::now() - start;
        if (width > 0 && height > 0)
            measurement->cpuPixels += static_cast<uint64_t>(width) * height;
    }
}

void NearestHook(void* state, void* destination, int x, int y, int width, int height, const double* matrix)
{
    if (!TryBlit(state, destination, x, y, width, height, matrix, false))
    {
        SampleNativeTile(width, height, [&] { originalNearest(state, destination, x, y, width, height, matrix); });
    }
}

void LinearHook(void* state, void* destination, int x, int y, int width, int height,
    const double* matrix, int quality)
{
    if (quality != 1 || !TryBlit(state, destination, x, y, width, height, matrix, true))
    {
        if (preview && quality != 1)
            CountPreviewFailure(preview->session, PreviewFailure::Quality);
        SampleNativeTile(width, height, [&] { originalLinear(state, destination, x, y, width, height, matrix, quality); });
    }
}
}

void FreeTransform::Install()
{
    const DWORD logPathLength = GetEnvironmentVariableW(L"CSPMOD_PREVIEW_STATS",
        previewLogPath, _countof(previewLogPath));
    if (!logPathLength || logPathLength >= _countof(previewLogPath))
        previewLogPath[0] = L'\0';

    nativePreview = UsesNativePreview(AddressTable::GetCSPVersion());
    const char* features[] = {Begin, End, Drag, DerivedDrag, Move, DerivedMove, CanvasRefresh,
        Wrapper, QuadCall, Nearest, Bilinear, ToolSlot,
        ToolModeInstruction, ToolSessionInstruction, SelectTile, Alpha, Color, AlphaPitch,
        ColorPitch, AlphaBytes, ColorBytes, TileWidth, TileHeight};
    const char* native[] = {Release, DerivedRelease};
    const auto available = [](const char* key) {
        if (!AddressTable::GetAddress(key))
        {
            SDL_Log("Free Transform GPU preview disabled: %s unavailable.", key);
            return false;
        }
        return true;
    };
    if (!std::all_of(std::begin(features), std::end(features), available) ||
        !(nativePreview ? std::all_of(std::begin(native), std::end(native), available) :
            available(ManipulatorModeInstruction)))
        return;
    quadReturn = static_cast<const uint8_t*>(AddressTable::GetAddress(QuadCall)) + 5;
    toolSlot = static_cast<const uint8_t*>(AddressTable::GetAddress(ToolSlot));
    modeOffset = Read<uint32_t>(AddressTable::GetAddress(ToolModeInstruction), 9);
    sessionOffset = Read<uint32_t>(AddressTable::GetAddress(ToolSessionInstruction), 19);
    refreshCanvas = reinterpret_cast<CanvasRefreshFunc>(AddressTable::GetAddress(CanvasRefresh));
    if (nativePreview)
    {
        nativeReleaseEntry = AddressTable::GetAddress(Release);
        nativeDerivedReleaseEntry = AddressTable::GetAddress(DerivedRelease);
    }
    else
    {
        manipulatorModeOffset = Read<uint32_t>(AddressTable::GetAddress(ManipulatorModeInstruction), 2);
    }
    selectTile = reinterpret_cast<SelectTileFunc>(AddressTable::GetAddress(SelectTile));
    alphaPixels = reinterpret_cast<PixelFunc>(AddressTable::GetAddress(Alpha));
    colorPixels = reinterpret_cast<PixelFunc>(AddressTable::GetAddress(Color));
    alphaPitch = reinterpret_cast<SizeFunc>(AddressTable::GetAddress(AlphaPitch));
    colorPitch = reinterpret_cast<SizeFunc>(AddressTable::GetAddress(ColorPitch));
    alphaBytes = reinterpret_cast<SizeFunc>(AddressTable::GetAddress(AlphaBytes));
    colorBytes = reinterpret_cast<SizeFunc>(AddressTable::GetAddress(ColorBytes));
    tileWidth = reinterpret_cast<SizeFunc>(AddressTable::GetAddress(TileWidth));
    tileHeight = reinterpret_cast<SizeFunc>(AddressTable::GetAddress(TileHeight));

    const auto hook = [](const char* key, auto replacement, auto& original) {
        if (CSPMOD::Hook(AddressTable::GetAddress(key), reinterpret_cast<void*>(replacement),
            reinterpret_cast<void**>(&original), CSPMOD::_HOOKREG_R11))
            return true;
        SDL_Log("Free Transform GPU preview disabled: %s hook failed.", key);
        return false;
    };
    installed = hook(End, EndHook, originalEnd) &&
        (nativePreview ? (hook(Drag, NativeDragHook, originalDrag) &&
            hook(DerivedDrag, NativeDerivedDragHook, originalDerivedDrag) &&
            hook(Move, NativeMoveHook, originalMove) && hook(DerivedMove, NativeDerivedMoveHook, originalDerivedMove) &&
            hook(Release, NativeReleaseHook, originalRelease) &&
            hook(DerivedRelease, NativeDerivedReleaseHook, originalDerivedRelease)) :
            (hook(Drag, DragHook, originalDrag) && hook(DerivedDrag, DerivedDragHook, originalDerivedDrag) &&
                hook(Move, MoveHook, originalMove) && hook(DerivedMove, DerivedMoveHook, originalDerivedMove))) &&
        hook(Wrapper, TransformHook, originalTransform) &&
        hook(Nearest, NearestHook, originalNearest) &&
        hook(Bilinear, LinearHook, originalLinear) &&
        hook(Begin, BeginHook, originalBegin);
    if (installed && nativePreview)
        SDL_Log("Free Transform GPU preview: installed with canvas refresh after drag and move.");
    if (installed && !nativePreview && previewLogPath[0])
    {
        const auto axis = AddressTable::GetAddress(AxisRaster);
        const auto rotated = AddressTable::GetAddress(RotatedRaster);
        if (axis && rotated)
        {
            CSPMOD::Hook(axis, reinterpret_cast<void*>(AxisRasterHook),
                reinterpret_cast<void**>(&originalAxisRaster), CSPMOD::_HOOKREG_R11);
            CSPMOD::Hook(rotated, reinterpret_cast<void*>(RotatedRasterHook),
                reinterpret_cast<void**>(&originalRotatedRaster), CSPMOD::_HOOKREG_R11);
        }
    }
}

bool FreeTransform::Available()
{
    // Installation runs under DllMain. Probe the device from the UI or the first transform.
    return installed && (!nativePreview || PreviewDevice().Available());
}

void FreeTransform::SetEnabled(bool value)
{
    enabled = installed && value;
    if (nativePreview && !enabled)
        SetNativeDragActive(false);
}
