#pragma once

#include <cstdint>

#include <AuditKinds.h>

struct ActionEvent;
struct GameId;

/**
 * What this game tells the sync audit of a fight: the actions its own actors perform, how its copies took their owners' actions, and the projectiles it launched or replayed.
 * Each goes out with the next audit report (AuditService); the server matches them across the games that should see them.
 */
namespace FightAudit
{
/** What a game did with a fight event. */
enum Outcome : int64_t
{
    kRefused = AuditKinds::kEventRefused,             //!< the game refused it: an action the copy's graph would not take, a projectile it would not launch
    kPlayed = AuditKinds::kEventDone,                 //!< played or launched
    kNotPlayedDead = AuditKinds::kEventDeadHere,      //!< the copy lies dead here, so it plays nothing more
    kNoSuchFormHere = AuditKinds::kEventNoSuchFormHere, //!< the projectile exists in its shooter's game only: a mod missing here, or a spell a mod made there while playing
    kNotShownHere = AuditKinds::kEventNotShownHere,   //!< this game does not show the actor as the event needs: a creature of another graph, a shooter not loaded, a paused game
};

/**
 * Note an action this game's own actor performed, at its own moment, when it belongs to a fight.
 *
 * @param acAction The action, with its moment on the server's clock.
 */
void NoteOwnAction(const ActionEvent& acAction) noexcept;

/**
 * Note how a copy took one of its owner's fight actions.
 * One replayed long after its owner's moment, as a copy arriving in a fight replays its owner's last actions, is no moment of this fight and is left out.
 *
 * @param aFormId The copy.
 * @param acAction The owner's action, with the owner's moment of it.
 * @param aOutcome What the copy did with it.
 */
void NoteReplay(uint32_t aFormId, const ActionEvent& acAction, Outcome aOutcome) noexcept;

/**
 * Note a projectile this game launched for its own shooter, or replayed, or did not, for another game's.
 *
 * @param aShooterServerId The shooter's server id.
 * @param acProjectileBase The projectile's GameId, as both games send it.
 * @param aOutcome What this game did with it.
 */
void NoteProjectile(uint32_t aShooterServerId, const GameId& acProjectileBase, Outcome aOutcome) noexcept;
} // namespace FightAudit
