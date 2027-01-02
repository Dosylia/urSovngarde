#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

/**
 * The lists the sync audit asks two games for when their fingerprints differ: what lies in a cell, what a container holds, what is switched off.
 * A fingerprint only says that two lists differ; the lists say which things do.
 * Plain values in and out, so the unit tests check it without a server (AuditService feeds it).
 */
namespace AuditLists
{
//! Both games have this long to answer; a list one of them never sent is dropped.
constexpr uint64_t kAnswerWithinMs = 30000;
//! The same list is asked for again no sooner than this, as it seldom changes.
constexpr uint64_t kAskAgainAfterMs = 600000;
//! One that a game never sent, as when its player had just left the cell, is asked for again this soon.
constexpr uint64_t kAskUnansweredAfterMs = 60000;

//! How many of each thing, by packed GameId; below zero for what was taken out of a container's own list, as only the change against it is counted.
using Counts = std::map<uint64_t, int64_t>;

/** What a member's list has more of than its leader's, and the other way round. */
struct Difference
{
    std::vector<std::pair<uint64_t, int64_t>> MoreInMember{};
    std::vector<std::pair<uint64_t, int64_t>> MoreInLeader{};
};

/**
 * Compare two lists.
 *
 * @param acMember The member's list.
 * @param acLeader The leader's list.
 * @return Each thing one has more of, with how many more.
 */
Difference Compare(const Counts& acMember, const Counts& acLeader) noexcept;

/** A list two games were asked for. */
struct Pair
{
    uint16_t Kind{};
    uint64_t Subject{};
    uint32_t Member{};
    uint32_t Leader{};
    Counts MemberHas{};
    Counts LeaderHas{};
    //! True when one of them had more than it sent, so some of the differences are only what was left out.
    bool IsCut{};
};

/** The lists asked for and the answers so far. */
class Waiting
{
public:
    /**
     * Start waiting for a list from a member and its leader.
     *
     * @param aKind The kind whose fingerprints differ.
     * @param aSubject What the list is of: a cell or a container.
     * @param aMember The member's game, by player id.
     * @param aLeader The leader's game, by player id.
     * @param aNowMs Now.
     * @return False when it was asked for not long ago, or too many are waited for: then nobody is to be asked.
     */
    bool Start(uint16_t aKind, uint64_t aSubject, uint32_t aMember, uint32_t aLeader, uint64_t aNowMs) noexcept;

    /**
     * Take a game's answer; one nobody waits for is left alone.
     *
     * @param aGame The game, by player id.
     * @param aKind The kind.
     * @param aSubject What the list is of.
     * @param acCounts The list.
     * @param aIsCut True when the game had more than it sent.
     */
    void Answer(uint32_t aGame, uint16_t aKind, uint64_t aSubject, const Counts& acCounts, bool aIsCut = false) noexcept;

    /**
     * Take the lists both games sent, and drop those waited for too long.
     *
     * @param aNowMs Now.
     * @return The lists to compare, each once.
     */
    std::vector<Pair> TakeAnswered(uint64_t aNowMs) noexcept;

    /**
     * Forget a game, as when its player leaves.
     *
     * @param aGame The game, by player id.
     */
    void ForgetGame(uint32_t aGame) noexcept;

    /**
     * Forget every list, as a session ends.
     */
    void Clear() noexcept;

    //! The most lists waited for at once.
    static constexpr size_t kMostOpen = 64;
    //! The most lists remembered at once, those already compared included.
    static constexpr size_t kMostRemembered = 1024;

private:
    /** A list, when it was asked for, and who has answered. */
    struct Entry
    {
        Pair Lists{};
        uint64_t AskedMs{};
        bool MemberAnswered{};
        bool LeaderAnswered{};
        bool Done{};
    };

    //! One entry for each list and pair of games, kept until it may be asked for again.
    std::vector<Entry> m_entries;
};
} // namespace AuditLists
