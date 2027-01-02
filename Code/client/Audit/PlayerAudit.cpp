#include <TiltedOnlinePCH.h>

#include <Audit/PlayerAudit.h>
#include <Audit/GameIdNumbers.h>
#include <Audit/GripAudit.h>
#include <Audit/ShownBody.h>
#include <Audit/ShownGear.h>
#include <Audit/ShownLook.h>

#include <AuditKinds.h>
#include <World.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/TESObjectWEAP.h>
#include <Games/ActorExtension.h>
#include <Interface/UI.h>

#include <cmath>

namespace
{
//! The weapon the game puts in an empty hand that fights.
constexpr uint32_t cFists = 0x1F4;

/**
 * Tell whether an item is a bow.
 *
 * @param apItem The item; null for none.
 * @return True for a bow; false for a crossbow, which hangs in the right hand.
 */
bool IsBow(const TESForm* apItem) noexcept
{
    return apItem && apItem->formType == FormType::Weapon && static_cast<const TESObjectWEAP*>(apItem)->IsBow();
}

/**
 * Tell whether this game's player is choosing a look.
 *
 * @return True while the race menu is open.
 */
bool IsInRaceMenu() noexcept
{
    static const BSFixedString s_raceMenu("RaceSex Menu");
    const UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen(s_raceMenu);
}
} // namespace

/**
 * Keep the world, to find its players at each report.
 *
 * @param aWorld The client's world.
 */
PlayerAudit::PlayerAudit(World& aWorld) noexcept
    : m_world(aWorld)
{
}

/**
 * Add every player character's records to a report.
 *
 * @param aRecords The report's records.
 */
void PlayerAudit::Collect(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    const auto add = [this, &aRecords](const entt::entity aEntity, const uint32_t aServerId)
    {
        const auto* pFormId = m_world.try_get<FormIdComponent>(aEntity);
        Actor* pActor = pFormId ? Cast<Actor>(TESForm::GetById(pFormId->Id)) : nullptr;
        const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (pExtension && pExtension->IsPlayer())
            Add(pActor, aServerId, aRecords);
    };
    const auto localView = m_world.view<LocalComponent>();
    for (const auto cEntity : localView)
        add(cEntity, localView.get<LocalComponent>(cEntity).Id);
    const auto remoteView = m_world.view<RemoteComponent>();
    for (const auto cEntity : remoteView)
        add(cEntity, remoteView.get<RemoteComponent>(cEntity).Id);
}

/**
 * Add one player character's records, when this game shows it: enabled and with its 3D.
 *
 * @param apPlayer The player character, or its copy.
 * @param aServerId Its server id.
 * @param aRecords The report's records.
 */
void PlayerAudit::Add(Actor* apPlayer, const uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    if (apPlayer->IsDisabled() || !apPlayer->GetNiNode())
        return;
    aRecords.push_back(AuditRecord{AuditKinds::kPlayerShown, aServerId, 0, 0, {1}});
    const bool cIsDown = apPlayer->actorState.IsDeadOrDying() || apPlayer->actorState.IsBleedingOut();
    aRecords.push_back(AuditRecord{AuditKinds::kPlayerDown, aServerId, 0, 0, {cIsDown ? 1 : 0}});
    const auto cHealth = static_cast<int64_t>(std::lround(apPlayer->GetActorValue(ActorValueInfo::kHealth)));
    const auto cMostHealth = static_cast<int64_t>(std::lround(apPlayer->GetActorPermanentValue(ActorValueInfo::kHealth)));
    aRecords.push_back(AuditRecord{AuditKinds::kPlayerHealth, aServerId, 0, 0, {cHealth, cMostHealth}});
    // The race menu shows each race tried in it, and the others are told once it closes (PlayerService).
    if (!IsInRaceMenu())
        ShownLook::AddPlayer(m_world.GetModSystem(), apPlayer, aServerId, aRecords);
    ShownGear::AddWornAndShown(m_world.GetModSystem(), apPlayer, aServerId, AuditKinds::kPlayerWorn, AuditKinds::kPlayerDressed, aRecords);
    AddHeld(apPlayer, aServerId, aRecords);
    GripAudit::Add(apPlayer->formID, aServerId, aRecords);
}

/**
 * Add what a player character has in each hand, whether it is drawn, and whether a hand really shows the right one's weapon.
 *
 * @param apPlayer The player character, or its copy.
 * @param aServerId Its server id.
 * @param aRecords The report's records.
 */
void PlayerAudit::AddHeld(Actor* apPlayer, const uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    constexpr uint32_t cLeftHand = 0;
    constexpr uint32_t cRightHand = 1;
    ShownBody::Reading body;
    if (!ShownBody::Read(apPlayer, body))
        return;
    const TESForm* pRight = apPlayer->GetEquippedWeapon(cRightHand);
    const TESForm* pLeft = apPlayer->GetEquippedWeapon(cLeftHand);
    AuditRecord held{AuditKinds::kPlayerHeld, aServerId, 0, 0, {}};
    AddItem(pRight, held.Numbers);
    AddItem(pLeft, held.Numbers);
    held.Numbers.push_back(apPlayer->actorState.IsWeaponDrawn() ? 1 : 0);
    held.Numbers.push_back(pRight && pRight->formType == FormType::Weapon && pRight->formID != cFists ? 1 : 0);
    // A bow counts as the right hand's weapon, but hangs in the left one.
    held.Numbers.push_back(body.RightHandHolds || (IsBow(pRight) && body.LeftHandHolds) ? 1 : 0);
    aRecords.push_back(std::move(held));
}

/**
 * Add a hand's item to a record: its GameId, or the mark of one made at run time; fists count as nothing.
 *
 * @param apItem The item; null for none.
 * @param aNumbers The record's numbers.
 */
void PlayerAudit::AddItem(const TESForm* apItem, TiltedPhoques::Vector<int64_t>& aNumbers) const noexcept
{
    const uint32_t cFormId = apItem && apItem->formID != cFists ? apItem->formID : 0;
    if (AddGameIdNumbers(m_world.GetModSystem(), cFormId, aNumbers))
        return;
    aNumbers.push_back(AuditKinds::kMadeAtRunTime);
    aNumbers.push_back(AuditKinds::kMadeAtRunTime);
}
