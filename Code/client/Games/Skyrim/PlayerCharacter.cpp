#include <PlayerCharacter.h>
#include <Games/ActorExtension.h>

#include <Structs/Skyrim/AnimationGraphDescriptor_Master_Behavior.h>
#include <Structs/Skyrim/AnimationGraphDescriptor_VampireLordBehavior.h>

#include <Games/Overrides.h>

#include <Events/InventoryChangeEvent.h>
#include <Events/BeastFormChangeEvent.h>
#include <Events/AddExperienceEvent.h>
#include <Events/SetWaypointEvent.h>
#include <Events/RemoveWaypointEvent.h>
#include <Events/DroppedItemEvents.h>

#include <World.h>

#include <Games/Skyrim/Forms/ActorValueInfo.h>
#include <Games/ActorExtension.h>
#include <Games/TES.h>
#include <Games/References.h>
#include <Forms/TESWorldSpace.h>

#include <Forms/TESObjectCELL.h>
#include <Games/Skyrim/CellRespawnOverrides.h>

#include <ModCompat/BehaviorVar.h>
#include <BSSpinLock.h>

int32_t PlayerCharacter::LastUsedCombatSkill = -1;

TP_THIS_FUNCTION(TPickUpObject, char, PlayerCharacter, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, bool aUnk2);
TP_THIS_FUNCTION(TSetBeastForm, void, void, void* apUnk1, void* apUnk2, bool aEntering);
TP_THIS_FUNCTION(TAddSkillExperience, void, PlayerCharacter, int32_t aSkill, float aExperience);
TP_THIS_FUNCTION(TCalculateExperience, bool, int32_t, float* aFactor, float* aBonus, float* aUnk1, float* aUnk2);
TP_THIS_FUNCTION(TSetWaypoint, void, PlayerCharacter, NiPoint3* apPosition, TESWorldSpace* apWorldSpace);
TP_THIS_FUNCTION(TRemoveWaypoint, void, PlayerCharacter);

static TPickUpObject* RealPickUpObject = nullptr;
static TSetBeastForm* RealSetBeastForm = nullptr;
static TAddSkillExperience* RealAddSkillExperience = nullptr;
static TCalculateExperience* RealCalculateExperience = nullptr;
static TSetWaypoint* RealSetWaypoint = nullptr;
static TRemoveWaypoint* RealRemoveWaypoint = nullptr;

PlayerCharacter* PlayerCharacter::Get() noexcept
{
    POINTER_SKYRIMSE(PlayerCharacter*, s_character, 401069, 401069);

    return *s_character.Get();
}

const GameArray<TintMask*>& PlayerCharacter::GetTints() const noexcept
{
    if (overlayTints)
        return *overlayTints;

    return baseTints;
}

void PlayerCharacter::SetGodMode(bool aSet) noexcept
{
    POINTER_SKYRIMSE(bool, bGodMode, 404238, 517711);
    *bGodMode.Get() = aSet;
}

void PlayerCharacter::SetDifficulty(const int32_t aDifficulty, bool aForceUpdate, bool aExpectGameDataLoaded) noexcept
{
    if (aDifficulty > 5 || aDifficulty < 0)
        return;

    int32_t* difficultySetting = Settings::GetDifficulty();
    *difficultySetting = difficulty = aDifficulty;
}

void PlayerCharacter::AddSkillExperience(int32_t aSkill, float aExperience) noexcept
{
    Skills::Skill skill = Skills::GetSkillFromActorValue(aSkill);
    float oldExperience = GetSkillExperience(skill);

    ScopedExperienceOverride _;

    TiltedPhoques::ThisCall(RealAddSkillExperience, this, aSkill, aExperience);

    float newExperience = GetSkillExperience(skill);
    float deltaExperience = newExperience - oldExperience;

    spdlog::debug("Added {} experience to skill {}", deltaExperience, aSkill);
}

