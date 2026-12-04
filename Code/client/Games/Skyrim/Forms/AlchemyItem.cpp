#include "AlchemyItem.h"

#include <Games/BGSCreatedObjectManager.h>

namespace
{
//! The poison flag in the item's flags; the game's own poison check reads the same bit.
constexpr uint32_t kPoisonFlag = 1u << 17;
} // namespace

/**
 * Make a potion or poison another game brewed, from its effects; the game hands back the one it already has when the effects are equal.
 * The item carries one reference of the manager's that the caller releases, as BrewedItem does.
 *
 * @param acData The brew as sent.
 * @return The item, or null when a magic effect of the brew is not in this game.
 */
AlchemyItem* AlchemyItem::Create(const Inventory::PotionData& acData) noexcept
{
    // Both write the item into a smart pointer one pointer wide that holds one reference.
    TP_THIS_FUNCTION(TAddAlchemyItem, void, BGSCreatedObjectManager, AlchemyItem** appItem, GameArray<EffectItem>* apEffects);
    POINTER_SKYRIMSE(TAddAlchemyItem, addPotion, 36167, 36167);
    POINTER_SKYRIMSE(TAddAlchemyItem, addPoison, 36168, 36168);

    // The game names and compares brews through their magic effects, so it must not be given a null one.
    GameArray<EffectItem> effects{};
    if (!MagicItem::MakeGameEffects(acData.Effects, effects))
        return nullptr;

    AlchemyItem* pItem = nullptr;
    TiltedPhoques::ThisCall(acData.IsPoison ? addPoison : addPotion, BGSCreatedObjectManager::Get(), &pItem, &effects);
    return pItem;
}

/**
 * Whether this is a poison, put on a weapon, rather than a potion to drink.
 *
 * @return True for a poison.
 */
bool AlchemyItem::IsPoison() const noexcept
{
    return (uiFlags & kPoisonFlag) != 0;
}

/**
 * Read this item as a brew another game can make again: whether it is a poison, and its effects.
 *
 * @param aData Filled with the brew.
 */
void AlchemyItem::GetPotionData(Inventory::PotionData& aData) const noexcept
{
    aData.IsPoison = IsPoison();
    GetEffects(aData.Effects);
}

/**
 * Make the brew, when there is one: an item that is no brew makes nothing.
 *
 * @param acData The brew as sent; empty for every other item.
 */
BrewedItem::BrewedItem(const Inventory::PotionData& acData) noexcept
{
    if (!acData.IsEmpty())
        m_pItem = AlchemyItem::Create(acData);
}

/**
 * Release the reference the making took; the item stays while an inventory or a weapon still counts it.
 */
BrewedItem::~BrewedItem() noexcept
{
    if (m_pItem)
        BGSCreatedObjectManager::Get()->DecrementRef(m_pItem);
}

/**
 * Count the items just put in an inventory as held, one manager reference each, as the game's own brewing does.
 *
 * @param aCount How many were put in.
 */
void BrewedItem::CountAsHeld(const int32_t aCount) const noexcept
{
    if (!m_pItem)
        return;

    for (int32_t i = 0; i < aCount; ++i)
        BGSCreatedObjectManager::Get()->IncrementRef(m_pItem);
}
