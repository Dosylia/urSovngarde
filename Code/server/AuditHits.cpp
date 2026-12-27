#include "AuditHits.h"

#include <algorithm>

namespace AuditHits
{
/**
 * Take one game's sighting of a hit.
 *
 * @param aVictim The one hit, by server id.
 * @param aHitter The one who hit.
 * @param aGame The game that saw it, by player id.
 * @param aTick When, on the server's clock.
 * @param aDecidedBy The game that decides it; 0 when none should (between players, each kind of hit has its own game).
 */
void Witness::Add(const uint32_t aVictim, const uint32_t aHitter, const uint32_t aGame, const uint64_t aTick, const uint32_t aDecidedBy) noexcept
{
    if (m_sightings.size() < kMostWaiting)
        m_sightings.push_back(Sighting{aVictim, aHitter, aGame, aTick, aDecidedBy});
}

/**
 * Judge the sightings old enough, and forget the deciding games' own.
 *
 * @param aNowTick Now, on the server's clock.
 * @return The judged sightings of games that do not decide them.
 */
std::vector<Outcome> Witness::TakeDue(const uint64_t aNowTick) noexcept
{
    std::vector<Outcome> due;
    for (const Sighting& acSighting : m_sightings)
    {
        const bool cOld = aNowTick >= acSighting.Tick + kJudgeAfterMs;
        if (!cOld || acSighting.DecidedBy == 0 || acSighting.Game == acSighting.DecidedBy)
            continue;
        const bool cDecided = std::any_of(m_sightings.begin(), m_sightings.end(),
                                          [&acSighting](const Sighting& acOther)
                                          {
                                              const uint64_t cApart = acOther.Tick > acSighting.Tick ? acOther.Tick - acSighting.Tick : acSighting.Tick - acOther.Tick;
                                              return acOther.Game == acSighting.DecidedBy && acOther.Victim == acSighting.Victim && acOther.Hitter == acSighting.Hitter &&
                                                     cApart <= kSameHitMs;
                                          });
        due.push_back(Outcome{acSighting.Victim, acSighting.Hitter, acSighting.Game, acSighting.DecidedBy, acSighting.Tick, cDecided});
    }
    // The deciding game's own sightings are kept as long as another game's could still be judged against them.
    std::erase_if(m_sightings, [aNowTick](const Sighting& acSighting)
                  {
                      const bool cJudged = aNowTick >= acSighting.Tick + kJudgeAfterMs && acSighting.Game != acSighting.DecidedBy;
                      const bool cNoLongerNeeded = aNowTick >= acSighting.Tick + kJudgeAfterMs + kSameHitMs;
                      return cJudged || cNoLongerNeeded;
                  });
    return due;
}

/**
 * Drop every sighting waiting, as a session ends.
 */
void Witness::Clear() noexcept
{
    m_sightings.clear();
}
} // namespace AuditHits
