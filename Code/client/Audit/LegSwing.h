#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

/**
 * How far an NPC's feet swing against its pelvis over a report's window: legs that walk swing 25 to 75 units, standing ones about 3.
 * Sampled a few times a second from the nodes the graph drew (ShownBody), so a copy walking on the spot swings while its owner's stands.
 * Game types stay out of it, so it is tested without the game.
 */
class LegSwing
{
public:
    /**
     * Take one sample of where the feet are against the pelvis, across the ground.
     *
     * @param acFootX Each foot's offset east, left then right.
     * @param acFootY Each foot's offset north, left then right.
     */
    void Add(const float (&acFootX)[2], const float (&acFootY)[2]) noexcept
    {
        for (size_t side = 0; side < 2; ++side)
        {
            m_least[side][0] = m_samples ? std::min(m_least[side][0], acFootX[side]) : acFootX[side];
            m_least[side][1] = m_samples ? std::min(m_least[side][1], acFootY[side]) : acFootY[side];
            m_most[side][0] = m_samples ? std::max(m_most[side][0], acFootX[side]) : acFootX[side];
            m_most[side][1] = m_samples ? std::max(m_most[side][1], acFootY[side]) : acFootY[side];
        }
        ++m_samples;
    }

    /**
     * Tell how far the feet swung over the samples: the wider foot's span across the ground.
     *
     * @return The span in game units; 0 without samples.
     */
    float Span() const noexcept
    {
        float span = 0.f;
        for (size_t side = 0; m_samples && side < 2; ++side)
            span = std::max(span, std::hypot(m_most[side][0] - m_least[side][0], m_most[side][1] - m_least[side][1]));
        return span;
    }

    /**
     * Count the samples taken.
     *
     * @return How many.
     */
    uint32_t Samples() const noexcept { return m_samples; }

private:
    float m_least[2][2]{};
    float m_most[2][2]{};
    uint32_t m_samples{};
};
