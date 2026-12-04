#pragma once

#include "MagicItem.h"

#include <Structs/Inventory.h>

/** A potion, poison or food; one a player brewed is made by the game's manager of player-made items and has a temporary form id. */
struct AlchemyItem : MagicItem
{
    /**
     * Make a potion or poison another game brewed, from its effects; the game hands back the one it already has when the effects are equal.
     * The item carries one reference of the manager's that the caller releases, as BrewedItem does.
     *
     * @param acData The brew as sent.
     * @return The item, or null when a magic effect of the brew is not in this game.
     */
    static AlchemyItem* Create(const Inventory::PotionData& acData) noexcept;

    /**
     * Whether this is a poison, put on a weapon, rather than a potion to drink.
     *
     * @return True for a poison.
     */
    [[nodiscard]] bool IsPoison() const noexcept;

    /**
     * Read this item as a brew another game can make again: whether it is a poison, and its effects.
     *
     * @param aData Filled with the brew.
     */
    void GetPotionData(Inventory::PotionData& aData) const noexcept;

    uint8_t unk90[0x138 - 0x90];
    int32_t iCostOverride;
    uint32_t uiFlags;
    uint8_t unk140[0x168 - 0x140];
};

static_assert(offsetof(AlchemyItem, uiFlags) == 0x13C);
static_assert(sizeof(AlchemyItem) == 0x168);

/** A potion or poison another game brewed, made here from its effects, with the manager's reference held for as long as this object lives. */
class BrewedItem
{
public:
    /**
     * Make the brew, when there is one: an item that is no brew makes nothing.
     *
     * @param acData The brew as sent; empty for every other item.
     */
    explicit BrewedItem(const Inventory::PotionData& acData) noexcept;

    /**
     * Release the reference the making took; the item stays while an inventory or a weapon still counts it.
     */
    ~BrewedItem() noexcept;

    BrewedItem(const BrewedItem&) = delete;
    BrewedItem& operator=(const BrewedItem&) = delete;

    /**
     * The brew made in this game.
     *
     * @return The item, or null when there was no brew or it could not be made.
     */
    [[nodiscard]] AlchemyItem* Get() const noexcept { return m_pItem; }

    /**
     * Count the items just put in an inventory as held, one manager reference each, as the game's own brewing does.
     *
     * @param aCount How many were put in.
     */
    void CountAsHeld(int32_t aCount) const noexcept;

private:
    AlchemyItem* m_pItem{};
};
