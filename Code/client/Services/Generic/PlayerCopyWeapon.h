#pragma once

struct World;
struct NotifyDrawWeapon;
struct CharacterSpawnRequest;

// Another player's weapon, drawn or sheathed on its copy as its owner has it.
// The copy draws by replaying its owner's draw, and a paused game refuses replays: a sword drawn while this game was paused never showed.
namespace PlayerCopyWeapon
{
/**
 * The owner drew or sheathed: its new state is kept, with fresh timers and counts.
 *
 * @param acMessage The owner's state, relayed by the server.
 */
void OnNotify(const NotifyDrawWeapon& acMessage) noexcept;

/**
 * A copy made, or sent again: on VR a player's copy is watched from its arrival with the owner's state the server sent.
 * A player whose copy arrived with the hands out may never draw again, and a weapon then equipped hangs in the copy's sheath until something moves it.
 * A state kept here that matches the spawn's is left as it is, so the server's routine re-sends do not start the limited tries again.
 * Otherwise, and on flat, an older state kept here is dropped.
 *
 * @param acMessage The spawn, with the owner's weapon state as the server has it.
 */
void OnSpawn(const CharacterSpawnRequest& acMessage) noexcept;

/**
 * Twice a second: a copy that has shown the other state for 1.5 s while this game runs is drawn or sheathed, twice at most for each state received.
 *
 * @param aWorld The world.
 * @param aConnected Whether the game is connected; what is kept is dropped when not.
 */
void Run(World& aWorld, bool aConnected) noexcept;
} // namespace PlayerCopyWeapon
