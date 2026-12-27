#include <TiltedOnlinePCH.h>

#include <Audit/FightAudit.h>
#include <Audit/CombatActions.h>

#include <AuditKinds.h>
#include <Structs/ActionEvent.h>
#include <Services/AuditService.h>
#include <Structs/GameId.h>
#include <World.h>

namespace FightAudit
{
namespace
{
//! A replay later than this after its owner's moment is a copy catching up, not this fight.
constexpr uint64_t cLatestReplayMs = 3000;
} // namespace

/**
 * Note an action this game's own actor performed, at its own moment, when it belongs to a fight.
 *
 * @param acAction The action, with its moment on the server's clock.
 */
void NoteOwnAction(const ActionEvent& acAction) noexcept
{
    if (CombatActions::IsCombatAction(acAction.EventName.c_str()))
        AuditService::NoteFormEvent(AuditKinds::kAction, acAction.ActorId, acAction.Tick, false, acAction.Tick, {AuditKinds::FingerprintOf(acAction.EventName.c_str()), kPlayed});
}

/**
 * Note how a copy took one of its owner's fight actions.
 * One replayed long after its owner's moment, as a copy arriving in a fight replays its owner's last actions, is no moment of this fight and is left out.
 *
 * @param aFormId The copy.
 * @param acAction The owner's action, with the owner's moment of it.
 * @param aOutcome What the copy did with it.
 */
void NoteReplay(const uint32_t aFormId, const ActionEvent& acAction, const Outcome aOutcome) noexcept
{
    if (!CombatActions::IsCombatAction(acAction.EventName.c_str()))
        return;
    const uint64_t cNow = World::Get().GetTick();
    if (cNow > acAction.Tick + cLatestReplayMs)
        return;
    AuditService::NoteFormEvent(AuditKinds::kAction, aFormId, acAction.Tick, false, 0, {AuditKinds::FingerprintOf(acAction.EventName.c_str()), aOutcome});
}

/**
 * Note a projectile this game launched for its own shooter, or replayed, or did not, for another game's.
 *
 * @param aShooterServerId The shooter's server id.
 * @param acProjectileBase The projectile's GameId, as both games send it.
 * @param aOutcome What this game did with it.
 */
void NoteProjectile(const uint32_t aShooterServerId, const GameId& acProjectileBase, const Outcome aOutcome) noexcept
{
    AuditService::NoteEvent(AuditKinds::kProjectile, aShooterServerId, AuditKinds::PackGameId(acProjectileBase.ModId, acProjectileBase.BaseId), {aOutcome});
}
} // namespace FightAudit
