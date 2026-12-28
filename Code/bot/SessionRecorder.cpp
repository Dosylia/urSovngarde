#include "SessionRecorder.h"

#include <spdlog/fmt/fmt.h>

/**
 * Start recording, forgetting any earlier recording.
 *
 * @param aNow The time the recording counts from.
 * @param aPlayersOnly True to record players only; false to record NPCs too.
 */
void SessionRecorder::Start(const Clock::time_point aNow, const bool aPlayersOnly) noexcept
{
    m_streams.clear();
    m_players.clear();
    m_start = aNow;
    m_playersOnly = aPlayersOnly;
    m_recording = true;
}

/**
 * Stop recording; what was recorded is kept until Save or the next Start.
 */
void SessionRecorder::Stop() noexcept
{
    m_recording = false;
}

/**
 * Check if a recording is running.
 *
 * @return True between Start and Stop.
 */
bool SessionRecorder::IsRecording() const noexcept
{
    return m_recording;
}

/**
 * Check if the recording keeps players only.
 *
 * @return True unless the last Start asked for NPCs too.
 */
bool SessionRecorder::PlayersOnly() const noexcept
{
    return m_playersOnly;
}

/**
 * Note a movement update the server relayed.
 *
 * @param aServerId The character it is for.
 * @param acUpdate The update.
 * @param aIsPlayer Whether that character is a player's.
 * @param aNow When it arrived.
 */
void SessionRecorder::OnUpdate(const uint32_t aServerId, const ReferenceUpdate& acUpdate, const bool aIsPlayer, const Clock::time_point aNow) noexcept
{
    if (!Wanted(aIsPlayer))
        return;
    m_streams[aServerId].push_back({ElapsedMs(aNow), true, acUpdate, {}});
    if (aIsPlayer)
        m_players.insert(aServerId);
}

/**
 * Note a batch of actions the server relayed for one character.
 *
 * @param aServerId The character they are for.
 * @param acActions The actions.
 * @param aIsPlayer Whether that character is a player's.
 * @param aNow When they arrived.
 */
void SessionRecorder::OnActions(const uint32_t aServerId, const TiltedPhoques::Vector<ActionEvent>& acActions, const bool aIsPlayer,
                                const Clock::time_point aNow) noexcept
{
    if (Wanted(aIsPlayer) && !acActions.empty())
        m_streams[aServerId].push_back({ElapsedMs(aNow), false, {}, acActions});
}

/**
 * Write one capture file per recorded character: "<prefix>-<server id in hex>.cap".
 *
 * @param acPrefix The path and name the files start with.
 * @return How many files were written whole.
 */
size_t SessionRecorder::Save(const std::string& acPrefix) const noexcept
{
    size_t written = 0;
    for (const auto& [cServerId, cStream] : m_streams)
        if (CaptureFile::Save(fmt::format("{}-{:X}.cap", acPrefix, cServerId), cStream))
            ++written;
    return written;
}

/**
 * Count the recorded characters.
 *
 * @return How many characters have at least one entry.
 */
size_t SessionRecorder::Characters() const noexcept
{
    return m_streams.size();
}

/**
 * Count the recorded entries over all characters.
 *
 * @return The number of movement updates and action batches kept.
 */
size_t SessionRecorder::Entries() const noexcept
{
    size_t entries = 0;
    for (const auto& [cServerId, cStream] : m_streams)
        entries += cStream.size();
    return entries;
}

/**
 * The recorded stream of one player, so a script can replay it at once without a file.
 *
 * @return The stream of the player with the lowest server id, or null when no player was recorded.
 */
const std::vector<CapturedUpdate>* SessionRecorder::FirstPlayerStream() const noexcept
{
    if (m_players.empty())
        return nullptr;
    const auto cIt = m_streams.find(*m_players.begin());
    return cIt != m_streams.end() ? &cIt->second : nullptr;
}

/**
 * Check if a character's stream is recorded at all.
 *
 * @param aIsPlayer Whether the character is a player's.
 * @return True while recording, for players always and for NPCs unless recording players only.
 */
bool SessionRecorder::Wanted(const bool aIsPlayer) const noexcept
{
    return m_recording && (aIsPlayer || !m_playersOnly);
}

/**
 * The milliseconds since the recording started.
 *
 * @param aNow The time to measure.
 * @return The elapsed milliseconds.
 */
uint32_t SessionRecorder::ElapsedMs(const Clock::time_point aNow) const noexcept
{
    return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(aNow - m_start).count());
}
