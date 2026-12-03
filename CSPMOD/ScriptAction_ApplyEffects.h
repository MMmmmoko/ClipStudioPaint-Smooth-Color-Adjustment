#pragma once

#include "LayerObject.h"

#include <atomic>
#include <vector>

class ScriptAction_ApplyEffects
{
public:
    static bool Available() { return LayerObject::ApplyEffectAvailable(); }
    static void Enable();
    static void Disable();
    static bool IsEnabled() { return isEnabled; }

    bool CheckHasEffects();
    void DoInit();
    void DoProcessLayer();
    bool IsEnd() const { return _isEnd; }
    void GetProgress(uint32_t* processed, uint32_t* total) const
    {
        *processed = _processedLayerCount;
        *total = _totalLayerCount;
    }

private:
    const char* ApplyForLayer(LayerObject root, const std::vector<int>& path);

    static inline bool isEnabled = false;

    uintptr_t documentRoot = 0;
    LayerObject effectsGroup;
    int effectsGroupIndex = -1;
    std::atomic<uint32_t> _processedLayerCount = 0;
    std::atomic<uint32_t> _totalLayerCount = 0;
    std::atomic<bool> _isEnd = false;
    std::vector<std::vector<int>> targetLayers;
};

