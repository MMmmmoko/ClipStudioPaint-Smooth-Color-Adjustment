#include "TA_ToneCurve.h"
#include "NativeCode.h"

#include <json/json.h>
#include <ostream>

namespace
{
using NativeCode::Code;
using NativeCode::FunctionRange;

uint32_t Unique(const Code& code, std::string_view pattern, FunctionRange range = {})
{
    const auto matches = code.Find(pattern, range.begin, range.end);
    return matches.size() == 1 ? matches.front() : 0;
}
}

bool TA_ToneCurve::Locate(const uint8_t* image, uint32_t imageSize, uint32_t textRva, uint32_t textSize,
    uint32_t unwindRva, uint32_t unwindSize, uint32_t dataRva, uint32_t dataSize,
    Json::Value& table, std::ostream& log)
{
    const auto fail = [&log](const char* feature) {
        log << "ERROR: Tone curve live preview: " << feature << " missing, ambiguous, or incompatible.\n";
        return false;
    };
    if (!image || !textRva || textRva >= imageSize || !textSize || textSize > imageSize - textRva ||
        !unwindRva || unwindRva >= imageSize || unwindSize > imageSize - unwindRva ||
        unwindSize < sizeof(FunctionRange) || unwindSize % sizeof(FunctionRange) ||
        !dataRva || dataRva >= imageSize || dataSize > imageSize - dataRva)
        return fail("PE sections");

    const Code code(image, imageSize, textRva, textSize,
        reinterpret_cast<const FunctionRange*>(image + unwindRva), unwindSize / sizeof(FunctionRange));
    const auto inData = [dataRva, dataSize](uint32_t rva, unsigned size) {
        return rva >= dataRva && rva - dataRva < dataSize && size <= dataSize - (rva - dataRva);
    };
    const auto isEntry = [&code](uint32_t rva) {
        return rva && code.Containing(rva).begin == rva;
    };

    const auto pointMove = Unique(code, "48 89 5C 24 08 48 89 74 24 18 48 89 54 24 10 57 "
        "48 83 EC 60 0F 29 74 24 50 49 8B F8 48 8B DA 48 8B F1");
    const auto pixel = Unique(code, "48 89 5C 24 18 55 56 57 B8 30 31 00 00 E8 ?? ?? ?? ?? 48 2B E0 48 8B 05");
    const auto layer = Unique(code, "48 89 5C 24 08 48 89 74 24 10 57 B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? "
        "48 2B E0 48 8B F2 48 8B F9 48 8B CA E8");
    if (!isEntry(pointMove) || !isEntry(pixel) || !isEntry(layer))
        return fail("point movement and preview callbacks");

    const auto pixelBody = code.Containing(pixel);
    const auto layerBody = code.Containing(layer);
    const auto layerSwitch = Unique(code, "48 8B CA E8 ?? ?? ?? ?? 8B D8 48 8D 0D ?? ?? ?? ?? "
        "E8 ?? ?? ?? ?? 3B D8 0F 85 ?? ?? ?? ??", layerBody);
    const auto pixelSwitch = Unique(code, "48 8B CA E8 ?? ?? ?? ?? 8B E8 33 FF 48 8D 0D ?? ?? ?? ?? "
        "E8 ?? ?? ?? ?? 3B E8 0F 85 ?? ?? ?? ?? 48 8B D6 48 8B CB E8", pixelBody);
    if (!layerSwitch || !pixelSwitch)
        return fail("native change event dispatch");
    const auto getter = code.Call(layerSwitch + 3);
    const auto lookup = code.Call(layerSwitch + 17);
    const auto layerChanged = code.Relative(layerSwitch + 10, 3, 7);
    const auto widgetEvent = code.Relative(pixelSwitch + 12, 3, 7);
    if (!code.Match(getter, "8B 41 08 C3") || getter != code.Call(pixelSwitch + 3) ||
        !isEntry(lookup) || lookup != code.Call(pixelSwitch + 19) ||
        !inData(layerChanged, 0x20) || !inData(widgetEvent, 0x20) || layerChanged == widgetEvent)
        return fail("native event IDs");

    const auto layerTick = code.Relative(layerSwitch + 24, 2, 6);
    const auto pixelTick = code.Relative(pixelSwitch + 26, 2, 6);
    if (code.Containing(layerTick).begin != layer || code.Containing(pixelTick).begin != pixel ||
        !code.Match(layerTick, "48 8B CE E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 85 C0 0F 84 ?? ?? ?? ?? "
            "48 8D 8F 78 10 00 00 8B 97 90 10 00 00 E8 ?? ?? ?? ?? 48 83 BF 40 10 00 00 00") ||
        !code.Match(pixelTick, "8B CD E8 ?? ?? ?? ?? 85 C0 0F 84 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B F8 8B 0D"))
        return fail("native timer branches");
    const auto isTimer = code.Call(layerTick + 10);
    if (getter != code.Call(layerTick + 3) || isTimer != code.Call(pixelTick + 2) ||
        !code.Match(isTimer, "40 53 48 83 EC 20 8B D9 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 D2 3B D8 0F 94 C2 8B C2") ||
        code.Call(isTimer + 15) != lookup)
        return fail("timer event token");
    const auto timer = code.Relative(isTimer + 8, 3, 7);
    if (!inData(timer, 0x20) || timer == layerChanged || timer == widgetEvent)
        return fail("timer event storage");

    const auto layerDelay = Unique(code, "8B 15 ?? ?? ?? ?? 48 8D 4C 24 ?? E8", layerBody);
    const auto gate = pixelTick + 23;
    const auto debounce = code.Relative(gate, 2, 6);
    if (!layerDelay || code.Relative(layerDelay, 2, 6) != debounce ||
        !inData(debounce, sizeof(int32_t)) ||
        !code.Match(gate, "8B 0D ?? ?? ?? ?? 48 03 4B 20 48 3B C8 7D ?? 48 8D 4B 08 BA 40 E2 01 00 E8") ||
        !Unique(code, "83 BB F0 0A 00 00 00 74 ?? 48 8B CB E8 ?? ?? ?? ?? C7 83 F0 0A 00 00 00 00 00 00", pixelBody) ||
        !code.Match(code.Call(layerDelay + 11), "48 69 C2 40 42 0F 00 48 89 41 08 C3"))
        return fail("shared preview delay and pending state");
    int32_t nativeDelay;
    memcpy(&nativeDelay, image + debounce, sizeof(nativeDelay));
    const auto startPreview = Unique(code, "48 8B 4B 30 48 85 C9 74 ?? 39 3B 74 ?? 48 8B CB E8", pixelBody);
    const auto schedule = startPreview ? code.Call(startPreview + 16) : 0;
    if (nativeDelay != 200 || !isEntry(schedule) ||
        !code.Match(schedule, "40 53 48 83 EC 70 48 8B D9 E8 ?? ?? ?? ?? 48 89 43 20") ||
        code.Call(schedule + 9) != code.Call(pixelTick + 15))
        return fail("pixel preview clock and enable flag");

    // The layer wrapper copies SAdjustmentCurves and binds the layer callback,
    // then calls the dialog body that binds the same widget events as pixel correction.
    uint32_t layerDialog = 0;
    uint32_t layerEditor = 0;
    for (const auto at : code.Find("41 B8 40 10 00 00 48 8B D3 48 8D 4D ?? E8 ?? ?? ?? ?? 48 8D 05 ?? ?? ?? ??"))
    {
        if (code.Relative(at + 18, 3, 7) != layer)
            continue;
        const auto body = code.Containing(at);
        if (!body.begin || layerDialog)
            return fail("correction layer dialog wrapper");
        layerDialog = body.begin;
        constexpr auto editorArgs = "48 8B D3 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 44 8B F0";
        const auto editor = Unique(code, editorArgs, {at + 25, body.end, 0});
        layerEditor = editor ? code.Call(editor + 8) : 0;
    }
    if (!layerDialog || !isEntry(layerEditor))
        return fail("correction layer editor");

    uint32_t pixelDialog = 0;
    std::vector<uint32_t> pixelBindings;
    std::vector<uint32_t> layerBindings;
    for (const auto bind : code.Find("48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 44 24 20 "
             "4C 8D 0D ?? ?? ?? ?? 4C 8D 85 ?? ?? ?? ??"))
    {
        if (code.Relative(bind + 16, 3, 7) != pixel || code.Call(bind + 7) != lookup)
            continue;
        const auto body = code.Containing(bind);
        const auto token = code.Relative(bind, 3, 7);
        if (!body.begin || !inData(token, 0x20))
            return fail("curve dialog widget binding");
        if (body.begin == layerEditor)
            layerBindings.push_back(token);
        else
        {
            if (pixelDialog && pixelDialog != body.begin)
                return fail("ambiguous pixel correction dialog");
            pixelDialog = body.begin;
            pixelBindings.push_back(token);
        }
    }
    if (!pixelDialog || pixelBindings.size() != 4 || pixelBindings != layerBindings)
        return fail("shared curve widget bindings");

    uint32_t release = 0;
    uint32_t publish = 0;
    for (const auto call : code.Find("4C 8D 44 24 30 48 8B CF E8"))
    {
        if (code.Call(call + 8) != pointMove)
            continue;
        const auto body = code.Containing(call);
        if (!body.begin || publish)
            return fail("curve drag/release dispatcher");
        const auto finish = Unique(code, "C7 87 48 02 00 00 00 00 00 00 48 8B CF E8 ?? ?? ?? ?? "
            "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B D0 48 8B CF E8", {call + 13, body.end, 0});
        if (!finish || code.Call(finish + 25) != lookup)
            return fail("curve point release notification");
        release = code.Relative(finish + 18, 3, 7);
        publish = code.Call(finish + 35);
    }
    if (!isEntry(publish) || !inData(release, 0x20))
        return fail("curve control event publisher");

    // Verify that the release notification reaches the widget handler that
    // publishes the same point-change event both dialogs bind.
    unsigned notifications = 0;
    const auto verifyPublisher = [&](std::string_view pattern, std::string_view receiver) {
        for (const auto at : code.Find(pattern))
        {
            if (code.Relative(at, 3, 7) != pixelBindings.front() || code.Call(at + 7) != lookup)
                continue;
            const auto body = code.Containing(at);
            if (!body.begin)
                continue;
            for (const auto receive : code.Find(receiver, body.begin, at))
            {
                if (code.Relative(receive, 3, 7) == release && code.Call(receive + 7) == lookup)
                    ++notifications;
            }
        }
    };
    verifyPublisher("48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B D0 4C 8D 85 ?? ?? ?? ?? 48 8B CF E8",
        "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 3B D8 0F 85");
    verifyPublisher("48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B D0 4C 8D 45 ?? 48 8B CB E8",
        "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 3B F0 0F 85");
    if (notifications != 1)
        return fail("curve point notification receiver");

    table["ToneCurve_PixelDialog"] = pixelDialog;
    table["ToneCurve_LayerDialog"] = layerDialog;
    table["ToneCurve_PointMove"] = pointMove;
    table["ToneCurve_PixelEvent"] = pixel;
    table["ToneCurve_LayerEvent"] = layer;
    table["ToneCurve_PublishControlEvent"] = publish;
    table["ToneCurve_EventId"] = lookup;
    table["ToneCurve_ControlChangedToken"] = release;
    table["ToneCurve_WidgetEventToken"] = widgetEvent;
    table["ToneCurve_LayerChangedToken"] = layerChanged;
    table["ToneCurve_TimerToken"] = timer;
    log << "Tone curve live preview: verified pixel and correction layer dialogs, point change notification, and native timers.\n";
    return true;
}
