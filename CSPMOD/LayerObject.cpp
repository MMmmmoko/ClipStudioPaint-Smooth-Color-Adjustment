#include "CSPMOD.h"
#include "AddressTable.h"
#include "LayerObject.h"

#include <climits>
#include <cstring>
#include <utility>

namespace
{
using Action = void (*)(LayerObject*);
using Select = void (*)(LayerObject*, LayerObject*, int, int, int);
using ReadLayer = LayerObject* (*)(uintptr_t, LayerObject*);

static_assert(sizeof(LayerObject) == 2 * sizeof(uintptr_t));

struct NativeString
{
    uintptr_t words[6]{};
};

using ConstructString = NativeString* (*)(NativeString*);
using DestroyString = void (*)(NativeString*);
using ReadLabelResource = LayerObject* (*)(LayerObject*);
using LookupLabel = void (*)(NativeString*, uint32_t, LayerObject*);
using Merge = int (*)(LayerObject*, const NativeString*, int, int, int*);

const void* controllerRoot = nullptr;
ReadLayer readCurrent = nullptr;
ReadLayer readParent = nullptr;
Select selectLayer = nullptr;
Action duplicateLayer = nullptr;
Action moveUp = nullptr;
Action moveDown = nullptr;
Action mergeSelected = nullptr;
Merge mergeDown = nullptr;
ConstructString constructString = nullptr;
DestroyString destroyString = nullptr;
ReadLabelResource readLabelResource = nullptr;
LookupLabel lookupLabel = nullptr;
uint32_t mergeLabel = 0;
uint32_t groupFlags = 0;
uint32_t childrenOffset = 0;

// These PWLayer fields have identical meanings and offsets on the verified layouts.
constexpr uintptr_t namePointer = 0x138;
constexpr uintptr_t nameLength = 0x148;
constexpr uintptr_t nameInline = 0x150;
constexpr uintptr_t selectionFlags = 0x16c;
constexpr uintptr_t visibilityFlags = 0x170;
constexpr uintptr_t lockFlags = 0x174;
constexpr uintptr_t clippingFlags = 0x178;

bool IsReadable(const LayerObject& layer)
{
    return layer.ptr && childrenOffset &&
        CSPMOD::IsPtrValid(layer.ptr, childrenOffset + 2 * sizeof(uintptr_t));
}

void Retain(const LayerObject& reference)
{
    InterlockedIncrement(reinterpret_cast<LONG*>(reference.ptr_ref + 8));
}

void Release(const LayerObject& reference)
{
    if (!reference.ptr_ref ||
        InterlockedDecrement(reinterpret_cast<LONG*>(reference.ptr_ref + 8)) != 0)
        return;

    using ReleaseFunction = void (*)(uintptr_t);
    const auto* vtable = *reinterpret_cast<ReleaseFunction**>(reference.ptr_ref);
    vtable[1](reference.ptr_ref);
    if (InterlockedDecrement(reinterpret_cast<LONG*>(reference.ptr_ref + 12)) == 0)
        vtable[2](reference.ptr_ref);
}

struct OwnedLayer
{
    LayerObject value{};
    ~OwnedLayer() { Release(value); }
};

LayerObject GetController()
{
    uintptr_t dispatcher = 0;
    LayerObject controller;
    // URApplication embeds the dispatcher at +0x148 and owns the canvas model at +0x318.
    if (!controllerRoot || !CSPMOD::TryGetValue(controllerRoot, &dispatcher) || !dispatcher ||
        !CSPMOD::TryGetValue(dispatcher + 0x1d0, &controller) || !controller.ptr || !controller.ptr_ref ||
        !CSPMOD::IsPtrValid(controller.ptr, 0x108) || !CSPMOD::IsPtrValid(controller.ptr_ref, 16))
        return {};
    return controller;
}

bool Run(Action action)
{
    auto controller = GetController();
    if (!action || !controller.ptr)
        return false;
    // These native actions take the shared reference by value and destroy that copy.
    Retain(controller);
    action(&controller);
    return true;
}

bool TestFlag(const LayerObject& layer, uintptr_t offset, uint8_t mask)
{
    uint8_t value = 0;
    return layer.ptr && CSPMOD::TryGetValue(layer.ptr + offset, &value) && (value & mask);
}

void SetFlag(const LayerObject& layer, uintptr_t offset, uint8_t mask, bool enabled)
{
    if (!IsReadable(layer))
        return;
    auto& value = *reinterpret_cast<uint8_t*>(layer.ptr + offset);
    value = enabled ? value | mask : value & ~mask;
}

struct ChildRange
{
    uintptr_t begin;
    uintptr_t end;
};

ChildRange GetChildren(const LayerObject& layer)
{
    ChildRange range{};
    if (!IsReadable(layer) || !CSPMOD::TryGetValue(layer.ptr + childrenOffset, &range) ||
        range.end < range.begin || (range.end - range.begin) % sizeof(LayerObject) != 0 ||
        (range.end - range.begin) / sizeof(LayerObject) > INT_MAX ||
        (range.end != range.begin && !CSPMOD::IsPtrValid(range.begin, range.end - range.begin)))
        return {};
    return range;
}
}