NiPoint3 PlayerCharacter::RespawnPlayer(TESObjectCELL* apSafePointCell, const NiPoint3& acSafePoint) noexcept
{
    // Make bleedout state recoverable
    SetNoBleedoutRecovery(false);

    DispelAllSpells();

    // Reset health to max
    // TODO(cosideci): there's a cleaner way to do this
    ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 1000000);

    // Where the game would have saved last (PlayerService), so the player does not come back beside what killed it.
    if (apSafePointCell)
    {
        const char* cpSafeEditorId = apSafePointCell->GetFormEditorID();
        spdlog::info("RespawnPlayer: at the safe point in cell {:X} '{}', ({:.0f})", apSafePointCell->formID, cpSafeEditorId ? cpSafeEditorId : "", acSafePoint);
        MoveTo(apSafePointCell, acSafePoint);
        SetNoBleedoutRecovery(true);
        return acSafePoint;
    }

    TESObjectCELL* pCell = nullptr;

    if (GetWorldSpace())
    {
        // TP to Whiterun temple when killed in world space
        TES* pTes = TES::Get();
        pCell = ModManager::Get()->GetCellFromCoordinates(pTes->centerGridX, pTes->centerGridY, GetWorldSpace(), false);
    }
    else
    {
        // TP to start of cell when killed in an interior
        pCell = GetSaveParentCell();
    }

    // Fall back to the cell the player is in.
    if (!pCell)
        pCell = GetParentCellEx();

    NiPoint3 pos{};
    NiPoint3 rot{};

    if (!pCell)
    {
        spdlog::warn("RespawnPlayer: no respawn cell found, respawning in place");
        SetNoBleedoutRecovery(true);
        return position;
    }

    // If we find an override position for this respawn cell, we will use that instead of COC.
    const bool cOverride = CellRespawnOverrides::GetRespawnPos(pCell, pos);
    if (!cOverride)
    {
        pCell->GetCOCPlacementInfo(&pos, &rot, true);
    }

    // The overrides are found by the cell's editor id, which Skyrim VR may not keep at run time.
    // An empty name in this log means the overrides can never apply on VR.
    const char* cpEditorId = pCell->GetFormEditorID();
    spdlog::info("RespawnPlayer: in cell {:X} '{}', at {}", pCell->formID, cpEditorId ? cpEditorId : "",
                 cOverride ? "its override position" : "its COC marker");

    MoveTo(pCell, pos);


    // Make bleedout state unrecoverable again for when the player goes down the next time
    SetNoBleedoutRecovery(true);

    return pos;
}

void PlayerCharacter::PayCrimeGoldToAllFactions() noexcept
{
    // Yes, yes, this isn't great, but there's no "pay fines everywhere" function
    //
    // The Skyrim.esm factions below have mod index 0x00, which never changes.
    // The Solstheim one lives in Dragonborn.esm, whose mod index depends on the load order, so it is searched for below.
    const uint32_t cVanillaCrimeFactions[]{0x28170, 0x267E3, 0x29DB0, 0x2816D, 0x2816e, 0x2816C, 0x2816B, 0x267EA, 0x2816F};

    for (uint32_t crimeFactionId : cVanillaCrimeFactions)
    {
        TESFaction* pCrimeFaction = Cast<TESFaction>(TESForm::GetById(crimeFactionId));
        if (!pCrimeFaction)
        {
            spdlog::error("This isn't a crime faction! {:X}", crimeFactionId);
            continue;
        }

        PayFine(pCrimeFaction, false, false);
    }

    // DLC2RavenRockFaction, in whichever load order slot Dragonborn.esm is.
    // No plugin-name lookup is bound in this client, so every mod index is tried once and the result is cached.
    constexpr uint32_t cRavenRockBaseId = 0x018279;
    static uint32_t s_ravenRockId = 0;
    static bool s_searched = false;
    if (!s_searched)
    {
        s_searched = true;
        for (uint32_t modIndex = 1; modIndex < 0xFE; ++modIndex)
        {
            const uint32_t candidate = (modIndex << 24) | cRavenRockBaseId;
            if (Cast<TESFaction>(TESForm::GetById(candidate)))
            {
                s_ravenRockId = candidate;
                spdlog::info("Solstheim crime faction found at {:X} (Dragonborn.esm is load index {:02X})", candidate, modIndex);
                break;
            }
        }
        if (!s_ravenRockId)
            spdlog::info("No Solstheim crime faction on this modlist; Dragonborn.esm is probably not loaded");
    }

    if (s_ravenRockId)
    {
        if (TESFaction* pRavenRock = Cast<TESFaction>(TESForm::GetById(s_ravenRockId)))
            PayFine(pRavenRock, false, false);
    }
}

