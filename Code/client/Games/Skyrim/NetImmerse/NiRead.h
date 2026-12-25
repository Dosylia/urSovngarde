#pragma once

#include <NetImmerse/NiLayout.h>

#include <array>
#include <cstdint>
#include <cstring>

/**
 * Plain reads of the game's scene graph objects through raw offsets (NiLayout), shared by the code that walks bodies.
 * A read here does no checking: the caller makes sure the object is alive.
 */
namespace NiRead
{
//! NiObject::AsNode in the virtual table.
constexpr uint32_t kVTableAsNodeSlot = 3;

//! The sheaths a right-hand weapon is put in; a skeleton's weapon styles move these same nodes under another parent.
constexpr std::array<const char*, 5> kRightHandSheaths{"WeaponSword", "WeaponDagger", "WeaponAxe", "WeaponMace", "WeaponBack"};

//! Where a bow hangs while it is put away.
constexpr const char* kBowSheath = "WeaponBow";

/**
 * Read a field of a scene graph object at a raw offset.
 *
 * @param apObject The object.
 * @param aOffset Where the field is.
 * @return The field.
 */
template <class T> T& At(void* apObject, const uint32_t aOffset) noexcept
{
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(apObject) + aOffset);
}

/**
 * Read an object's name.
 *
 * @param apObject The object.
 * @return Its name; may be null.
 */
inline const char* GetName(void* apObject) noexcept
{
    return At<const char*>(apObject, NiLayout::kNameOffset);
}

/**
 * Ask an object for itself as a node.
 *
 * @param apObject The object.
 * @return It as a node; null when it is not one.
 */
inline void* AsNode(void* apObject) noexcept
{
    using TAsNode = void*(__fastcall*)(void*);
    auto** ppVTable = *static_cast<void***>(apObject);
    return reinterpret_cast<TAsNode>(ppVTable[kVTableAsNodeSlot])(apObject);
}

/**
 * Where a node keeps its children: an array of slots, some of them empty.
 */
struct ChildSlots
{
    void** pSlots = nullptr; // the array; null when the node has none
    uint16_t Count = 0;      // how many slots the array has, empty ones included
};

/**
 * Read where a node keeps its children.
 * A plain read, cheap enough for every frame; the node watches read the same array through NodeWatch::ReadChildSlots, guarded, as their nodes may be freed.
 *
 * @param apNode A node, as AsNode gives it.
 * @return Its slot array, null when it has none, and how many slots it says it has.
 */
inline ChildSlots ChildSlotsOf(void* apNode) noexcept
{
    return {At<void**>(apNode, NiLayout::kChildSlotsOffset), At<uint16_t>(apNode, NiLayout::kChildCountOffset)};
}

/**
 * Tell whether a weapon hangs first in a sheath node, as the game's draw moves it from there.
 * The draw moves the first child slot only, so a scabbard ("Scb") or an empty first slot does not count.
 *
 * @param apSheath The sheath node; null for none.
 * @return True when its first slot holds a weapon.
 */
inline bool HoldsWeaponFirst(void* apSheath) noexcept
{
    void* pNode = apSheath ? AsNode(apSheath) : nullptr;
    if (!pNode)
        return false;
    const ChildSlots cSlots = ChildSlotsOf(pNode);
    void* pFirst = cSlots.pSlots && cSlots.Count > 0 ? cSlots.pSlots[0] : nullptr;
    const char* pName = pFirst ? GetName(pFirst) : nullptr;
    return pFirst && (!pName || _stricmp(pName, "Scb") != 0);
}
} // namespace NiRead
