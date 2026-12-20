#pragma once

#include <DriftRules.h>

#include <Structs/ActorPresence.h>

struct World;
struct Player;
struct UpdateEvent;
struct PlayerLeaveEvent;

/**
 * @brief Measures how far the games' copies of characters drift from their owners' (step 0 of the sync plan).
 *
 * Every game reports each character it has loaded every 2 s, with its place, health and life (PresenceService).
 * For each character, each other game's copy is compared with the owner's game at the same report.
 * A difference seen twice in a row opens a "Drift:" line in the log, and its end closes it with how long it lasted.
 * Once a minute a summary says how many copies were compared and how many differ.
 * It only measures: nothing is sent and nothing is put right.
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
    //! One game's copy of one character: its streak and what its open drift has looked like.
    struct Watch
    {
        //! Its run of agreeing or differing reports.
        DriftRules::Streak Streak{};
        //! The copy's report compared last, so each is counted once.
        uint64_t LastTick{};
        //! When it was compared last, to forget it once it is no longer compared.
        std::chrono::steady_clock::time_point LastCompared{};
        //! When its open drift began.
        std::chrono::steady_clock::time_point OpenedAt{};
        //! Every way it differed while open (DriftRules::Kind bits).
        uint8_t KindsWhileOpen{};
        //! The farthest it was from its owner's place while open.
        float FarthestWhileOpen{};
    };

    //! What a minute of comparisons came to, for the summary.
    struct Minute
    {
        uint32_t Comparisons{};
        uint32_t Opened{};
        uint32_t Closed{};
        //! The characters compared, by server id.
        TiltedPhoques::Set<uint32_t> Characters{};
    };

    //! A copy to compare: which game shows it, as what, and what it shows.
    struct CopyReport
    {
        uint32_t PlayerId{};
        ActorPresenceKind Kind{ActorPresenceKind::Copy};
        DriftRules::Sample Sample{};
    };

    /**
     * Four times a second, compare each character's copies with its owner's game, for reports not compared yet.
     *
     * @param acEvent The server's update.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

    /**
     * Forget a departing player's copies, saying which still differed.
     *
     * @param acEvent The player who disconnected.
     */
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;

    /**
     * Forget the watch of a game that now owns the character it had a copy of, saying whether it still differed.
     *
     * @param aCharacter The character's server id.
     * @param aOwnerId Its owner's player id now.
     * @param aNow Now.
     */
    void EndWatchOfNewOwner(uint32_t aCharacter, uint32_t aOwnerId, std::chrono::steady_clock::time_point aNow) noexcept;

    /**
     * Compare one game's copy with the owner's game, and log a drift that opens or closes.
     *
     * @param aCharacter The character's server id.
     * @param acOwner What the owner's game shows, with its speed.
     * @param aOwnerId The owner's player id.
     * @param acCopy The other game's report.
     * @param aNow Now.
     */
    void CompareCopy(uint32_t aCharacter, const DriftRules::Sample& acOwner, uint32_t aOwnerId, const CopyReport& acCopy, std::chrono::steady_clock::time_point aNow) noexcept;

    /**
     * Forget copies not compared for a while: the character unloaded, changed hands or is gone.
     *
     * @param aNow Now.
     */
    void ForgetStaleWatches(std::chrono::steady_clock::time_point aNow) noexcept;

    /**
     * Log the minute's summary, then start a new minute.
     *
     * @param aNow Now.
     */
    void LogSummaryWhenDue(std::chrono::steady_clock::time_point aNow) noexcept;

    /**
     * Name a player for the log.
     *
     * @param aPlayerId The player's id.
     * @return "player 3 'name'", or "player 3" when they have left.
     */
    std::string NamePlayer(uint32_t aPlayerId) const noexcept;

    /**
     * Name a character for the log, by its server id and its form.
     *
     * @param aCharacter The character's server id.
     * @return "actor 1A (form 1000A2C8E)", or "actor 1A" when it is gone.
     */
    std::string NameCharacter(uint32_t aCharacter) const noexcept;

    World& m_world;
    //! Each watched copy, by character and the game that shows it (WatchKey).
    TiltedPhoques::Map<uint64_t, Watch> m_watches{};
    Minute m_minute{};
    std::chrono::steady_clock::time_point m_minuteEnds{};
    std::chrono::steady_clock::time_point m_nextPass{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_leaveConnection;
};
