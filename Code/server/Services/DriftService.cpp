#include <Services/DriftService.h>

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
//! A copy not compared for this long is forgotten: its character unloaded, changed hands or is gone.
constexpr auto cStaleAfter = std::chrono::seconds(30);
//! How often the summary is logged.
constexpr auto cSummaryEvery = std::chrono::minutes(1);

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
 * Read the character of a watch's key.
 *
 * @param aKey The key (WatchKey).
 * @return The character's server id.
 */
uint32_t CharacterOf(const uint64_t aKey) noexcept
{
    return static_cast<uint32_t>(aKey >> 32);
}

/**
 * Read the game of a watch's key.
 *
 * @param aKey The key (WatchKey).
 * @return The game's player id.
 */
uint32_t PlayerOf(const uint64_t aKey) noexcept
{
    return static_cast<uint32_t>(aKey);
}

/**
 * Count whole seconds since a moment.
 *
 * @param aSince The moment.
 * @param aNow Now.
 * @return The seconds.
 */
long long SecondsSince(const std::chrono::steady_clock::time_point aSince, const std::chrono::steady_clock::time_point aNow) noexcept
{
    return std::chrono::duration_cast<std::chrono::seconds>(aNow - aSince).count();
}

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
 * Four times a second, compare each character's copies with its owner's game, for reports not compared yet.
 *
 * @param acEvent The server's update.
 */
void DriftService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextPass)
        return;
    m_nextPass = cNow + cPassEvery;

    const auto view = m_world.view<PresenceComponent, OwnerComponent>();
    for (const auto cEntity : view)
    {
        const Player* pOwner = view.get<OwnerComponent>(cEntity).GetOwner();
        if (!pOwner)
            continue;
        const uint32_t cCharacter = World::ToInteger(cEntity);
        const uint32_t cOwnerId = pOwner->GetId();
        EndWatchOfNewOwner(cCharacter, cOwnerId, cNow);

        const auto& seenBy = view.get<PresenceComponent>(cEntity).SeenBy;
        const auto cOwnerIt = std::find_if(seenBy.begin(), seenBy.end(), [cOwnerId](const PresenceComponent::Seen& acSeen) { return acSeen.PlayerId == cOwnerId; });
        if (cOwnerIt == seenBy.end() || cOwnerIt->Kind != ActorPresenceKind::Own || !Comparable(*cOwnerIt, cNow))
            continue;

        const DriftRules::Sample cOwnerSample = ToSample(*cOwnerIt);
        for (const PresenceComponent::Seen& acSeen : seenBy)
        {
            if (acSeen.PlayerId != cOwnerId && acSeen.Kind != ActorPresenceKind::Own && Comparable(acSeen, cNow))
                CompareCopy(cCharacter, cOwnerSample, cOwnerId, CopyReport{acSeen.PlayerId, acSeen.Kind, ToSample(acSeen)}, cNow);
        }
    }

    ForgetStaleWatches(cNow);
    LogSummaryWhenDue(cNow);
}

/**
 * Forget a departing player's copies, saying which still differed.
 *
 * @param acEvent The player who disconnected.
 */
void DriftService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cPlayerId = acEvent.pPlayer->GetId();
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = m_watches.begin(); it != m_watches.end();)
    {
        if (PlayerOf(it->first) != cPlayerId)
        {
            ++it;
            continue;
        }
        if (it->second.Streak.Open)
            spdlog::info("Drift: {} in {}'s game: still differed when they left, after {} s ({})", NameCharacter(CharacterOf(it->first)), NamePlayer(cPlayerId),
                         SecondsSince(it->second.OpenedAt, cNow), DriftRules::DescribeKinds(it->second.KindsWhileOpen));
        it = m_watches.erase(it);
    }
}

/**
 * Forget the watch of a game that now owns the character it had a copy of, saying whether it still differed.
 *
 * @param aCharacter The character's server id.
 * @param aOwnerId Its owner's player id now.
 * @param aNow Now.
 */
void DriftService::EndWatchOfNewOwner(const uint32_t aCharacter, const uint32_t aOwnerId, const std::chrono::steady_clock::time_point aNow) noexcept
{
    const auto cIt = m_watches.find(WatchKey(aCharacter, aOwnerId));
    if (cIt == m_watches.end())
        return;
    if (cIt->second.Streak.Open)
        spdlog::info("Drift: {} was handed to {}'s game while its copy there still differed, after {} s ({})", NameCharacter(aCharacter), NamePlayer(aOwnerId),
                     SecondsSince(cIt->second.OpenedAt, aNow), DriftRules::DescribeKinds(cIt->second.KindsWhileOpen));
    m_watches.erase(cIt);
}

/**
 * Compare one game's copy with the owner's game, and log a drift that opens or closes.
 *
 * @param aCharacter The character's server id.
 * @param acOwner What the owner's game shows, with its speed.
 * @param aOwnerId The owner's player id.
 * @param acCopy The other game's report.
 * @param aNow Now.
 */
