#pragma once

#include "CaptureFile.h"

#include <chrono>
#include <map>
#include <set>
#include <string>

/**
 * Records every player's movement stream at once, for a whole play session, so the rig can replay what real players did.
 * Each player's stream becomes one capture file (CaptureFile), the same as one "capture" makes for one character.
 */
class SessionRecorder
{
public:
    using Clock = std::chrono::steady_clock;

    /**
     * Start recording, forgetting any earlier recording.
     *
     * @param aNow The time the recording counts from.
     * @param aPlayersOnly True to record players only; false to record NPCs too.
     */
    void Start(Clock::time_point aNow, bool aPlayersOnly) noexcept;

    /**
     * Stop recording; what was recorded is kept until Save or the next Start.
     */
    void Stop() noexcept;

    /**
     * Check if a recording is running.
     *
     * @return True between Start and Stop.
     */
    [[nodiscard]] bool IsRecording() const noexcept;

    /**
     * Check if the recording keeps players only.
     *
     * @return True unless the last Start asked for NPCs too.
     */
    [[nodiscard]] bool PlayersOnly() const noexcept;

    /**
     * Note a movement update the server relayed.
     *
     * @param aServerId The character it is for.
     * @param acUpdate The update.
     * @param aIsPlayer Whether that character is a player's.
     * @param aNow When it arrived.
     */
    void OnUpdate(uint32_t aServerId, const ReferenceUpdate& acUpdate, bool aIsPlayer, Clock::time_point aNow) noexcept;

    /**
     * Note a batch of actions the server relayed for one character.
     *
     * @param aServerId The character they are for.
     * @param acActions The actions.
     * @param aIsPlayer Whether that character is a player's.
     * @param aNow When they arrived.
     */
    void OnActions(uint32_t aServerId, const TiltedPhoques::Vector<ActionEvent>& acActions, bool aIsPlayer, Clock::time_point aNow) noexcept;

    /**
     * Write one capture file per recorded character: "<prefix>-<server id in hex>.cap".
     *
     * @param acPrefix The path and name the files start with.
     * @return How many files were written whole.
     */
    size_t Save(const std::string& acPrefix) const noexcept;

    /**
     * Count the recorded characters.
     *
     * @return How many characters have at least one entry.
     */
    [[nodiscard]] size_t Characters() const noexcept;

    /**
     * Count the recorded entries over all characters.
     *
     * @return The number of movement updates and action batches kept.
     */
    [[nodiscard]] size_t Entries() const noexcept;

    /**
     * The recorded stream of one player, so a script can replay it at once without a file.
     *
     * @return The stream of the player with the lowest server id, or null when no player was recorded.
     */
    [[nodiscard]] const std::vector<CapturedUpdate>* FirstPlayerStream() const noexcept;

private:
    /**
     * Check if a character's stream is recorded at all.
     *
     * @param aIsPlayer Whether the character is a player's.
     * @return True while recording, for players always and for NPCs unless recording players only.
     */
    [[nodiscard]] bool Wanted(bool aIsPlayer) const noexcept;

    /**
     * The milliseconds since the recording started.
     *
     * @param aNow The time to measure.
     * @return The elapsed milliseconds.
     */
    [[nodiscard]] uint32_t ElapsedMs(Clock::time_point aNow) const noexcept;

    bool m_recording{false};
    bool m_playersOnly{true};
    Clock::time_point m_start{};
    std::map<uint32_t, std::vector<CapturedUpdate>> m_streams;
    std::set<uint32_t> m_players;
};
