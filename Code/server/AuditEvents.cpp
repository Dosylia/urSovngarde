#include "AuditEvents.h"

#include <AuditKinds.h>

#include <algorithm>

namespace AuditEvents
{
namespace
{
/**
 * Tell whether a list holds a game.
 *
 * @param acGames The list.
 * @param aGame The game.
 * @return True when it does.
 */
bool Holds(const std::vector<uint32_t>& acGames, const uint32_t aGame) noexcept
{
    return std::find(acGames.begin(), acGames.end(), aGame) != acGames.end();
}

/**
 * Add the games of one list to another, each once.
 *
 * @param aInto The list added to.
 * @param acFrom The games added.
 */
void AddEach(std::vector<uint32_t>& aInto, const std::vector<uint32_t>& acFrom) noexcept
{
    for (const uint32_t cGame : acFrom)
        if (!Holds(aInto, cGame))
            aInto.push_back(cGame);
}
} // namespace

/**
 * Find how long the games are given to see one event of a kind.
 *
 * @param aKind The kind (AuditKinds::Kind).
 * @return The window in milliseconds from the first sighting.
 */
uint64_t WindowOf(const uint16_t aKind) noexcept
{
    switch (aKind)
    {
    case AuditKinds::kProbe: return 3000;
    // A death can be kept back in a game for seconds, by a death word on its way or a body held up.
    case AuditKinds::kDeath: return 10000;
    // A replayed line can wait for the local scene's silence, up to 3 s, then for its lip file.
    case AuditKinds::kLine: return 12000;
    // A relayed stage waits for the scripts of the stage before it, a scene checking it, or the 30 s flush, in each game.
    case AuditKinds::kQuestStageSet: return 35000;
    // A copy replays its owner's events a quarter second late at most, and reports come every 2 s.
    default: return 5000;
    }
}

/**
 * Mix an event's key into one number.
 *
 * @param acKey The key.
 * @return Its hash.
 */
size_t KeyHash::operator()(const Key& acKey) const noexcept
{
    uint64_t hash = acKey.Subject * 0x9E3779B97F4A7C15ull ^ acKey.Detail * 0xC2B2AE3D27D4EB4Full;
    hash ^= static_cast<uint64_t>(acKey.Kind) << 48;
    return static_cast<size_t>(hash ^ (hash >> 29));
}

/**
 * Take one game's sighting of an event.
 * A game seeing the same event again inside the window starts another event: a line spoken twice is two lines.
 *
 * @param acKey What the event is.
 * @param aGame The game that saw it, by player id.
 * @param aTick When it saw it, on the server's clock.
 * @param acShouldSee The games that should see such an event now, by player id; added to those of the event it joins.
 * @param aOutcome What that game said of it (played, refused, launched); 1 for a kind with no such word.
 * @param acValues What that game measured of it, kept for a kind compared by measure (an impact's point); none by default.
 * @return False when it was dropped: too many events wait.
 */
bool Matcher::Add(const Key& acKey, const uint32_t aGame, const uint64_t aTick, const std::vector<uint32_t>& acShouldSee, const int64_t aOutcome,
                  const std::vector<int64_t>& acValues) noexcept
{
    const uint64_t cWindow = WindowOf(acKey.Kind);
    std::vector<Pending>& sameKey = m_pending[acKey];
    for (Pending& pending : sameKey)
    {
        const bool cInWindow = aTick + cWindow >= pending.FirstTick && aTick <= pending.FirstTick + cWindow;
        if (!cInWindow || Holds(pending.SeenBy, aGame))
            continue;
        pending.SeenBy.push_back(aGame);
        pending.Outcomes.push_back(aOutcome);
        pending.Values.push_back(acValues);
        pending.FirstTick = std::min(pending.FirstTick, aTick);
        pending.LastTick = std::max(pending.LastTick, aTick);
        AddEach(pending.ShouldSee, acShouldSee);
        return true;
    }
    if (m_waiting >= kMostPending)
        return false;
    sameKey.push_back(Pending{acKey, aTick, aTick, {aGame}, acShouldSee, {aOutcome}, {acValues}});
    ++m_waiting;
    return true;
}

/**
 * Take a game's word that it will not see an event, given before or after another game sees it: it is then not said to have missed it.
 *
 * @param acKey What the event is.
 * @param aGame The game, by player id.
 * @param aTick When it knew, on the server's clock; it counts for an event seen up to kExcusedFor later.
 * @return False when it was dropped: too many wait.
 */
bool Matcher::Excuse(const Key& acKey, const uint32_t aGame, const uint64_t aTick) noexcept
{
    const auto cKnown = m_excused.find(acKey);
    if (cKnown == m_excused.end())
    {
        if (m_excused.size() >= kMostPending)
            return false;
        m_excused[acKey] = {Excused{aGame, aTick}};
        return true;
    }
    std::vector<Excused>& games = cKnown->second;
    std::erase_if(games, [aGame](const Excused& acOne) { return acOne.Game == aGame; });
    games.push_back(Excused{aGame, aTick});
    return true;
}

/**
 * Tell whether a game said it will not see an event.
 *
 * @param acEvent The event.
 * @param aGame The game.
 * @return True when it did, up to kExcusedFor before the event or within its window after.
 */
bool Matcher::IsExcused(const Pending& acEvent, const uint32_t aGame) const noexcept
{
    const auto cKnown = m_excused.find(acEvent.What);
    if (cKnown == m_excused.end())
        return false;
    const auto cCovers = [&acEvent, aGame](const Excused& acOne)
    { return acOne.Game == aGame && acEvent.FirstTick <= acOne.Tick + kExcusedFor && acOne.Tick <= acEvent.FirstTick + WindowOf(acEvent.What.Kind); };
    return std::any_of(cKnown->second.begin(), cKnown->second.end(), cCovers);
}

/**
 * Take the events whose window has passed.
 *
 * @param aNowTick Now, on the server's clock.
 * @return Their outcomes, oldest first.
 */
std::vector<Outcome> Matcher::TakeDue(const uint64_t aNowTick) noexcept
{
    std::vector<Outcome> due;
    for (auto keyIt = m_pending.begin(); keyIt != m_pending.end();)
    {
        std::vector<Pending>& sameKey = keyIt->second;
        for (auto it = sameKey.begin(); it != sameKey.end();)
        {
            // A sighting reported late is still in time while the window lasts, so the window counts from the first one.
            if (aNowTick < it->FirstTick + WindowOf(it->What.Kind))
            {
                ++it;
                continue;
            }
            Outcome outcome{it->What, it->FirstTick, it->LastTick - it->FirstTick, it->SeenBy, it->Outcomes, {}, it->Values};
            for (const uint32_t cGame : it->ShouldSee)
                if (!Holds(it->SeenBy, cGame) && !IsExcused(*it, cGame))
                    outcome.MissedBy.push_back(cGame);
            due.push_back(std::move(outcome));
            it = sameKey.erase(it);
            --m_waiting;
        }
        keyIt = sameKey.empty() ? m_pending.erase(keyIt) : std::next(keyIt);
    }
    // One no event can still ask for: every event up to kExcusedFor later has come due.
    std::erase_if(m_excused,
                  [aNowTick](const auto& acEntry)
                  {
                      const uint64_t cLastAsked = kExcusedFor + 2 * WindowOf(acEntry.first.Kind);
                      return std::all_of(acEntry.second.begin(), acEntry.second.end(), [&](const Excused& acOne) { return acOne.Tick + cLastAsked < aNowTick; });
                  });
    std::sort(due.begin(), due.end(), [](const Outcome& acLeft, const Outcome& acRight) { return acLeft.FirstTick < acRight.FirstTick; });
    return due;
}

/**
 * Forget a game, as when its player leaves: it is no longer expected to see anything.
 *
 * @param aGame The game, by player id.
 */
void Matcher::ForgetGame(const uint32_t aGame) noexcept
{
    for (auto& [cKey, sameKey] : m_pending)
        for (Pending& pending : sameKey)
            std::erase(pending.ShouldSee, aGame);
}

/**
 * Drop every event waiting, as a session ends.
 */
void Matcher::Clear() noexcept
{
    m_pending.clear();
    m_excused.clear();
    m_waiting = 0;
}
} // namespace AuditEvents