void PlayerCharacter::SetWaypoint(NiPoint3* apPosition, TESWorldSpace* apWorldSpace) noexcept
{
    return TiltedPhoques::ThisCall(RealSetWaypoint, this, apPosition, apWorldSpace);
}

void PlayerCharacter::RemoveWaypoint() noexcept
{
    return TiltedPhoques::ThisCall(RealRemoveWaypoint, this);
}

/**
 * Tell whether the player is sleeping or waiting: the game's own countdown of the hours still to pass is running.
 *
 * @return True while the game's own sleep or wait runs; false otherwise, and when the game's check is not found.
 */
bool PlayerCharacter::IsSleepingOrWaiting() const noexcept
{
    // The game's check reads the seconds still to pass (+0x8F4 on flat, +0xFE0 on VR); its sleep and wait starts set them to the hours times 3600.
    TP_THIS_FUNCTION(TIsSleepingOrWaiting, bool, const PlayerCharacter);
    POINTER_SKYRIMSE(TIsSleepingOrWaiting, s_isSleepingOrWaiting, 40413, 9000016);
    if (!s_isSleepingOrWaiting.Get())
        return false;

    return TiltedPhoques::ThisCall(s_isSleepingOrWaiting.Get(), this);
}

#ifdef SKYRIMVR
namespace
{
// The game's lock on currentMapMarkers; the game empties the list under it at every load (see VRAddressOverrides.h).
BSSpinLock* MapMarkersLock() noexcept
{
    POINTER_SKYRIMSE(BSSpinLock, s_lock, 404255, 9000013);
    return s_lock.Get();
}
} // namespace

bool PlayerCharacter::CanEditMapMarkers() noexcept
{
    return MapMarkersLock() != nullptr;
}

bool PlayerCharacter::HasMapMarker(uint32_t aHandle) noexcept
{
    BSSpinLock* pLock = MapMarkersLock();
    if (!pLock)
        return false;

    BSScopedSpinLock _(*pLock);
    for (const uint32_t cHandle : currentMapMarkers)
        if (cHandle == aHandle)
            return true;
    return false;
}

bool PlayerCharacter::AddMapMarker(uint32_t aHandle) noexcept
{
    BSSpinLock* pLock = MapMarkersLock();
    if (!pLock || !aHandle)
        return false;

    BSScopedSpinLock _(*pLock);
    for (const uint32_t cHandle : currentMapMarkers)
        if (cHandle == aHandle)
            return false;

    currentMapMarkers.Resize(currentMapMarkers.length + 1);
    currentMapMarkers[currentMapMarkers.length - 1] = aHandle;
    return true;
}

bool PlayerCharacter::RemoveMapMarker(uint32_t aHandle) noexcept
{
    BSSpinLock* pLock = MapMarkersLock();
    if (!pLock)
        return false;

    BSScopedSpinLock _(*pLock);
    for (uint32_t i = 0; i < currentMapMarkers.length; ++i)
    {
        if (currentMapMarkers[i] != aHandle)
            continue;
        std::copy(currentMapMarkers.data + i + 1, currentMapMarkers.data + currentMapMarkers.length, currentMapMarkers.data + i);
        --currentMapMarkers.length;
        return true;
    }
    return false;
}
#endif