void LayerObject::Init()
{
    controllerRoot = AddressTable::GetAddress("LayerObject_Base");
    readCurrent = reinterpret_cast<ReadLayer>(AddressTable::GetAddress("LayerObject_CurrentLayer"));
    readParent = reinterpret_cast<ReadLayer>(AddressTable::GetAddress("LayerObject_Parent"));
    selectLayer = reinterpret_cast<Select>(AddressTable::GetAddress("LayerObject_SelectThisLayer_Func"));
    duplicateLayer = reinterpret_cast<Action>(AddressTable::GetAddress("LayerObject_Duplicate_Func"));
    moveUp = reinterpret_cast<Action>(AddressTable::GetAddress("LayerObject_MoveUp_Func"));
    moveDown = reinterpret_cast<Action>(AddressTable::GetAddress("LayerObject_MoveDown_Func"));
    mergeSelected = reinterpret_cast<Action>(AddressTable::GetAddress("LayerObject_MergeSelect_Func"));
    mergeDown = reinterpret_cast<Merge>(AddressTable::GetAddress("LayerObject_MergeDown_Func"));
    constructString = reinterpret_cast<ConstructString>(AddressTable::GetAddress("LayerObject_StringConstruct"));
    destroyString = reinterpret_cast<DestroyString>(AddressTable::GetAddress("LayerObject_StringDestroy"));
    readLabelResource = reinterpret_cast<ReadLabelResource>(AddressTable::GetAddress("LayerObject_LabelResource"));
    lookupLabel = reinterpret_cast<LookupLabel>(AddressTable::GetAddress("LayerObject_LabelLookup"));

    if (const auto* label = static_cast<const uint8_t*>(AddressTable::GetAddress("LayerObject_MergeLabel")))
        memcpy(&mergeLabel, label + 4, sizeof(mergeLabel));
    if (const auto* group = static_cast<const uint8_t*>(AddressTable::GetAddress("LayerObject_Group")))
        memcpy(&groupFlags, group + 2, sizeof(groupFlags));
    if (const auto* count = static_cast<const uint8_t*>(AddressTable::GetAddress("LayerObject_ChildCount")))
        memcpy(&childrenOffset, count + 10, sizeof(childrenOffset));
}

bool LayerObject::ApplyEffectAvailable()
{
    return controllerRoot && readCurrent && readParent && selectLayer && duplicateLayer &&
        moveUp && moveDown && mergeSelected && mergeDown && constructString && destroyString &&
        readLabelResource && lookupLabel && mergeLabel &&
        ((childrenOffset == 0x1e0 && groupFlags == 0x1bc) ||
         (childrenOffset == 0x1e8 && groupFlags == 0x1c4));
}

LayerObject LayerObject::GetCurrentLayer()
{
    const auto controller = GetController();
    if (!readCurrent || !controller.ptr)
        return {};
    OwnedLayer current;
    readCurrent(controller.ptr, &current.value);
    return IsReadable(current.value) ? current.value : LayerObject{};
}

LayerObject LayerObject::GetCurrentRoot()
{
    const auto controller = GetController();
    if (!readCurrent || !readParent || !controller.ptr)
        return {};

    OwnedLayer current;
    readCurrent(controller.ptr, &current.value);
    for (int depth = 0; depth < 1024 && IsReadable(current.value); ++depth)
    {
        OwnedLayer parent;
        readParent(current.value.ptr, &parent.value);
        if (!parent.value.ptr)
            return current.value;
        if (parent.value.ptr == current.value.ptr)
            return {};
        std::swap(current.value, parent.value);
    }
    return {};
}

