#include "AuditLists.h"

#include <algorithm>

namespace AuditLists
{
namespace
{
/**
 * List what one list has more of than another.
 * A thing missing from a list counts zero there, so it is the fuller side against a count below zero.
 *
 * @param acOne The list.
 * @param acOther The other list.
 * @return Each thing it has more of, with how many more.
 */
std::vector<std::pair<uint64_t, int64_t>> MoreIn(const Counts& acOne, const Counts& acOther) noexcept
{
    Counts ahead = acOne;
    for (const auto& [cThing, cCount] : acOther)
        ahead[cThing] -= cCount;
    std::vector<std::pair<uint64_t, int64_t>> more;
    for (const auto& [cThing, cAhead] : ahead)
        if (cAhead > 0)
            more.emplace_back(cThing, cAhead);
    return more;
}
} // namespace

/**
 * Compare two lists.
 *
 * @param acMember The member's list.
 * @param acLeader The leader's list.
 * @return Each thing one has more of, with how many more.
 */
Difference Compare(const Counts& acMember, const Counts& acLeader) noexcept
{
    return Difference{MoreIn(acMember, acLeader), MoreIn(acLeader, acMember)};
}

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
bool Waiting::Start(const uint16_t aKind, const uint64_t aSubject, const uint32_t aMember, const uint32_t aLeader, const uint64_t aNowMs) noexcept
{
    std::erase_if(m_entries,
                  [aNowMs](const Entry& acEntry)
                  {
                      const bool cBothAnswered = acEntry.MemberAnswered && acEntry.LeaderAnswered;
                      return aNowMs >= acEntry.AskedMs + (cBothAnswered ? kAskAgainAfterMs : kAskUnansweredAfterMs);
                  });
    const auto cIsSame = [&](const Entry& acEntry)
    {
        const Pair& cLists = acEntry.Lists;
        return cLists.Kind == aKind && cLists.Subject == aSubject && cLists.Member == aMember && cLists.Leader == aLeader;
    };
    const auto cOpen = std::count_if(m_entries.begin(), m_entries.end(), [](const Entry& acEntry) { return !acEntry.Done; });
    if (static_cast<size_t>(cOpen) >= kMostOpen || m_entries.size() >= kMostRemembered || std::any_of(m_entries.begin(), m_entries.end(), cIsSame))
        return false;
    m_entries.push_back(Entry{Pair{aKind, aSubject, aMember, aLeader}, aNowMs});
    return true;
}

/**
 * Take a game's answer; one nobody waits for is left alone.
 *
 * @param aGame The game, by player id.
 * @param aKind The kind.
 * @param aSubject What the list is of.
 * @param acCounts The list.
 * @param aIsCut True when the game had more than it sent.
 */
void Waiting::Answer(const uint32_t aGame, const uint16_t aKind, const uint64_t aSubject, const Counts& acCounts, const bool aIsCut) noexcept
{
    for (Entry& entry : m_entries)
    {
        Pair& lists = entry.Lists;
        if (entry.Done || lists.Kind != aKind || lists.Subject != aSubject)
            continue;
        if (lists.Member == aGame || lists.Leader == aGame)
            lists.IsCut |= aIsCut;
        if (lists.Member == aGame)
        {
            lists.MemberHas = acCounts;
            entry.MemberAnswered = true;
        }
        if (lists.Leader == aGame)
        {
            lists.LeaderHas = acCounts;
            entry.LeaderAnswered = true;
        }
    }
}

/**
 * Take the lists both games sent, and drop those waited for too long.
 *
 * @param aNowMs Now.
 * @return The lists to compare, each once.
 */
std::vector<Pair> Waiting::TakeAnswered(const uint64_t aNowMs) noexcept
{
    std::vector<Pair> answered;
    for (Entry& entry : m_entries)
    {
        if (entry.Done)
            continue;
        const bool cBothAnswered = entry.MemberAnswered && entry.LeaderAnswered;
        entry.Done = cBothAnswered || aNowMs >= entry.AskedMs + kAnswerWithinMs;
        if (cBothAnswered)
            answered.push_back(entry.Lists);
        // The entry stays, so the list is not asked for again too soon; its contents do not.
        if (entry.Done)
        {
            entry.Lists.MemberHas.clear();
            entry.Lists.LeaderHas.clear();
        }
    }
    return answered;
}

/**
 * Forget a game, as when its player leaves.
 *
 * @param aGame The game, by player id.
 */
void Waiting::ForgetGame(const uint32_t aGame) noexcept
{
    std::erase_if(m_entries, [aGame](const Entry& acEntry) { return acEntry.Lists.Member == aGame || acEntry.Lists.Leader == aGame; });
}

/**
 * Forget every list, as a session ends.
 */
void Waiting::Clear() noexcept
{
    m_entries.clear();
}
} // namespace AuditLists