void DriftService::CompareCopy(const uint32_t aCharacter, const DriftRules::Sample& acOwner, const uint32_t aOwnerId, const CopyReport& acCopy,
                               const std::chrono::steady_clock::time_point aNow) noexcept
{
    const uint64_t cKey = WatchKey(aCharacter, acCopy.PlayerId);
    auto found = m_watches.find(cKey);
    // Each report is counted once: the server passes more often than games report.
    if (found != m_watches.end() && found->second.LastTick == acCopy.Sample.Tick)
        return;
    const auto cFinding = DriftRules::Compare(acOwner, acCopy.Sample, found != m_watches.end() && found->second.Streak.Open);
    if (!cFinding)
        return;

    Watch& watch = found != m_watches.end() ? found.value() : m_watches[cKey];
    watch.LastTick = acCopy.Sample.Tick;
    watch.LastCompared = aNow;
    ++m_minute.Comparisons;
    m_minute.Characters.insert(aCharacter);

    if (watch.Streak.Open)
    {
        watch.KindsWhileOpen |= cFinding->Kinds;
        watch.FarthestWhileOpen = std::max(watch.FarthestWhileOpen, cFinding->Distance);
    }

    switch (DriftRules::Step(watch.Streak, cFinding->Kinds != 0))
    {
    case DriftRules::Change::kOpened:
        ++m_minute.Opened;
        watch.OpenedAt = aNow;
        watch.KindsWhileOpen = cFinding->Kinds;
        watch.FarthestWhileOpen = cFinding->Distance;
        spdlog::info("Drift: {} differs as a {} in {}'s game from its owner {}'s: {}; {} there, {} at its owner; {:.0f} units apart ({:.0f} allowed at its speed of "
                     "{:.0f} a second); health {:.0f}, {:.0f} at its owner",
                     NameCharacter(aCharacter), CopyKindName(acCopy.Kind), NamePlayer(acCopy.PlayerId), NamePlayer(aOwnerId), DriftRules::DescribeKinds(cFinding->Kinds),
                     acCopy.Sample.Dead ? "dead" : "alive", acOwner.Dead ? "dead" : "alive", cFinding->Distance, cFinding->Allowed, acOwner.Speed, acCopy.Sample.Health,
                     acOwner.Health);
        break;
    case DriftRules::Change::kClosed:
        ++m_minute.Closed;
        spdlog::info("Drift: {} agrees again in {}'s game with its owner {}'s, after {} s; it differed in {}, at most {:.0f} units apart", NameCharacter(aCharacter),
                     NamePlayer(acCopy.PlayerId), NamePlayer(aOwnerId), SecondsSince(watch.OpenedAt, aNow), DriftRules::DescribeKinds(watch.KindsWhileOpen),
                     watch.FarthestWhileOpen);
        break;
    case DriftRules::Change::kNone: break;
    }
}

/**
 * Forget copies not compared for a while: the character unloaded, changed hands or is gone.
 *
 * @param aNow Now.
 */
void DriftService::ForgetStaleWatches(const std::chrono::steady_clock::time_point aNow) noexcept
{
    for (auto it = m_watches.begin(); it != m_watches.end();)
    {
        if (aNow - it->second.LastCompared <= cStaleAfter)
        {
            ++it;
            continue;
        }
        if (it->second.Streak.Open)
            spdlog::info("Drift: {} in {}'s game: no longer compared after {} s of differing ({}); unloaded or gone", NameCharacter(CharacterOf(it->first)),
                         NamePlayer(PlayerOf(it->first)), SecondsSince(it->second.OpenedAt, aNow), DriftRules::DescribeKinds(it->second.KindsWhileOpen));
        it = m_watches.erase(it);
    }
}

/**
 * Log the minute's summary, then start a new minute.
 *
 * @param aNow Now.
 */
void DriftService::LogSummaryWhenDue(const std::chrono::steady_clock::time_point aNow) noexcept
{
    if (aNow < m_minuteEnds)
        return;
    m_minuteEnds = aNow + cSummaryEvery;

    uint32_t open = 0;
    long long longest = 0;
    for (const auto& [cKey, cWatch] : m_watches)
    {
        if (!cWatch.Streak.Open)
            continue;
        ++open;
        longest = std::max(longest, SecondsSince(cWatch.OpenedAt, aNow));
    }
    // Quiet when nobody shares a character: one player alone has nothing to compare.
    if (m_minute.Comparisons != 0 || open != 0)
        spdlog::info("Drift: last minute, {} comparisons of {} characters shown in two games or more; {} differ now (the longest for {} s); {} began, {} ended",
                     m_minute.Comparisons, m_minute.Characters.size(), open, longest, m_minute.Opened, m_minute.Closed);
    m_minute = Minute{};
}

/**
 * Name a player for the log.
 *
 * @param aPlayerId The player's id.
 * @return "player 3 'name'", or "player 3" when they have left.
 */
std::string DriftService::NamePlayer(const uint32_t aPlayerId) const noexcept
{
    if (const Player* pPlayer = m_world.GetPlayerManager().GetById(aPlayerId))
        return fmt::format("player {} '{}'", aPlayerId, pPlayer->GetUsername().c_str());
    return fmt::format("player {}", aPlayerId);
}

/**
 * Name a character for the log, by its server id and its form.
 *
 * @param aCharacter The character's server id.
 * @return "actor 1A (form 1000A2C8E)", or "actor 1A" when it is gone.
 */
std::string DriftService::NameCharacter(const uint32_t aCharacter) const noexcept
{
    const auto cEntity = static_cast<entt::entity>(aCharacter);
    if (m_world.valid(cEntity))
    {
        if (const auto* pFormId = m_world.try_get<FormIdComponent>(cEntity))
            return fmt::format("actor {:X} (form {:X})", aCharacter, pFormId->Id.LogFormat());
    }
    return fmt::format("actor {:X}", aCharacter);
}
