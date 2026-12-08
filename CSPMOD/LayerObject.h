#pragma once

#include <cstdint>
#include <iosfwd>
#include <string_view>

namespace Json { class Value; }

class LayerObject
{
public:
    static bool LocateCanvasController(const uint8_t* image, uint32_t imageSize, uint32_t textRva,
        uint32_t textSize, uint32_t unwindRva, uint32_t unwindSize, Json::Value& entries, std::ostream& log);
    static bool Locate(const uint8_t* image, uint32_t imageSize, uint32_t textRva, uint32_t textSize,
        uint32_t unwindRva, uint32_t unwindSize, Json::Value& entries, std::ostream& log);
    static void Init();
    static bool CanvasControllerAvailable();
    static bool ApplyEffectAvailable();

    // The host UI thread borrows this reference from the main application.
    static LayerObject GetCanvasController();
    static LayerObject GetCurrentLayer();
    static LayerObject GetCurrentRoot();

    int GetChildLayerCount() const;
    LayerObject GetChildAt(int index) const;
    LayerObject GetChildAt_TopToBottom(int index) const;
    bool SetSelect() const;
    void AddSelect() const;

    std::wstring_view GetName() const;
    bool IsLocked() const;
    bool IsVisible() const;
    bool IsLayerMaskVisible() const;
    bool HasLayerClippingMask() const;
    bool IsGroup() const;
    bool IsGroupOpen() const;
    bool IsAdjustLayer() const;

    void SetVisibility(bool visible) const;
    void SetLayerMaskVisibility(bool visible) const;
    void SetLocked(bool locked) const;
    void SetLayerClippingMask(bool clipped) const;
    void SetGroupOpen(bool open = true) const;

    static bool Duplicate();
    static bool MoveUp();
    static bool MoveDown();
    static bool MergeDown();
    static bool MergeSelect();

    uintptr_t ptr = 0;
    uintptr_t ptr_ref = 0;
};

