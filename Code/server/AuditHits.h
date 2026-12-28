#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * Whether the game that decides a hit saw it, for each hit another game saw: one actor's contact on another, as each game reports it.
 * Each game notes a pair at most twice a second on its own rhythm, so sightings are not paired one by one:
 * a sighting in another game counts as seen when the deciding game saw the same pair close enough in time.
 * Plain values in and out, so the unit tests check it without a server (AuditService feeds it).
 */
namespace AuditHits
{
//! A sighting is judged this long after it, so the deciding game's reports have come in.
constexpr uint64_t kJudgeAfterMs = 5000;

//! The deciding game's sighting of the pair this close in time counts as the same hit.
constexpr uint64_t kSameHitMs = 3000;

/** One hit another game saw, once judged. */
struct Outcome
{
    uint32_t Victim{};
    uint32_t Hitter{};
    //! The game that saw it, and the one that decides it, by player id.
    uint32_t SeenBy{};
    uint32_t DecidedBy{};
    uint64_t Tick{};
    //! Whether the deciding game saw the pair close enough in time.
    bool Decided{};
};

/** The hits waiting to be judged. */
class Witness
{
public:
    /**
     * Take one game's sighting of a hit.
     *
     * @param aVictim The one hit, by server id.
     * @param aHitter The one who hit.
     * @param aGame The game that saw it, by player id.
     * @param aTick When, on the server's clock.
     * @param aDecidedBy The game that decides it; 0 when none should (between players, each kind of hit has its own game).
     */
    void Add(uint32_t aVictim, uint32_t aHitter, uint32_t aGame, uint64_t aTick, uint32_t aDecidedBy) noexcept;

    /**
     * Judge the sightings old enough, and forget the deciding games' own.
     *
     * @param aNowTick Now, on the server's clock.
     * @return The judged sightings of games that do not decide them.
     */
    std::vector<Outcome> TakeDue(uint64_t aNowTick) noexcept;

    /**
     * Drop every sighting waiting, as a session ends.
     */
    void Clear() noexcept;

    //! The most sightings kept waiting: a flood is cut, not the server's memory.
    static constexpr size_t kMostWaiting = 4000;

private:
    struct Sighting
    {
        uint32_t Victim{};
        uint32_t Hitter{};
        uint32_t Game{};
        uint64_t Tick{};
        uint32_t DecidedBy{};
    };

    std::vector<Sighting> m_sightings;
};
} // namespace AuditHits
