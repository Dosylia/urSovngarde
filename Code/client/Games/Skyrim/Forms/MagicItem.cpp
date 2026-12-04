#include "MagicItem.h"
#include <Games/TES.h>
#include <Systems/ModSystem.h>
#include <World.h>

bool MagicItem::IsWardSpell() const noexcept
{
    BGSKeyword* pMagicWard = Cast<BGSKeyword>(TESForm::GetById(0x1ea69));

    if (keyword.count > 0 && keyword.Contains(pMagicWard))
        return true;

    // Spells typically don't have keywords, so we must check their effects
    for (const EffectItem* pEffect : listOfEffects)
    {
        if (pEffect->pEffectSetting && pEffect->pEffectSetting->keywordForm.count > 0 && 
            pEffect->pEffectSetting->keywordForm.Contains(pMagicWard))
            return true;
    }

    return false;
}

bool MagicItem::IsInvisibilitySpell() const noexcept
{
    // PR #796 and the "SkyPatcher Keyword Framework" mod both hoist
    // some keywords from the effects up to the spell, because some 
    // spell records are buggy; this fixes things like syncing more ward spells.
    // But the fix can break other things. This is the first one found,
    // Bow of Shadows Invisibility (formID 0xFEXXX805), which doesn't have an 
    // Invisibility keyword. Apparently deliberately, it isn't really a spell but a 
    // condition (readying the bow) that triggers an effect. If it is treated as a 
    // spell, syncing doesn't work. There may be others, if so, there will be a 
    // more general fix but this is the pattern, just needs an array / loop.
    static bool runonce = true; 
    static uint32_t bosFormID = 0;      // Can be an array if more are found.
    if (runonce)
    {
        runonce = false;  
        Mod* pBOSMod = nullptr;
        MagicItem* pSpell  = nullptr;
        if (   (pBOSMod = ModManager::Get()->GetByName("ccbgssse038-bowofshadows.esl")) 
            && (pSpell  = Cast<MagicItem>(TESForm::GetById(pBOSMod->GetFormId(0x805)))))
            bosFormID = pSpell->formID;
    }

    if (formID == bosFormID)
        return false;

    BGSKeyword* pMagicInvisibility = Cast<BGSKeyword>(TESForm::GetById(0x1ea6f));

    if (keyword.count > 0 && keyword.Contains(pMagicInvisibility))
        return true;

    for (const EffectItem* pEffect : listOfEffects)
    {
        if (pEffect->pEffectSetting && pEffect->pEffectSetting->keywordForm.count > 0 &&
            pEffect->pEffectSetting->keywordForm.Contains(pMagicInvisibility))
            return true;
    }
    return false;
}

bool MagicItem::IsHealingSpell() const noexcept
{
    BGSKeyword* pMagicRestoreHealth = Cast<BGSKeyword>(TESForm::GetById(0x1ceb0));
    
    if (keyword.count > 0 && keyword.Contains(pMagicRestoreHealth))
        return true;

    for (const EffectItem* pEffect : listOfEffects)
    {
        if (pEffect->pEffectSetting && pEffect->pEffectSetting->keywordForm.count > 0 &&
            pEffect->pEffectSetting->keywordForm.Contains(pMagicRestoreHealth))
            return true;
    }
    return false;
}

bool MagicItem::IsBuffSpell() const noexcept
{
    switch (formID)
    {
    case 0x4dee8: // Courage
    case 0x4deec: // Rally
    case 0x7e8dd: // Call to Arms
        return true;
    default:
        return false;
    }
}

bool MagicItem::IsBoundWeaponSpell() noexcept
{
    for (EffectItem* pEffect : listOfEffects)
    {
        if (pEffect->pEffectSetting && pEffect->pEffectSetting->eArchetype == EffectArchetypes::ArchetypeID::kBoundWeapon)
            return true;
    }

    return false;
}

bool MagicItem::HasSummonEffect() const noexcept
{
    for (const EffectItem* pEffect : listOfEffects)
    {
        if (pEffect && pEffect->pEffectSetting && pEffect->IsSummonEffect())
            return true;
    }

    return false;
}

EffectItem* MagicItem::GetEffect(const uint32_t aEffectId) noexcept
{
    for (EffectItem* pEffect : listOfEffects)
    {
        if (pEffect->pEffectSetting->formID == aEffectId)
            return pEffect;
    }

    return nullptr;
}

/**
 * Read this item's effects as another game can make them again: magnitude, area, duration, cost and the magic effect's id.
 * An effect without a magic effect is left out.
 *
 * @param aEffects Filled with the effects, in this item's order.
 */
void MagicItem::GetEffects(Vector<Inventory::EffectItem>& aEffects) const noexcept
{
    const ModSystem& modSystem = World::Get().GetModSystem();
    aEffects.clear();
    for (const EffectItem* pEffectItem : listOfEffects)
    {
        if (!pEffectItem || !pEffectItem->pEffectSetting)
            continue;

        Inventory::EffectItem effect;
        effect.Magnitude = pEffectItem->data.fMagnitude;
        effect.Area = pEffectItem->data.iArea;
        effect.Duration = pEffectItem->data.iDuration;
        effect.RawCost = pEffectItem->fRawCost;
        modSystem.GetServerModId(pEffectItem->pEffectSetting->formID, effect.EffectId);
        aEffects.push_back(effect);
    }
}

/**
 * Turn effects another game sent into the game's own, for its manager of player-made items.
 * A magic effect this game does not have is logged and left null in its effect.
 *
 * @param acEffects The effects as sent.
 * @param aEffects Filled with one game effect for each.
 * @return False when a magic effect was not found here.
 */
bool MagicItem::MakeGameEffects(const Vector<Inventory::EffectItem>& acEffects, GameArray<EffectItem>& aEffects) noexcept
{
    const ModSystem& modSystem = World::Get().GetModSystem();
    bool allFound = true;
    aEffects.Resize(static_cast<uint32_t>(acEffects.size()));
    for (uint32_t i = 0; i < acEffects.size(); ++i)
    {
        const Inventory::EffectItem& cEffect = acEffects[i];

        EffectItem effectItem{};
        effectItem.data.fMagnitude = cEffect.Magnitude;
        effectItem.data.iArea = cEffect.Area;
        effectItem.data.iDuration = cEffect.Duration;
        effectItem.fRawCost = cEffect.RawCost;
        effectItem.pEffectSetting = Cast<EffectSetting>(TESForm::GetById(modSystem.GetGameId(cEffect.EffectId)));
        if (!effectItem.pEffectSetting)
        {
            spdlog::error("Effect setting not found: {:X}:{:X}", cEffect.EffectId.ModId, cEffect.EffectId.BaseId);
            allFound = false;
        }

        aEffects[i] = effectItem;
    }
    return allFound;
}
