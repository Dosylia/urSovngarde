#pragma once

#include <chrono>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

/**
 * How long each of several things has been waiting, told once when a wait gets long and once when a noticeable one is over.
 * Plain values in and out, so the unit tests check it without the game.
 */
class LongWaits
{
public:
    using TTime = std::chrono::steady_clock::time_point;

    //! A wait this long is told while it lasts.
    static constexpr auto kLong = std::chrono::seconds(5);
    //! One this long is told when it is over.
    static constexpr auto kNoticeable = std::chrono::seconds(1);

    /** One thing's wait, as told. */
    struct Told
    {
        uint64_t Who{};
        std::chrono::milliseconds For{};
        //! It is still waiting; otherwise its wait is over.
        bool StillWaits{};
    };

    /**
     * Take a look at what waits now.
     *
     * @param acWaiting Everything that waits.
     * @param aNow When this look is.
     * @return What there is to tell.
     */
    std::vector<Told> Look(const std::span<const uint64_t> acWaiting, const TTime aNow)
    {
        std::vector<Told> told;
        for (const uint64_t cWho : acWaiting)
        {
            Wait& wait = m_waits.try_emplace(cWho, Wait{aNow}).first->second;
            wait.SeenAt = aNow;
            if (wait.IsTold || aNow - wait.Since < kLong)
                continue;
            wait.IsTold = true;
            told.push_back(Told{cWho, std::chrono::duration_cast<std::chrono::milliseconds>(aNow - wait.Since), true});
        }
        for (auto it = m_waits.begin(); it != m_waits.end();)
        {
            if (it->second.SeenAt == aNow)
            {
                ++it;
                continue;
            }
            if (aNow - it->second.Since >= kNoticeable)
                told.push_back(Told{it->first, std::chrono::duration_cast<std::chrono::milliseconds>(aNow - it->second.Since), false});
            it = m_waits.erase(it);
        }
        return told;
    }

    /**
     * Forget every wait: a loading screen makes everything wait.
     */
    void Forget() noexcept { m_waits.clear(); }

private:
    struct Wait
    {
        TTime Since{};
        TTime SeenAt{};
        bool IsTold{};
    };
    std::unordered_map<uint64_t, Wait> m_waits;
};
