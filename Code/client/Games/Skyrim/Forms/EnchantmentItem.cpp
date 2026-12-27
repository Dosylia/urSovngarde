#include "EnchantmentItem.h"

#include <Magic/EffectItem.h>
#include <Games/BGSCreatedObjectManager.h>

/**
 * Make an enchantment another game's player made, from its effects.
 *
 * @param aData The enchantment as sent.
 * @return The enchantment, or null when it has no effects or a magic effect of it is not in this game.
 */
EnchantmentItem* EnchantmentItem::Create(const Inventory::EnchantmentData& aData) noexcept
{
    TP_THIS_FUNCTION(TAddWeaponEnchantment, EnchantmentItem*, void, GameArray<EffectItem>*);
    POINTER_SKYRIMSE(TAddWeaponEnchantment, addWeaponEnchantment, 36165, 35263);
    TP_THIS_FUNCTION(TAddArmorEnchantment, EnchantmentItem*, void, GameArray<EffectItem>*);
    POINTER_SKYRIMSE(TAddArmorEnchantment, addArmorEnchantment, 36166, 35264);

    // TODO: TESCondition?
    // The game names and compares enchantments through their magic effects, so it must not be given a null one.
    GameArray<EffectItem> effects{};
    if (aData.Effects.empty() || !MagicItem::MakeGameEffects(aData.Effects, effects))
        return nullptr;

    BGSCreatedObjectManager* objManager = BGSCreatedObjectManager::Get();

    EnchantmentItem* pItem = nullptr;
    if (aData.IsWeapon)
    {
        pItem = TiltedPhoques::ThisCall(addWeaponEnchantment, objManager, &effects);
    }
    else
    {
        pItem = TiltedPhoques::ThisCall(addArmorEnchantment, objManager, &effects);
    }

    return pItem;
}