char TP_MAKE_THISCALL(HookPickUpObject, PlayerCharacter, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, bool aUnk2)
{
    auto& modSystem = World::Get().GetModSystem();

    Inventory::Entry item{};
    TESObjectREFR::GetServerItemId(*apObject->baseForm, item.BaseId, item.BrewedPotion);
    item.Count = aCount;

    if (apObject->GetExtraDataList() && !ScopedExtraDataOverride::IsOverriden())
    {
        ScopedExtraDataOverride _;
        apThis->GetItemFromExtraData(item, apObject->GetExtraDataList());
    }

    // This is here so that objects that are picked up on both clients, aka non temps, are synced through activation sync.
    // The inventory change event should always be sent to the server, otherwise the server inventory won't be updated.
    // A quest object goes to the others as well: replayed there, the pick-up gives it to this player's copy, and their quest needs one of their own.
    // Their game hands it to its player as it does a looted one (TESObjectREFR::AddOrRemoveItem).
    bool shouldUpdateClients = (apObject->IsTemporary() || item.IsQuestItem) && !ScopedActivateOverride::IsOverriden();
    if (item.IsQuestItem && shouldUpdateClients)
        spdlog::info("QuestItem: picked up quest object {:X} (reference {:X}); sent to the other players", apObject->baseForm->formID, apObject->formID);

    // The player still needs its server entity and ownership epoch so stale inventory events can be rejected.
    if (const auto ownershipToken = Utils::GetLocalOwnershipToken(apThis->formID))
    {
        InventoryChangeEvent event(apThis->formID, std::move(item), false, shouldUpdateClients);
        event.PickedUp = true;
        event.ServerId = ownershipToken->ServerId;
        event.OwnershipEpoch = ownershipToken->OwnershipEpoch;
        World::Get().GetRunner().Trigger(std::move(event));
    }

    // Sent before the pick-up runs, because afterwards the reference is gone.
    // DroppedItemService decides whether the server remembers the item, and if so tells everyone to remove their copy.
    // Placed references count too: one may stand in for another player's drop of the same item.
    // A placed book also carries its cell and position, so other players remove their copy from the table.
    if (apObject->IsTemporary() || !ScopedActivateOverride::IsOverriden())
    {
        ItemPickedUpEvent event{apObject->formID};
        if (!apObject->IsTemporary() && apObject->baseForm->formType == FormType::Book && modSystem.GetServerModId(apObject->formID, event.ObjectId))
        {
            event.PlacedBook = true;
            if (TESObjectCELL* pCell = apObject->GetParentCellEx())
                modSystem.GetServerModId(pCell->formID, event.CellId);
            if (TESWorldSpace* pWorldSpace = apObject->GetWorldSpace())
                modSystem.GetServerModId(pWorldSpace->formID, event.WorldSpaceId);
            event.Position = glm::vec3(apObject->position.x, apObject->position.y, apObject->position.z);
        }
        World::Get().GetRunner().Trigger(std::move(event));
    }

    ScopedInventoryOverride _;

    return TiltedPhoques::ThisCall(RealPickUpObject, apThis, apObject, aCount, aUnk1, aUnk2);
}

void TP_MAKE_THISCALL(HookSetBeastForm, void, void* apUnk1, void* apUnk2, bool aEntering)
{
    if (!aEntering)
    {
        PlayerCharacter::Get()->GetExtension()->GraphDescriptorHash = BehaviorVar::GetHumanoidHash();
        World::Get().GetRunner().Trigger(BeastFormChangeEvent());
    }

    TiltedPhoques::ThisCall(RealSetBeastForm, apThis, apUnk1, apUnk2, aEntering);
}

