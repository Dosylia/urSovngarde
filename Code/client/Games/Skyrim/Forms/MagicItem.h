#pragma once

#include <Forms/TESBoundObject.h>
#include <Forms/EffectSetting.h>
#include <Forms/BGSKeyword.h>
#include <Magic/EffectItem.h>
#include <Components/BGSKeywordForm.h>
#include <Components/TESFullName.h>
#include <Structs/Inventory.h>

struct MagicItem : TESBoundObject
{
    bool IsWardSpell() const noexcept;
    bool IsInvisibilitySpell() const noexcept;
    bool IsHealingSpell() const noexcept;
    bool IsBuffSpell() const noexcept;
    bool IsBoundWeaponSpell() noexcept;
    bool HasSummonEffect() const noexcept;

    EffectItem* GetEffect(const uint32_t aEffectId) noexcept;

    /**
     * Read this item's effects as another game can make them again: magnitude, area, duration, cost and the magic effect's id.
     * An effect without a magic effect is left out.
     *
     * @param aEffects Filled with the effects, in this item's order.
     */
    void GetEffects(Vector<Inventory::EffectItem>& aEffects) const noexcept;

    /**
     * Turn effects another game sent into the game's own, for its manager of player-made items.
     * A magic effect this game does not have is logged and left null in its effect.
     *
     * @param acEffects The effects as sent.
     * @param aEffects Filled with one game effect for each.
     * @return False when a magic effect was not found here.
     */
    static bool MakeGameEffects(const Vector<Inventory::EffectItem>& acEffects, GameArray<EffectItem>& aEffects) noexcept;

    TESFullName fullName;
    BGSKeywordForm keyword;
    GameArray<EffectItem*> listOfEffects;
    int32_t iHostileCount;
    EffectSetting* pAVEffectSetting;
    uint32_t uiPreloadCount;
    void* pPreloadItem;
};

static_assert(sizeof(MagicItem) == 0x90);
