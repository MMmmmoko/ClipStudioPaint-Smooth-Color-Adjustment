#include "ScriptAction_ApplyEffects.h"

#include <SDL3/SDL.h>

namespace
{
void CloseGroups(LayerObject group)
{
    if (!group.IsGroup())
        return;
    group.SetGroupOpen(false);
    if (!group.IsLocked())
        for (int i = 0; i < group.GetChildLayerCount(); ++i)
            CloseGroups(group.GetChildAt(i));
}

void CollectTargets(LayerObject group, int first, std::vector<int>& path,
    std::vector<std::vector<int>>& targets)
{
    const auto count = group.GetChildLayerCount();
    for (int i = first; i < count; ++i)
    {
        const auto layer = group.GetChildAt_TopToBottom(i);
        if (!layer.ptr || layer.IsLocked() || layer.IsAdjustLayer())
            continue;
        path.push_back(i);
        if (layer.IsGroup())
            CollectTargets(layer, 0, path, targets);
        else
            targets.push_back(path);
        path.pop_back();
    }
}

bool Select(LayerObject layer)
{
    return layer.SetSelect() && LayerObject::GetCurrentLayer().ptr == layer.ptr;
}

struct LayerFlags
{
    bool visible;
    bool maskVisible;
    bool clipped;

    void Restore(LayerObject layer) const
    {
        layer.SetVisibility(visible);
        layer.SetLayerMaskVisibility(maskVisible);
        layer.SetLayerClippingMask(clipped);
    }
};
}

void ScriptAction_ApplyEffects::Enable()
{
    isEnabled = Available();
}

void ScriptAction_ApplyEffects::Disable()
{
    isEnabled = false;
}

bool ScriptAction_ApplyEffects::CheckHasEffects()
{
    if (!isEnabled)
        return false;

    const auto root = LayerObject::GetCurrentRoot();
    const auto count = root.GetChildLayerCount();
    for (int i = 0; i < count - 1; ++i)
    {
        const auto layer = root.GetChildAt_TopToBottom(i);
        if (!layer.IsGroup() || layer.IsLocked() || !layer.GetChildLayerCount())
            continue;

        const auto name = layer.GetName();
        if (name == L"EFFECTS" || name == L"Effects" || name == L"effects" || name == L"后期")
        {
            documentRoot = root.ptr;
            effectsGroup = layer;
            effectsGroupIndex = i;
            return true;
        }
    }
    return false;
}

void ScriptAction_ApplyEffects::DoInit()
{
    const auto root = LayerObject::GetCurrentRoot();
    if (!root.ptr || root.ptr != documentRoot ||
        root.GetChildAt_TopToBottom(effectsGroupIndex).ptr != effectsGroup.ptr ||
        effectsGroup.IsLocked() || !effectsGroup.GetChildLayerCount())
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "ApplyEffects: the source document or effects group changed.");
        _isEnd = true;
        return;
    }

    std::vector<int> path;
    CollectTargets(root, effectsGroupIndex + 1, path, targetLayers);
    _totalLayerCount = static_cast<uint32_t>(targetLayers.size());
    SDL_Log("ApplyEffects: %u target layers.", _totalLayerCount.load());
    if (targetLayers.empty())
    {
        _isEnd = true;
        return;
    }

    for (int i = 0; i <= effectsGroupIndex; ++i)
        root.GetChildAt_TopToBottom(i).SetGroupOpen(false);
    for (int i = effectsGroupIndex + 1; i < root.GetChildLayerCount(); ++i)
        CloseGroups(root.GetChildAt_TopToBottom(i));
}

void ScriptAction_ApplyEffects::DoProcessLayer()
{
    if (_isEnd)
        return;

    const auto root = LayerObject::GetCurrentRoot();
    if (!root.ptr || root.ptr != documentRoot ||
        root.GetChildAt_TopToBottom(effectsGroupIndex).ptr != effectsGroup.ptr ||
        effectsGroup.IsLocked() || !effectsGroup.GetChildLayerCount())
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "ApplyEffects: the source document or effects group changed.");
        _isEnd = true;
        return;
    }

    if (_processedLayerCount == _totalLayerCount)
    {
        effectsGroup.SetLocked(true);
        effectsGroup.SetVisibility(false);
        // Keep the existing canvas refresh through native layer order changes.
        if (Select(effectsGroup) && LayerObject::MoveDown() &&
            root.GetChildAt_TopToBottom(effectsGroupIndex).ptr != effectsGroup.ptr)
            LayerObject::MoveUp();
        SDL_Log("ApplyEffects: completed %u target layers.", _processedLayerCount.load());
        _isEnd = true;
        return;
    }

    if (const char* stage = ApplyForLayer(root, targetLayers[_processedLayerCount]))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "ApplyEffects: stopped on layer %u/%u at %s.",
            _processedLayerCount.load() + 1, _totalLayerCount.load(), stage);
        _isEnd = true;
        return;
    }
    ++_processedLayerCount;
}