void TP_MAKE_THISCALL(HookAddSkillExperience, PlayerCharacter, int32_t aSkill, float aExperience)
{
    // TODO: armor skills? sneak?
    static const Set<int32_t> combatSkills{ActorValueInfo::kAlteration, ActorValueInfo::kConjuration, ActorValueInfo::kDestruction, ActorValueInfo::kIllusion, ActorValueInfo::kRestoration, ActorValueInfo::kOneHanded, ActorValueInfo::kTwoHanded, ActorValueInfo::kMarksman, ActorValueInfo::kBlock};

    Skills::Skill skill = Skills::GetSkillFromActorValue(aSkill);
    float oldExperience = apThis->GetSkillExperience(skill);

    TiltedPhoques::ThisCall(RealAddSkillExperience, apThis, aSkill, aExperience);

    float newExperience = apThis->GetSkillExperience(skill);
    float deltaExperience = newExperience - oldExperience;

    spdlog::debug("Skill (AVI): {}, experience: {}", aSkill, deltaExperience);

    if (combatSkills.contains(aSkill))
    {
        spdlog::debug("Set new last used combat skill to {}.", aSkill);
        PlayerCharacter::LastUsedCombatSkill = aSkill;

        World::Get().GetRunner().Trigger(AddExperienceEvent(deltaExperience));
    }
}

bool TP_MAKE_THISCALL(HookCalculateExperience, int32_t, float* aFactor, float* aBonus, float* aUnk1, float* aUnk2)
{
    bool result = TiltedPhoques::ThisCall(RealCalculateExperience, apThis, aFactor, aBonus, aUnk1, aUnk2);

    if (ScopedExperienceOverride::IsOverriden())
    {
        *aFactor = 1.f;
        *aBonus = 0.f;
    }

    return result;
}

void TP_MAKE_THISCALL(HookSetWaypoint, PlayerCharacter, NiPoint3* apPosition, TESWorldSpace* apWorldSpace)
{
    Vector3_NetQuantize position{};
    position.x = apPosition->x;
    position.y = apPosition->y;
    position.z = apPosition->z;

    // The map's world space, or its cell on an interior map: the other players cannot place a waypoint without one.
    if (apWorldSpace)
        World::Get().GetRunner().Trigger(SetWaypointEvent(position, apWorldSpace->formID));

    return TiltedPhoques::ThisCall(RealSetWaypoint, apThis, apPosition, apWorldSpace);
}

void TP_MAKE_THISCALL(HookRemoveWaypoint, PlayerCharacter)
{
    World::Get().GetRunner().Trigger(RemoveWaypointEvent());

    return TiltedPhoques::ThisCall(RealRemoveWaypoint, apThis);
}

static TiltedPhoques::Initializer s_playerCharacterHooks(
    []()
    {
        POINTER_SKYRIMSE(TPickUpObject, s_pickUpObject, 40533, 40533);
        POINTER_SKYRIMSE(TSetBeastForm, s_setBeastForm, 55497, 55497);
        POINTER_SKYRIMSE(TAddSkillExperience, s_addSkillExperience, 40488, 39413);
        POINTER_SKYRIMSE(TCalculateExperience, s_calculateExperience, 27244, 27244);
        POINTER_SKYRIMSE(TSetWaypoint, s_setWaypoint, 40535, 40535);
        POINTER_SKYRIMSE(TRemoveWaypoint, s_removeWaypoint, 40536, 40536);

        RealPickUpObject = s_pickUpObject.Get();
        RealSetBeastForm = s_setBeastForm.Get();
        RealAddSkillExperience = s_addSkillExperience.Get();
        RealCalculateExperience = s_calculateExperience.Get();
        RealSetWaypoint = s_setWaypoint.Get();
        RealRemoveWaypoint = s_removeWaypoint.Get();

        TP_HOOK(&RealPickUpObject, HookPickUpObject);
        TP_HOOK(&RealSetBeastForm, HookSetBeastForm);
        TP_HOOK(&RealAddSkillExperience, HookAddSkillExperience);
        TP_HOOK(&RealCalculateExperience, HookCalculateExperience);
        TP_HOOK(&RealSetWaypoint, HookSetWaypoint);
        TP_HOOK(&RealRemoveWaypoint, HookRemoveWaypoint);
    });
