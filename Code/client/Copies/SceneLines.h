#pragma once

#include <charconv>
#include <chrono>
#include <cstdint>
#include <string_view>

// Whether this game's own copy of a scene speaks, so a scene line from the speaker's owner plays once.
namespace SceneLines
{
//! A line one of this game's NPC copies said in a scene of its own.
void NoteCopyLine(uint32_t aSceneId) noexcept;
//! Whether any copy said a line of that scene at or after that moment.
bool SceneSpokeSince(uint32_t aSceneId, std::chrono::steady_clock::time_point aSince) noexcept;

/**
 * Check whether a voice file is a line's second sentence or a later one.
 * A scene starts a copy's line, but only the NPC's AI, which a copy does not run, goes on to the next sentence.
 *
 * @param aFile The voice file, which the game names by topic, then by sentence: "..._000D07EB_2.wav".
 * @return True past the first sentence; false for the first one, and for a file not named so.
 */
[[nodiscard]] inline bool IsLaterSentence(const std::string_view aFile) noexcept
{
    const size_t cNumberAt = aFile.rfind('_');
    if (cNumberAt == std::string_view::npos)
        return false;
    const char* const cpEnd = aFile.data() + aFile.size();
    uint32_t sentence = 0;
    const auto [cpRest, cError] = std::from_chars(aFile.data() + cNumberAt + 1, cpEnd, sentence);
    return cError == std::errc{} && cpRest != cpEnd && *cpRest == '.' && sentence > 1;
}
} // namespace SceneLines
