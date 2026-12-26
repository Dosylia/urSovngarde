#pragma once

#include <cstdint>

struct NiPoint3;
struct TESForm;
struct TESObjectREFR;

/**
 * What this game tells the sync audit of where projectiles land: the first impact of each projectile its own shooter launched, or it replayed for another game's.
 * A shot is known in every game by its shooter and the exact point it left from, as the replay launches from the point the shooter's game sent.
 * The server compares the impact points and what each game's projectile hit.
 */
namespace ImpactAudit
{
/**
 * Start remembering launches, once where projectiles land is hooked; until then nothing is remembered.
 */
void NoteHooked() noexcept;

/**
 * Remember a projectile launched here, so its first impact can be told.
 *
 * @param apProjectile The projectile launched.
 * @param apBase Its projectile form, to tell it from another projectile made later at the same address.
 * @param aShooterFormId The shooter, by form id here.
 * @param acOrigin The point it was launched from, as the launch was asked.
 * @param aOwnLaunch Whether this game launched it itself, not replayed from the shooter's game.
 */
void NoteLaunched(const TESObjectREFR* apProjectile, const TESForm* apBase, uint32_t aShooterFormId, const NiPoint3& acOrigin, bool aOwnLaunch) noexcept;

/**
 * Note that this game could not launch another game's shot, so it is not missed here when it lands there.
 *
 * @param aShooterServerId The shooter's server id.
 * @param acOrigin The point it left from, as the shooter's game sent it.
 */
void NoteNotLaunched(uint32_t aShooterServerId, const NiPoint3& acOrigin) noexcept;

/**
 * Note where a remembered projectile hit first, from any thread; a projectile not remembered, or already noted, is left out.
 *
 * @param apProjectile The projectile.
 * @param apBase Its projectile form now.
 * @param aHitFormId The reference it hit, by form id here; 0 for none.
 * @param acWhere The impact point.
 * @param aLayer The collision layer of what it hit; 0 when not known.
 */
void NoteLanded(const TESObjectREFR* apProjectile, const TESForm* apBase, uint32_t aHitFormId, const NiPoint3& acWhere, uint32_t aLayer) noexcept;

/**
 * Make the key of a shot from the point it left from, the same in every game for one shot.
 *
 * @param acOrigin The launch point.
 * @return The key.
 */
uint64_t ShotOf(const NiPoint3& acOrigin) noexcept;
} // namespace ImpactAudit
