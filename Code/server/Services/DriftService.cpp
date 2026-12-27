#include <Services/DriftService.h>
#include <Services/AuditService.h>

#include <AuditKinds.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

#include "Game/Player.h"

namespace
{
//! How often the copies are compared; games report every 2 s, so more often finds nothing new.
constexpr auto cPassEvery = std::chrono::milliseconds(250);
//! A copy's last compared report older than this is forgotten: its character unloaded, changed hands or is gone.
constexpr uint64_t cForgetAfterMs = 60000;

/**
 * Take what a game reported of a character as a sample for the rules, with how fast it moved there.
 *
 * @param acSeen The game's latest report of it.
 * @return The sample.
 */
DriftRules::Sample ToSample(const PresenceComponent::Seen& acSeen) noexcept
{
    DriftRules::Sample sample{acSeen.Dead, acSeen.Position.x, acSeen.Position.y, acSeen.Position.z, acSeen.Health, acSeen.SampleTick};
    const DriftRules::Sample cBefore{acSeen.Dead, acSeen.PreviousPosition.x, acSeen.PreviousPosition.y, acSeen.PreviousPosition.z, acSeen.Health, acSeen.PreviousTick};
    sample.Speed = DriftRules::SpeedBetween(cBefore, sample);
    return sample;
}

/**
 * Tell whether a game's report of a character can be compared now.
 *
 * @param acSeen The game's latest report of it.
 * @param aNow Now.
 * @return True when it holds a place and health and is recent.
 */
bool Comparable(const PresenceComponent::Seen& acSeen, const std::chrono::steady_clock::time_point aNow) noexcept
{
    return acSeen.Measured && acSeen.SampleTick != 0 && aNow - acSeen.At <= PresenceComponent::kFresh;
}

/**
 * Key a watched copy by its character and the game that shows it.
 *
 * @param aCharacter The character's server id.
 * @param aPlayerId The game's player id.
 * @return The key.
 */
uint64_t WatchKey(const uint32_t aCharacter, const uint32_t aPlayerId) noexcept
{
    return static_cast<uint64_t>(aCharacter) << 32 | aPlayerId;
}

/**
 * Tell whether a key is of a game.
 *
 * @param aKey The key (WatchKey).
 * @param aPlayerId The game's player id.
 * @return True when it is that game's.
 */
bool IsOfGame(const uint64_t aKey, const uint32_t aPlayerId) noexcept
{
    return static_cast<uint32_t>(aKey) == aPlayerId;
}

/** One way a copy can differ, as the drift rules and the audit name it. */
struct DriftKind
{
    uint16_t AuditKind;
    uint8_t Bit;
};

//! Life, place and health, each on its own watch.
constexpr std::array<DriftKind, 3> cDriftKinds{DriftKind{AuditKinds::kNpcLife, DriftRules::kLife}, DriftKind{AuditKinds::kNpcPlace, DriftRules::kPlace},
                                                DriftKind{AuditKinds::kNpcHealth, DriftRules::kHealth}};

/**
 * Name how a game has a character loaded, for the log.
 *
 * @param aKind How it has it.
 * @return "copy" or "stand-in".
 */
const char* CopyKindName(const ActorPresenceKind aKind) noexcept
{
    return aKind == ActorPresenceKind::StandIn ? "stand-in" : "copy";
}
} // namespace

/**
 * Compare on the server's updates, and forget a departing player's copies.
 *
 * @param aWorld The server's world, with each character's latest reports.
 * @param aDispatcher Where the server's events come from.
 */
DriftService::DriftService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&DriftService::OnUpdate>(this))
    , m_leaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&DriftService::OnPlayerLeave>(this))
{
}

/**
 * Four times a second, while the sync audit is on, compare each character's copies with its owner's game, for reports not compared yet.
 *
 * @param acEvent The server's update.
 */
void DriftService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!AuditService::IsEnabled())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextPass)
        return;
    m_nextPass = cNow + cPassEvery;
    const uint64_t cNowMs = AuditService::NowMs();

    const auto view = m_world.view<PresenceComponent, OwnerComponent>();
    for (const auto cEntity : view)
    {
        const Player* pOwner = view.get<OwnerComponent>(cEntity).GetOwner();
        if (!pOwner)
            continue;
        const uint32_t cCharacter = World::ToInteger(cEntity);
        const uint32_t cOwnerId = pOwner->GetId();
        EndWatchOfNewOwner(cCharacter, cOwnerId, cNowMs);

        const auto& seenBy = view.get<PresenceComponent>(cEntity).SeenBy;
        const auto cOwnerIt = std::find_if(seenBy.begin(), seenBy.end(), [cOwnerId](const PresenceComponent::Seen& acSeen) { return acSeen.PlayerId == cOwnerId; });
        if (cOwnerIt == seenBy.end() || cOwnerIt->Kind != ActorPresenceKind::Own || !Comparable(*cOwnerIt, cNow))
            continue;

        const DriftRules::Sample cOwnerSample = ToSample(*cOwnerIt);
        for (const PresenceComponent::Seen& acSeen : seenBy)
        {
            if (acSeen.PlayerId != cOwnerId && acSeen.Kind != ActorPresenceKind::Own && Comparable(acSeen, cNow))
                CompareCopy(cCharacter, cOwnerSample, cOwnerId, CopyReport{acSeen.PlayerId, acSeen.Kind, ToSample(acSeen)}, cNowMs);
        }
    }

    // The audit forgets the watches themselves; only which report was compared is kept here.
    for (auto it = m_lastTicks.begin(); it != m_lastTicks.end();)
        it = it->second + cForgetAfterMs < cNowMs ? m_lastTicks.erase(it) : std::next(it);
}

