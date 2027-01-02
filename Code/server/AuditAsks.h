#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

/**
 * What the sync audit still has to ask each game: how many of an item its player holds, or a list in full.
 * A game is asked one question at most once in a while, and all of them in one message, so a game that reports many items does not get a message for each.
 * Plain values in and out, so the unit tests check it without a server (AuditService feeds it).
 */
namespace AuditAsks
{
//! A game is asked the same question again this long after the last time.
constexpr uint64_t kAskAgainAfterMs = 10000;

/** A question: which kind, and about what. */
struct Question
{
    uint16_t Kind{};
    uint64_t Subject{};

    /**
     * Order two questions, by kind and then by subject.
     *
     * @param acRhs The other question.
     * @return Their order.
     */
    auto operator<=>(const Question& acRhs) const noexcept = default;
};

/** One game and the questions to ask it. */
struct Ask
{
    uint32_t Game{};
    std::vector<Question> Questions{};
};

/** The questions for each game. */
class Questions
{
public:
    /**
     * Want a question asked; left out when that game was asked it a moment ago, or asked too many already.
     *
     * @param aGame The game, by player id.
     * @param acQuestion The question.
     * @param aNowMs Now.
     */
    void Want(uint32_t aGame, const Question& acQuestion, uint64_t aNowMs) noexcept;

    /**
     * Want a question asked even when that game was asked it a moment ago: another game now waits for the answer too.
     * The caller keeps it rare.
     *
     * @param aGame The game, by player id.
     * @param acQuestion The question.
     * @param aNowMs Now.
     */
    void WantAnew(uint32_t aGame, const Question& acQuestion, uint64_t aNowMs) noexcept;

    /**
     * Take the questions to send now, and forget those asked long enough ago to be asked again.
     *
     * @param aNowMs Now.
     * @return Each game with something to be asked, once.
     */
    std::vector<Ask> TakeDue(uint64_t aNowMs) noexcept;

    /**
     * Forget a game, as when its player leaves.
     *
     * @param aGame The game, by player id.
     */
    void ForgetGame(uint32_t aGame) noexcept;

    /**
     * Forget every game, as a session ends.
     */
    void Clear() noexcept;

    //! The most questions one game is asked in kAskAgainAfterMs: a game that invents items is cut.
    static constexpr size_t kMostPerGame = 256;

private:
    //! When each game was last asked each question.
    std::unordered_map<uint32_t, std::map<Question, uint64_t>> m_askedAt;
    //! The questions wanted since the last take.
    std::unordered_map<uint32_t, std::vector<Question>> m_wanted;
};
} // namespace AuditAsks
