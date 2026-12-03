#include "pch.h"
#include "TA_ToneCurve.h"
#include "AddressTable.h"
#include "CSPMOD.h"

#include <atomic>
#include <cstring>
#include <limits>

namespace
{
using Dialog = int(*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
using PointMove = void(*)(void*, uint64_t, const void*);
using EventHandler = unsigned(*)(void*, const void*);
using ControlEvent = unsigned(*)(void*, unsigned);
using EventId = unsigned(*)(const void*);

constexpr uint64_t previewInterval = 33;
constexpr int64_t debounceAdvance = 201;
Dialog originalPixelDialog = nullptr;
Dialog originalLayerDialog = nullptr;
PointMove originalPointMove = nullptr;
EventHandler originalPixelEvent = nullptr;
EventHandler originalLayerEvent = nullptr;
ControlEvent publishControlEvent = nullptr;
EventId getEventId = nullptr;
const void* controlChangedToken = nullptr;
const void* widgetEventToken = nullptr;
const void* layerChangedToken = nullptr;
const void* timerToken = nullptr;
bool installed = false;
std::atomic<bool> enabled{false};

struct PreviewSession;
thread_local PreviewSession* activeSession = nullptr;

struct PreviewSession
{
    explicit PreviewSession(bool isLayer)
        : previous(activeSession), isLayer(isLayer)
    {
        activeSession = this;
    }

    ~PreviewSession() { activeSession = previous; }

    PreviewSession* const previous;
    const bool isLayer;
    bool publishing = false;
    bool flushed = false;
    uint64_t lastPreview = 0;
};

struct TimerEvent
{
    uintptr_t unused = 0;
    unsigned type;
};
static_assert(offsetof(TimerEvent, type) == 8);

template<class T>
T ReadField(const void* object, size_t offset)
{
    T value;
    memcpy(&value, static_cast<const uint8_t*>(object) + offset, sizeof(value));
    return value;
}

int OnPixelDialog(uintptr_t view, uintptr_t owner, uintptr_t curves, uintptr_t options)
{
    PreviewSession session(false);
    return originalPixelDialog(view, owner, curves, options);
}

int OnLayerDialog(uintptr_t owner, uintptr_t callback, uintptr_t curves, uintptr_t layer)
{
    PreviewSession session(true);
    return originalLayerDialog(owner, callback, curves, layer);
}

void OnPointMove(void* control, uint64_t position, const void* bounds)
{
    originalPointMove(control, position, bounds);
    auto* session = activeSession;
    if (!enabled || !session || session->publishing ||
        GetTickCount64() - session->lastPreview < previewInterval)
        return;

    // The native release path emits this notification after ending the drag.
    // Send just the notification so the widget publishes its current points.
    const auto eventId = getEventId(controlChangedToken);
    if (!eventId)
        return;
    struct PublishScope
    {
        PreviewSession& session;
        ~PublishScope()
        {
            session.lastPreview = GetTickCount64();
            session.publishing = false;
        }
    } scope{*session};
    session->flushed = false;
    session->publishing = true;
    publishControlEvent(control, eventId);
}

unsigned OnPixelEvent(void* preview, const void* event)
{
    const auto result = originalPixelEvent(preview, event);
    auto* session = activeSession;
    if (!result || !enabled || !session || session->isLayer || !session->publishing || session->flushed ||
        !event || ReadField<unsigned>(event, 8) != getEventId(widgetEventToken) ||
        !ReadField<unsigned>(preview, 0) || !ReadField<void*>(preview, 0x30) ||
        !ReadField<unsigned>(preview, 0xaf0))
        return result;

    // The widget event has saved the new points and armed the native timer.
    // Make this tick eligible and preserve a timestamp written by a retry.
    const auto tickId = getEventId(timerToken);
    auto* timestamp = static_cast<uint8_t*>(preview) + 0x20;
    const auto previous = ReadField<int64_t>(timestamp, 0);
    if (!tickId || previous < (std::numeric_limits<int64_t>::min)() + debounceAdvance)
        return result;
    session->flushed = true;
    const auto eligible = previous - debounceAdvance;
    memcpy(timestamp, &eligible, sizeof(eligible));
    const TimerEvent tick{0, tickId};
    originalPixelEvent(preview, &tick);
    if (ReadField<int64_t>(timestamp, 0) == eligible)
        memcpy(timestamp, &previous, sizeof(previous));
    return result;
}

unsigned OnLayerEvent(void* preview, const void* event)
{
    const auto result = originalLayerEvent(preview, event);
    auto* session = activeSession;
    if (!result || !enabled || !session || !session->isLayer || !session->publishing || session->flushed ||
        !event || ReadField<unsigned>(event, 8) != getEventId(layerChangedToken) ||
        !ReadField<void*>(preview, 0x1040))
        return result;

    // The typed native event has stored all channels. Its timer branch
    // consumes the pending update and delivers it to the layer preview.
    const auto tickId = getEventId(timerToken);
    if (tickId)
    {
        session->flushed = true;
        const TimerEvent tick{0, tickId};
        originalLayerEvent(preview, &tick);
    }
    return result;
}
}

void TA_ToneCurve::Init()
{
    auto* pixelDialog = AddressTable::GetAddress("ToneCurve_PixelDialog");
    auto* layerDialog = AddressTable::GetAddress("ToneCurve_LayerDialog");
    auto* pointMove = AddressTable::GetAddress("ToneCurve_PointMove");
    auto* pixelEvent = AddressTable::GetAddress("ToneCurve_PixelEvent");
    auto* layerEvent = AddressTable::GetAddress("ToneCurve_LayerEvent");
    publishControlEvent = reinterpret_cast<ControlEvent>(AddressTable::GetAddress("ToneCurve_PublishControlEvent"));
    getEventId = reinterpret_cast<EventId>(AddressTable::GetAddress("ToneCurve_EventId"));
    controlChangedToken = AddressTable::GetAddress("ToneCurve_ControlChangedToken");
    widgetEventToken = AddressTable::GetAddress("ToneCurve_WidgetEventToken");
    layerChangedToken = AddressTable::GetAddress("ToneCurve_LayerChangedToken");
    timerToken = AddressTable::GetAddress("ToneCurve_TimerToken");
    if (!pixelDialog || !layerDialog || !pointMove || !pixelEvent || !layerEvent ||
        !publishControlEvent || !getEventId || !controlChangedToken || !widgetEventToken ||
        !layerChangedToken || !timerToken)
        return;

    constexpr auto scratch = CSPMOD::_HOOKREG_R11;
    installed = CSPMOD::Hook(pixelDialog, reinterpret_cast<void*>(OnPixelDialog),
                    reinterpret_cast<void**>(&originalPixelDialog), scratch) &&
        CSPMOD::Hook(layerDialog, reinterpret_cast<void*>(OnLayerDialog),
            reinterpret_cast<void**>(&originalLayerDialog), scratch) &&
        CSPMOD::Hook(pixelEvent, reinterpret_cast<void*>(OnPixelEvent),
            reinterpret_cast<void**>(&originalPixelEvent), scratch) &&
        CSPMOD::Hook(layerEvent, reinterpret_cast<void*>(OnLayerEvent),
            reinterpret_cast<void**>(&originalLayerEvent), scratch) &&
        CSPMOD::Hook(pointMove, reinterpret_cast<void*>(OnPointMove),
            reinterpret_cast<void**>(&originalPointMove), scratch);
    if (installed)
        SDL_Log("Tone curve live preview: installed pixel and correction layer callbacks.");
    else
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Tone curve live preview: native hook installation failed.");
}

bool TA_ToneCurve::Available() { return installed; }
void TA_ToneCurve::Enable() { enabled = installed; }
void TA_ToneCurve::Disable() { enabled = false; }
bool TA_ToneCurve::IsEnabled() { return enabled; }