int LayerObject::GetChildLayerCount() const
{
    const auto children = GetChildren(*this);
    return static_cast<int>((children.end - children.begin) / sizeof(LayerObject));
}

LayerObject LayerObject::GetChildAt(int index) const
{
    const auto children = GetChildren(*this);
    if (index < 0 || static_cast<size_t>(index) >= (children.end - children.begin) / sizeof(LayerObject))
        return {};
    LayerObject child;
    if (!CSPMOD::TryGetValue(children.begin + index * sizeof(LayerObject), &child) || !IsReadable(child))
        return {};
    return child;
}

LayerObject LayerObject::GetChildAt_TopToBottom(int index) const
{
    return index < 0 ? LayerObject{} : GetChildAt(GetChildLayerCount() - 1 - index);
}

std::wstring_view LayerObject::GetName() const
{
    const wchar_t* name = nullptr;
    uint32_t length = 0;
    if (!IsReadable(*this) || !CSPMOD::TryGetValue(ptr + namePointer, &name) ||
        !CSPMOD::TryGetValue(ptr + nameLength, &length) || !length)
        return {};
    if (!name)
        name = reinterpret_cast<const wchar_t*>(ptr + nameInline);
    if (!CSPMOD::IsPtrValid(name, static_cast<size_t>(length) * sizeof(wchar_t)))
        return {};
    return {name, length};
}

bool LayerObject::SetSelect() const
{
    auto controller = GetController();
    if (!selectLayer || !controller.ptr || !IsReadable(*this) ||
        !ptr_ref || !CSPMOD::IsPtrValid(ptr_ref, 16))
        return false;

    auto layer = *this;
    Retain(controller);
    Retain(layer);
    selectLayer(&controller, &layer, 1, 0, 0);
    return true;
}

void LayerObject::AddSelect() const { SetFlag(*this, selectionFlags, 1, true); }
bool LayerObject::IsLocked() const { return TestFlag(*this, lockFlags, 1); }
bool LayerObject::IsVisible() const { return TestFlag(*this, visibilityFlags, 1); }
bool LayerObject::IsLayerMaskVisible() const { return TestFlag(*this, visibilityFlags, 2); }
bool LayerObject::HasLayerClippingMask() const { return TestFlag(*this, clippingFlags, 1); }
bool LayerObject::IsGroup() const { return groupFlags && TestFlag(*this, groupFlags, 1); }
bool LayerObject::IsGroupOpen() const { return IsGroup() && !TestFlag(*this, groupFlags, 0x10); }
bool LayerObject::IsAdjustLayer() const { return TestFlag(*this, 0x10, 1); }

void LayerObject::SetVisibility(bool visible) const { SetFlag(*this, visibilityFlags, 1, visible); }
void LayerObject::SetLayerMaskVisibility(bool visible) const { SetFlag(*this, visibilityFlags, 2, visible); }
void LayerObject::SetLocked(bool locked) const { SetFlag(*this, lockFlags, 1, locked); }
void LayerObject::SetLayerClippingMask(bool clipped) const { SetFlag(*this, clippingFlags, 1, clipped); }
void LayerObject::SetGroupOpen(bool open) const
{
    if (IsGroup())
        SetFlag(*this, groupFlags, 0x10, !open);
}

bool LayerObject::Duplicate() { return Run(duplicateLayer); }
bool LayerObject::MoveUp() { return Run(moveUp); }
bool LayerObject::MoveDown() { return Run(moveDown); }
bool LayerObject::MergeSelect() { return Run(mergeSelected); }

bool LayerObject::MergeDown()
{
    auto controller = GetController();
    if (!ApplyEffectAvailable() || !controller.ptr)
        return false;

    LayerObject resource;
    readLabelResource(&resource);
    if (!resource.ptr)
    {
        Release(resource);
        return false;
    }

    NativeString label;
    constructString(&label);
    lookupLabel(&label, mergeLabel, &resource);

    Retain(controller);
    // The non-interactive branch reads this option if the lower layer has a mask.
    // 1 preserves the lower mask, matching the dialog's result code 4.
    int preserveLowerMask = 1;
    const int result = mergeDown(&controller, &label, 0, 0, &preserveLowerMask);
    destroyString(&label);
    return result != 0;
}

