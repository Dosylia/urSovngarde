#include "AuditAsks.h"

#include <algorithm>

namespace AuditAsks
{
/**
 * Want a question asked; left out when that game was asked it a moment ago, or asked too many already.
 *
 * @param aGame The game, by player id.
 * @param acQuestion The question.
 * @param aNowMs Now.
 */
void Questions::Want(const uint32_t aGame, const Question& acQuestion, const uint64_t aNowMs) noexcept
{
    auto& askedAt = m_askedAt[aGame];
    if (askedAt.contains(acQuestion) || askedAt.size() >= kMostPerGame)
        return;
    askedAt[acQuestion] = aNowMs;
    m_wanted[aGame].push_back(acQuestion);
}

/**
 * Want a question asked even when that game was asked it a moment ago: another game now waits for the answer too.
 * The caller keeps it rare.
 *
 * @param aGame The game, by player id.
 * @param acQuestion The question.
 * @param aNowMs Now.
 */
void Questions::WantAnew(const uint32_t aGame, const Question& acQuestion, const uint64_t aNowMs) noexcept
{
    const auto& cWanted = m_wanted[aGame];
    if (std::find(cWanted.begin(), cWanted.end(), acQuestion) != cWanted.end())
        return;
    m_askedAt[aGame].erase(acQuestion);
    Want(aGame, acQuestion, aNowMs);
}

/**
 * Take the questions to send now, and forget those asked long enough ago to be asked again.
 *
 * @param aNowMs Now.
 * @return Each game with something to be asked, once.
 */
std::vector<Ask> Questions::TakeDue(const uint64_t aNowMs) noexcept
{
    std::vector<Ask> due;
    for (auto& [cGame, questions] : m_wanted)
        if (!questions.empty())
            due.push_back(Ask{cGame, std::move(questions)});
    m_wanted.clear();
    for (auto& [cGame, askedAt] : m_askedAt)
        std::erase_if(askedAt, [aNowMs](const auto& acEntry) { return aNowMs >= acEntry.second + kAskAgainAfterMs; });
    return due;
}

/**
 * Forget a game, as when its player leaves.
 *
 * @param aGame The game, by player id.
 */
void Questions::ForgetGame(const uint32_t aGame) noexcept
{
    m_askedAt.erase(aGame);
    m_wanted.erase(aGame);
}

/**
 * Forget every game, as a session ends.
 */
void Questions::Clear() noexcept
{
    m_askedAt.clear();
    m_wanted.clear();
}
} // namespace AuditAsks