const char* ScriptAction_ApplyEffects::ApplyForLayer(LayerObject root, const std::vector<int>& path)
{
    auto parent = root;
    std::vector<LayerObject> groups;
    for (size_t i = 0; i + 1 < path.size(); ++i)
    {
        parent = parent.GetChildAt_TopToBottom(path[i]);
        if (!parent.IsGroup() || parent.IsLocked())
            return "locating the target folder";
        groups.push_back(parent);
    }

    const int index = path.back();
    const auto original = parent.GetChildAt_TopToBottom(index);
    if (!original.ptr || original.IsGroup() || original.IsLocked() || original.IsAdjustLayer())
        return "locating the target layer";

    for (const auto& group : groups)
        group.SetGroupOpen();
    const LayerFlags flags{original.IsVisible(), original.IsLayerMaskVisible(), original.HasLayerClippingMask()};
    original.SetVisibility(true);
    original.SetLayerMaskVisibility(false);
    original.SetLayerClippingMask(false);

    const auto apply = [&]() -> const char* {
        if (!Select(effectsGroup) || !LayerObject::MoveDown() ||
            root.GetChildAt_TopToBottom(effectsGroupIndex).ptr == effectsGroup.ptr ||
            !LayerObject::MoveUp() ||
            root.GetChildAt_TopToBottom(effectsGroupIndex).ptr != effectsGroup.ptr)
            return "refreshing the target layer";

        const auto count = parent.GetChildLayerCount();
        if (!Select(original) || !LayerObject::Duplicate())
            return "duplicating the target layer";
        const auto target = parent.GetChildAt_TopToBottom(index);
        if (!target.ptr || target.ptr == original.ptr || parent.GetChildLayerCount() != count + 1 ||
            parent.GetChildAt_TopToBottom(index + 1).ptr != original.ptr)
            return "checking the target copy";

        const auto rootCount = root.GetChildLayerCount();
        if (!Select(effectsGroup) || !LayerObject::Duplicate())
            return "duplicating the effects group";
        const auto effects = root.GetChildAt_TopToBottom(effectsGroupIndex);
        if (!effects.IsGroup() || effects.ptr == effectsGroup.ptr ||
            root.GetChildLayerCount() != rootCount + 1 ||
            root.GetChildAt_TopToBottom(effectsGroupIndex + 1).ptr != effectsGroup.ptr)
            return "checking the effects copy";
        effectsGroup.SetGroupOpen(false);
        effects.SetGroupOpen(false);
        if (!Select(effects))
            return "selecting the effects copy";

        int moveCount = -1 - effectsGroupIndex;
        for (const int position : path)
            moveCount += position + 1;
        for (int i = 0; i < moveCount; ++i)
            if (!LayerObject::MoveDown())
                return "moving the effects copy";
        if (parent.GetChildAt_TopToBottom(index).ptr != effects.ptr ||
            parent.GetChildAt_TopToBottom(index + 1).ptr != target.ptr ||
            parent.GetChildAt_TopToBottom(index + 2).ptr != original.ptr)
            return "checking the effects placement";

        effects.SetGroupOpen();
        const auto effectCount = effects.GetChildLayerCount();
        for (int i = 0; i < effectCount; ++i)
            effects.GetChildAt(i).SetLayerClippingMask(true);
        if (!Select(target) || !LayerObject::MoveUp() ||
            effects.GetChildLayerCount() != effectCount + 1 || effects.GetChildAt(0).ptr != target.ptr)
            return "moving the target copy into the effects group";

        for (int i = 1; i < effects.GetChildLayerCount(); ++i)
            effects.GetChildAt(i).AddSelect();
        effects.AddSelect();
        if (!LayerObject::MergeSelect())
            return "merging the effects";

        const auto processed = parent.GetChildAt_TopToBottom(index);
        if (!processed.ptr || processed.IsGroup() || processed.ptr == original.ptr ||
            parent.GetChildAt_TopToBottom(index + 1).ptr != original.ptr)
            return "checking the effects merge";
        processed.SetLayerClippingMask(true);
        if (!Select(processed) || !LayerObject::MoveUp())
            return "refreshing the merged effects";
        if (parent.GetChildAt_TopToBottom(index).ptr != processed.ptr && !LayerObject::MoveDown())
            return "refreshing the merged effects";
        if (parent.GetChildAt_TopToBottom(index).ptr != processed.ptr ||
            parent.GetChildAt_TopToBottom(index + 1).ptr != original.ptr)
            return "checking the layers before merging down";

        original.SetLayerMaskVisibility(flags.maskVisible);
        if (!LayerObject::MergeDown() || parent.GetChildLayerCount() != count)
            return "merging down with the original mask";
        const auto result = parent.GetChildAt_TopToBottom(index);
        if (!result.ptr || result.IsGroup())
            return "checking the completed layer";
        flags.Restore(result);
        return nullptr;
    };
    const auto* failure = apply();

    if (failure)
        for (int i = 0; i < parent.GetChildLayerCount(); ++i)
        {
            const auto layer = parent.GetChildAt(i);
            if (layer.ptr == original.ptr)
            {
                flags.Restore(layer);
                break;
            }
        }

    for (const auto& group : groups)
        group.SetGroupOpen(false);
    if (root.GetChildAt_TopToBottom(effectsGroupIndex).ptr == effectsGroup.ptr)
    {
        effectsGroup.SetGroupOpen(false);
        Select(effectsGroup);
    }
    return failure;
}

