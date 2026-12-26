#pragma once

#include "MagicItem.h"

#include <Structs/Inventory.h>
#include <Games/Magic/MagicSystem.h>
#include "BGSListForm.h"

struct EnchantmentItem : MagicItem
{
    /**
     * Make an enchantment another game's player made, from its effects.
     *
     * @param aData The enchantment as sent.
     * @return The enchantment, or null when it has no effects or a magic effect of it is not in this game.
     */
    static EnchantmentItem* Create(const Inventory::EnchantmentData& aData) noexcept;

    int32_t iCostOverride;
    int32_t iFlags;
    MagicSystem::CastingType eCastingType;
    int32_t iChargeOverride;
    MagicSystem::Delivery eDelivery;
    MagicSystem::SpellType eSpellType;
    float fChargeTime;
    EnchantmentItem* pBaseEnchantment;
    BGSListForm* pWornRestrictions;
};

static_assert(sizeof(EnchantmentItem) == 0xC0);