/**
 * Forget a departing player's reports compared.
 *
 * @param acEvent The player who disconnected.
 */
void DriftService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cPlayerId = acEvent.pPlayer->GetId();
    for (auto it = m_lastTicks.begin(); it != m_lastTicks.end();)
        it = IsOfGame(it->first, cPlayerId) ? m_lastTicks.erase(it) : std::next(it);
}

/**
 * Forget the watches of a game that now owns the character it had a copy of, saying whether they still differed.
 *
 * @param aCharacter The character's server id.
 * @param aOwnerId Its owner's player id now.
 * @param aNowMs Now, on the server's clock.
 */
void DriftService::EndWatchOfNewOwner(const uint32_t aCharacter, const uint32_t aOwnerId, const uint64_t aNowMs) noexcept
{
    if (m_lastTicks.erase(WatchKey(aCharacter, aOwnerId)) == 0)
        return;
    AuditService& audit = m_world.GetAuditService();
    for (const DriftKind& acKind : cDriftKinds)
        audit.LogForgotten(audit.Book().Forget(acKind.AuditKind, aCharacter, aOwnerId, aNowMs), "handed to that game while its copy there still differed");
}

/**
 * Compare one game's copy with the owner's game, and count each way it differs on its own watch.
 *
 * @param aCharacter The character's server id.
 * @param acOwner What the owner's game shows, with its speed.
 * @param aOwnerId The owner's player id.
 * @param acCopy The other game's report.
 * @param aNowMs Now, on the server's clock.
 */
void DriftService::CompareCopy(const uint32_t aCharacter, const DriftRules::Sample& acOwner, const uint32_t aOwnerId, const CopyReport& acCopy, const uint64_t aNowMs) noexcept
{
    const uint64_t cKey = WatchKey(aCharacter, acCopy.PlayerId);
    // Each report is counted once: the server passes more often than games report.
    const auto cLast = m_lastTicks.find(cKey);
    if (cLast != m_lastTicks.end() && cLast->second == acCopy.Sample.Tick)
        return;
    // An open difference ends only well inside the limits, so each way is judged with its own watch's margin.
    const auto cWhileAgreeing = DriftRules::Compare(acOwner, acCopy.Sample, false);
    const auto cWhileOpen = DriftRules::Compare(acOwner, acCopy.Sample, true);
    if (!cWhileAgreeing || !cWhileOpen)
        return;
    m_lastTicks[cKey] = acCopy.Sample.Tick;

    AuditService& audit = m_world.GetAuditService();
    for (const DriftKind& acKind : cDriftKinds)
    {
        const bool cOpen = audit.Book().OpenForMs(acKind.AuditKind, aCharacter, acCopy.PlayerId, aNowMs) != 0;
        const DriftRules::Finding& cFinding = cOpen ? *cWhileOpen : *cWhileAgreeing;
        const auto cVerdict = (cFinding.Kinds & acKind.Bit) != 0 ? AuditLedger::Verdict::kDiffers : AuditLedger::Verdict::kAgrees;
        const auto cChange = audit.Book().Note(acKind.AuditKind, aCharacter, acCopy.PlayerId, cVerdict, aNowMs);
        if (cChange != AuditLedger::Change::kNone)
            audit.LogChange(cChange, acKind.AuditKind, aCharacter, acCopy.PlayerId, DescribeDrift(acOwner, aOwnerId, acCopy, cFinding), aNowMs);
    }
}

/**
 * Say how a copy differs from its owner's character, for the line that opens a difference.
 *
 * @param acOwner What the owner's game shows, with its speed.
 * @param aOwnerId The owner's player id.
 * @param acCopy The other game's report.
 * @param acFinding What the comparison found.
 * @return The words.
 */
std::string DriftService::DescribeDrift(const DriftRules::Sample& acOwner, const uint32_t aOwnerId, const CopyReport& acCopy, const DriftRules::Finding& acFinding) const noexcept
{
    return fmt::format("as a {}, {} there, {} at its owner {}; {:.0f} units apart ({:.0f} allowed at its speed of {:.0f} a second); health {:.0f}, {:.0f} at its owner",
                       CopyKindName(acCopy.Kind), acCopy.Sample.Dead ? "dead" : "alive", acOwner.Dead ? "dead" : "alive", m_world.GetAuditService().NamePlayer(aOwnerId),
                       acFinding.Distance, acFinding.Allowed, acOwner.Speed, acCopy.Sample.Health, acOwner.Health);
}
