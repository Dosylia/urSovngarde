#include <TiltedOnlinePCH.h>

#include <Audit/ImpactAudit.h>

#include <AuditKinds.h>
#include <Services/AuditService.h>
#include <Games/Primitives.h>

#include <atomic>
#include <bit>
#include <cmath>
#include <mutex>

namespace ImpactAudit
{
namespace
{
/** A projectile launched here, waiting for its first impact. */
struct Launch
{
    const TESForm* pBase{};
    uint32_t ShooterFormId{};
    uint64_t Shot{};
    std::chrono::steady_clock::time_point At{};
    bool OwnLaunch{};
};

//! A projectile that has not hit anything by then is forgotten: it flew off, or it is gone and its address may serve another.
constexpr auto cLongestFlight = std::chrono::seconds(10);
//! The table is cleared of forgotten projectiles once it holds this many.
constexpr size_t cPruneAt = 256;
//! Whether where projectiles land is hooked: without the hook nothing would take the launches remembered.
std::atomic<bool> s_hooked{false};
std::mutex s_launchesLock;
TiltedPhoques::Map<const TESObjectREFR*, Launch> s_launches;

/**
 * Drop the projectiles that flew longer than any shot, under the lock.
 *
 * @param aNow Now.
 */
void ForgetOldLaunches(const std::chrono::steady_clock::time_point aNow) noexcept
{
    for (auto it = s_launches.begin(); it != s_launches.end();)
    {
        if (aNow - it->second.At > cLongestFlight)
            it = s_launches.erase(it);
        else
            ++it;
    }
}

/**
 * Take the launch of a projectile that hit something, once: it is forgotten with it.
 *
 * @param apProjectile The projectile.
 * @param apBase Its projectile form now.
 * @return Its launch; none when it was not remembered, flew too long, or another projectile has its address.
 */
std::optional<Launch> TakeLaunch(const TESObjectREFR* apProjectile, const TESForm* apBase) noexcept
{
    std::scoped_lock lock(s_launchesLock);
    const auto cFound = s_launches.find(apProjectile);
    if (cFound == s_launches.end())
        return std::nullopt;
    const Launch cLaunch = cFound->second;
    s_launches.erase(cFound);
    if (cLaunch.pBase != apBase || std::chrono::steady_clock::now() - cLaunch.At > cLongestFlight)
        return std::nullopt;
    return cLaunch;
}
} // namespace

/**
 * Start remembering launches, once where projectiles land is hooked; until then nothing is remembered.
 */
void NoteHooked() noexcept
{
    s_hooked = true;
}

/**
 * Remember a projectile launched here, so its first impact can be told.
 *
 * @param apProjectile The projectile launched.
 * @param apBase Its projectile form, to tell it from another projectile made later at the same address.
 * @param aShooterFormId The shooter, by form id here.
 * @param acOrigin The point it was launched from, as the launch was asked.
 * @param aOwnLaunch Whether this game launched it itself, not replayed from the shooter's game.
 */
void NoteLaunched(const TESObjectREFR* apProjectile, const TESForm* apBase, const uint32_t aShooterFormId, const NiPoint3& acOrigin, const bool aOwnLaunch) noexcept
{
    if (!s_hooked || !apProjectile || aShooterFormId == 0)
        return;
    const auto cNow = std::chrono::steady_clock::now();
    std::scoped_lock lock(s_launchesLock);
    if (s_launches.size() >= cPruneAt)
        ForgetOldLaunches(cNow);
    s_launches[apProjectile] = Launch{apBase, aShooterFormId, ShotOf(acOrigin), cNow, aOwnLaunch};
}

/**
 * Note that this game could not launch another game's shot, so it is not missed here when it lands there.
 *
 * @param aShooterServerId The shooter's server id.
 * @param acOrigin The point it left from, as the shooter's game sent it.
 */
void NoteNotLaunched(const uint32_t aShooterServerId, const NiPoint3& acOrigin) noexcept
{
    if (s_hooked)
        AuditService::NoteEvent(AuditKinds::kImpact, aShooterServerId, ShotOf(acOrigin), {});
}

/**
 * Note where a remembered projectile hit first, from any thread; a projectile not remembered, or already noted, is left out.
 *
 * @param apProjectile The projectile.
 * @param apBase Its projectile form now.
 * @param aHitFormId The reference it hit, by form id here; 0 for none.
 * @param acWhere The impact point.
 * @param aLayer The collision layer of what it hit; 0 when not known.
 */
void NoteLanded(const TESObjectREFR* apProjectile, const TESForm* apBase, const uint32_t aHitFormId, const NiPoint3& acWhere, const uint32_t aLayer) noexcept
{
    const std::optional<Launch> cLaunch = TakeLaunch(apProjectile, apBase);
    if (!cLaunch)
        return;
    AuditService::NoteFormEvent(AuditKinds::kImpact, cLaunch->ShooterFormId, cLaunch->Shot, false, 0,
                                {std::lround(acWhere.x), std::lround(acWhere.y), std::lround(acWhere.z), aHitFormId, aLayer, cLaunch->OwnLaunch ? 1 : 0}, AuditKinds::kImpactHitAt);
}

/**
 * Make the key of a shot from the point it left from, the same in every game for one shot.
 *
 * @param acOrigin The launch point.
 * @return The key.
 */
uint64_t ShotOf(const NiPoint3& acOrigin) noexcept
{
    const uint64_t cX = std::bit_cast<uint32_t>(acOrigin.x);
    const uint64_t cY = std::bit_cast<uint32_t>(acOrigin.y);
    const uint64_t cZ = std::bit_cast<uint32_t>(acOrigin.z);
    // Two of the three exactly, and the third folded in: two shots from one shooter at one point are one shot anyway.
    return (cX << 32 | cY) ^ (cZ * 0x9E3779B97F4A7C15ull);
}
} // namespace ImpactAudit
