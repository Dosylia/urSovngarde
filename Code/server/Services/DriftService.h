#pragma once

#include <DriftRules.h>

#include <Structs/ActorPresence.h>

struct World;
struct Player;
struct UpdateEvent;
struct PlayerLeaveEvent;

/**
 * @brief Measures how far the games' copies of characters drift from their owners' (step 0 of the sync plan): their life, place and health.
 *
 * Every game reports each character it has loaded every 2 s, with its place, health and life (PresenceService).
 * For each character, each other game's copy is compared with the owner's game at the same report.
 * Each of the three is counted on its own watch in the sync audit's book (AuditService), which logs the differences that open and end, and each minute's totals.
 * It only measures: nothing is sent and nothing is put right, and only while the sync audit is on (AuditService::IsEnabled).
 */
struct DriftService
{
    /**
     * Compare on the server's updates, and forget a departing player's copies.
     *
     * @param aWorld The server's world, with each character's latest reports.
     * @param aDispatcher Where the server's events come from.
     */
    DriftService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;

    TP_NOCOPYMOVE(DriftService);

private:
    //! A copy to compare: which game shows it, as what, and what it shows.
    struct CopyReport
    {
        uint32_t PlayerId{};
        ActorPresenceKind Kind{ActorPresenceKind::Copy};
        DriftRules::Sample Sample{};
    };

    /**
     * Four times a second, while the sync audit is on, compare each character's copies with its owner's game, for reports not compared yet.
     *
     * @param acEvent The server's update.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

    /**
     * Forget a departing player's reports compared.
     *
     * @param acEvent The player who disconnected.
     */
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;

    /**
     * Forget the watches of a game that now owns the character it had a copy of, saying whether they still differed.
     *
     * @param aCharacter The character's server id.
     * @param aOwnerId Its owner's player id now.
     * @param aNowMs Now, on the server's clock.
     */
    void EndWatchOfNewOwner(uint32_t aCharacter, uint32_t aOwnerId, uint64_t aNowMs) noexcept;

    /**
     * Compare one game's copy with the owner's game, and count each way it differs on its own watch.
     *
     * @param aCharacter The character's server id.
     * @param acOwner What the owner's game shows, with its speed.
     * @param aOwnerId The owner's player id.
     * @param acCopy The other game's report.
     * @param aNowMs Now, on the server's clock.
     */
    void CompareCopy(uint32_t aCharacter, const DriftRules::Sample& acOwner, uint32_t aOwnerId, const CopyReport& acCopy, uint64_t aNowMs) noexcept;

    /**
     * Say how a copy differs from its owner's character, for the line that opens a difference.
     *
     * @param acOwner What the owner's game shows, with its speed.
     * @param aOwnerId The owner's player id.
     * @param acCopy The other game's report.
     * @param acFinding What the comparison found.
     * @return The words.
     */
    std::string DescribeDrift(const DriftRules::Sample& acOwner, uint32_t aOwnerId, const CopyReport& acCopy, const DriftRules::Finding& acFinding) const noexcept;

    World& m_world;
    //! The copy report compared last, by character and the game that shows it (WatchKey), so each is counted once.
    TiltedPhoques::Map<uint64_t, uint64_t> m_lastTicks{};
    std::chrono::steady_clock::time_point m_nextPass{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_leaveConnection;
};
