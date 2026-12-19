#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

//! Which package actions of the running scenes the party's games know are complete.
//! A scene's package completes only in the game that runs its NPC, so that game tells the others, whose copies of the scene would wait for it for good.
//! Pure, so the unit tests check it (Code/tests/scene_action_book.cpp).
class SceneActionBook
{
public:
    using Clock = std::chrono::steady_clock;

    //! A scene's action, as another game said it is complete.
    struct Word
    {
        uint32_t SceneId{};
        uint32_t ActionIndex{};
        Clock::time_point At{};
    };

    //! How long a word waits for its scene to begin here: the games begin one within a moment of each other.
    //! A later run of the same scene must not take the word of an earlier one.
    static constexpr std::chrono::seconds kWaitsForScene{10};

    /**
     * Start a new run of a scene: nothing of it has been told yet.
     * A word that came just before stays, as the other game can begin the scene first.
     *
     * @param aSceneId The scene.
     */
    void Begin(const uint32_t aSceneId) noexcept { m_known.erase(aSceneId); }

    /**
     * End a scene's run: what was told and heard of it is over.
     *
     * @param aSceneId The scene.
     */
    void End(const uint32_t aSceneId) noexcept
    {
        m_known.erase(aSceneId);
        std::erase_if(m_words, [aSceneId](const Word& acWord) { return acWord.SceneId == aSceneId; });
    }

    /**
     * Note an action complete in this game, which runs its NPC.
     *
     * @param aSceneId The scene.
     * @param aActionIndex The action's index in the scene.
     * @return True the first time in this run, when the others have to be told; false when they know.
     */
    [[nodiscard]] bool NoteDoneHere(const uint32_t aSceneId, const uint32_t aActionIndex) noexcept { return m_known[aSceneId].insert(aActionIndex).second; }

    /**
     * Take another game's word that an action is complete.
     *
     * @param aSceneId The scene.
     * @param aActionIndex The action's index in the scene.
     * @param aNow The time now.
     */
    void NoteDoneElsewhere(const uint32_t aSceneId, const uint32_t aActionIndex, const Clock::time_point aNow) noexcept
    {
        m_known[aSceneId].insert(aActionIndex);
        m_words.push_back({aSceneId, aActionIndex, aNow});
    }

    /**
     * Carry out the words that can be, and drop those whose scene did not begin here in time.
     *
     * @param aNow The time now.
     * @param aCarryOut Called with each word: returns true once it is settled, false while its action has yet to start here.
     * @param aIsPlaying Called with a scene: whether it plays here.
     */
    template <class TCarryOut, class TIsPlaying> void Settle(const Clock::time_point aNow, TCarryOut&& aCarryOut, TIsPlaying&& aIsPlaying) noexcept
    {
        std::erase_if(m_words, [&](const Word& acWord) { return aIsPlaying(acWord.SceneId) ? aCarryOut(acWord) : aNow - acWord.At > kWaitsForScene; });
    }

    /**
     * Forget everything: the party or the save is another one.
     */
    void Clear() noexcept
    {
        m_known.clear();
        m_words.clear();
    }

private:
    //! Per scene, the actions of its current run told to the others or heard from them.
    std::map<uint32_t, std::set<uint32_t>> m_known;
    std::vector<Word> m_words;
};
