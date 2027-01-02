#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

/**
 * Matches the events the games report, by kind, subject and detail, inside a window of the server's clock.
 * Each match says which of the games that should have seen it did, which did not, and how far apart the sightings were.
 * Plain values in and out, so the unit tests check it without a server (AuditService feeds it).
 */
namespace AuditEvents
{
/** What an event is: two games' sightings with the same key are one event. */
struct Key
{
    uint16_t Kind{};
    uint64_t Subject{};
    uint64_t Detail{};

    /**
     * Tell whether two sightings are of one event.
     *
     * @param acRhs The other key.
     * @return True when kind, subject and detail are the same.
     */
    bool operator==(const Key& acRhs) const noexcept { return Kind == acRhs.Kind && Subject == acRhs.Subject && Detail == acRhs.Detail; }
};

/** Mixes an event's key into one number. */
struct KeyHash
{
    /**
     * Mix an event's key into one number.
     *
     * @param acKey The key.
     * @return Its hash.
     */
    size_t operator()(const Key& acKey) const noexcept;
};

/** One event, once its window has passed. */
struct Outcome
{
    Key What{};
    //! When it was first seen, on the server's clock.
    uint64_t FirstTick{};
    //! Between the first and the last sighting, in milliseconds.
    uint64_t GapMs{};
    //! The games that saw it, by player id, first sighting first.
    std::vector<uint32_t> SeenBy{};
    //! What each of those games said of it (played, refused, launched), in the same order.
    std::vector<int64_t> Outcomes{};
    //! The games that should have seen it and did not.
    std::vector<uint32_t> MissedBy{};
    //! What each game that saw it measured of it, as the kind says (an impact's point), in the order of SeenBy.
    std::vector<std::vector<int64_t>> Values{};
};

/**
 * Find how long the games are given to see one event of a kind.
 *
 * @param aKind The kind (AuditKinds::Kind).
 * @return The window in milliseconds from the first sighting.
 */
uint64_t WindowOf(uint16_t aKind) noexcept;

/** The events waiting for their window to pass. */
class Matcher
{
public:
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
     * @return False when it was dropped: too many events wait, or too many under this key.
     */
    bool Add(const Key& acKey, uint32_t aGame, uint64_t aTick, const std::vector<uint32_t>& acShouldSee, int64_t aOutcome = 1, const std::vector<int64_t>& acValues = {}) noexcept;

    /**
     * Take a game's word that it will not see an event, given before or after another game sees it: it is then not said to have missed it.
     *
     * @param acKey What the event is.
     * @param aGame The game, by player id.
     * @param aTick When it knew, on the server's clock; it counts for an event seen up to kExcusedFor later.
     * @return False when it was dropped: too many wait.
     */
    bool Excuse(const Key& acKey, uint32_t aGame, uint64_t aTick) noexcept;

    /**
     * Take the events whose window has passed.
     *
     * @param aNowTick Now, on the server's clock.
     * @return Their outcomes, oldest first.
     */
    std::vector<Outcome> TakeDue(uint64_t aNowTick) noexcept;

    /**
     * Forget a game, as when its player leaves: it is no longer expected to see anything.
     *
     * @param aGame The game, by player id.
     */
    void ForgetGame(uint32_t aGame) noexcept;

    /**
     * Count the events waiting.
     *
     * @return How many.
     */
    size_t Waiting() const noexcept { return m_waiting; }

    //! Drop every event waiting, as a session ends.
    void Clear() noexcept;

    //! The most events kept waiting: a game that floods is cut, not the server's memory.
    static constexpr size_t kMostPending = 20000;
    //! The most events of one key kept waiting: one game repeating an event cannot make each sighting of it slower to match.
    static constexpr size_t kMostOfOneKey = 64;
    //! How long after a game's word that it will not see an event the event can still come, in milliseconds: a shot flies ten seconds at most (ImpactAudit).
    static constexpr uint64_t kExcusedFor = 15000;

private:
    struct Pending
    {
        Key What{};
        uint64_t FirstTick{};
        uint64_t LastTick{};
        std::vector<uint32_t> SeenBy{};
        std::vector<uint32_t> ShouldSee{};
        std::vector<int64_t> Outcomes{};
        std::vector<std::vector<int64_t>> Values{};
    };

    struct Excused
    {
        uint32_t Game{};
        uint64_t Tick{};
    };

    /**
     * Tell whether a game said it will not see an event.
     *
     * @param acEvent The event.
     * @param aGame The game.
     * @return True when it did, up to kExcusedFor before the event or within its window after.
     */
    bool IsExcused(const Pending& acEvent, uint32_t aGame) const noexcept;

    /**
     * Find the waiting event a game's sighting belongs to: the first inside the window that this game has not told of yet.
     *
     * @param aSameKey The events waiting under the sighting's key.
     * @param aGame The game, by player id.
     * @param aTick When it saw it.
     * @return The event; null when the sighting is a new one.
     */
    static Pending* FindToJoin(std::vector<Pending>& aSameKey, uint32_t aGame, uint64_t aTick) noexcept;

    /**
     * Say what came of an event once its window passed.
     *
     * @param acEvent The event.
     * @return Its outcome, with the games that should have seen it and did not.
     */
    Outcome OutcomeOf(const Pending& acEvent) const noexcept;

    //! The games that said they will not see an event, by its key.
    std::unordered_map<Key, std::vector<Excused>, KeyHash> m_excused;
    //! The events waiting, by key, so a sighting finds its event without a walk over all of them.
    std::unordered_map<Key, std::vector<Pending>, KeyHash> m_pending;
    size_t m_waiting{};
};
} // namespace AuditEvents
