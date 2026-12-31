#pragma once

#include <Structs/GameId.h>
#include <Events/EventDispatcher.h>
#include <UI/Banner/DeathSentence.h>
#include <Games/Skyrim/GameSound.h>

struct World;
struct TransportService;
struct PlayerCharacter;

struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct ServerSettings;
struct GridCellChangeEvent;
struct CellChangeEvent;
struct PlayerDialogueEvent;
struct PlayerLevelEvent;
struct PartyJoinedEvent;
struct PartyLeftEvent;

struct NotifyPlayerRespawn;
struct NotifyDownedState;
struct NotifyNpcPluginsDiffer;

/**
 * @brief Handles logic related to the local player.
 */
struct PlayerService final : BSTEventSink<TESLoadGameEvent>
{
    PlayerService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~PlayerService() noexcept = default;

    TP_NOCOPYMOVE(PlayerService);

protected:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnConnected(const ConnectedEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;
    void OnServerSettingsReceived(const ServerSettings& acSettings) noexcept;
    void OnNotifyPlayerRespawn(const NotifyPlayerRespawn& acMessage) const noexcept;
    void OnNotifyDownedState(const NotifyDownedState& acMessage) noexcept;
    void OnNotifyNpcPluginsDiffer(const NotifyNpcPluginsDiffer& acMessage) const noexcept;
    void OnGridCellChangeEvent(const GridCellChangeEvent& acEvent) const noexcept;
    void OnCellChangeEvent(const CellChangeEvent& acEvent) const noexcept;
    void OnPlayerDialogueEvent(const PlayerDialogueEvent& acEvent) const noexcept;
    void OnPlayerLevelEvent(const PlayerLevelEvent& acEvent) const noexcept;
    void OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept;
    void OnPartyLeftEvent(const PartyLeftEvent& acEvent) noexcept;
    BSTEventResult OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*) override;

private:
    //! Where the game would have saved last; the server keeps the last one each player sends (SafePointRequest).
    struct SafePoint
    {
        bool Known{};
        GameId CellId{};
        GameId WorldSpaceId{};
        glm::vec3 Position{};
    };

    /**
     * @brief Takes the player from down to revived or respawned: waits for a revive, then fades and respawns.
     */
    void RunRespawnUpdates() noexcept;
    void RunPostDeathUpdates() noexcept;
    /**
     * @brief A safe point once a loading screen (a load door, fast travel, a loaded save) or a sleep or wait has ended, as the game's autosaves do.
     * Also notes every loading screen, which tells a save loaded while down from a bleedout that ended by itself.
     */
    void RunSafePointUpdates() noexcept;
    /**
     * @brief Records where the player stands as the safe point to respawn at, and sends it to the server.
     * Records nothing while offline, in combat, down or getting up, or in the main menu's room.
     */
    void RecordSafePoint() noexcept;
    //! Fades out and respawns the player once the screen is black, at that point when known.
    void StartRespawn(const SafePoint& acWhere) noexcept;
    //! A party member revived the player: back on its feet where it lies, with part of its health.
    void StandUp(uint32_t aReviverId) noexcept;
    /**
     * Tell whether the player's down holds: it lasts until a revive, giving up, the end of the wait or a fallen party.
     * It does not hold after a loaded save or during a brawl, where the game stands the player up on purpose.
     *
     * @return True while the down holds.
     */
    [[nodiscard]] bool IsDownHeld() const noexcept;
    /**
     * Take back any health the player gets while down: a level-up, a potion or a healing spell.
     * The game's stand-up that health asks for is refused while the down holds (DownedHold); taken back, the health no longer asks for it.
     * Only a revive, giving up, the end of the wait or a fallen party may end a down; a revive leaves the down first (StandUp), so it is not taken back.
     * Called only while the down holds (not after a loaded save or in a brawl, where the game stands the player up on purpose), and acts only while the game still has the player bleeding out.
     * Logged once per down.
     *
     * @param apPlayer This game's player, down.
     */
    void KeepDownedHealthAtZero(PlayerCharacter* apPlayer) noexcept;
    /**
     * Give the player the cues of being down, every frame: the countdown, and in both hands the heartbeat, or a rising buzz while both grips are held.
     * After a revive, one strong pulse.
     */
    void RunDownedCues() noexcept;
    /**
     * While down, show the seconds left to be revived: a draining bar in the headset, a HUD line every 15 s in the flat game.
     * The bar goes once the player is no longer down.
     *
     * @param aNow The current time.
     */
    void ShowDownedCountdown(std::chrono::steady_clock::time_point aNow) noexcept;
    //! While down: both grips held long enough to give up the wait.
    bool HeldToGiveUp(std::chrono::steady_clock::time_point aNow) noexcept;
    //! The heartbeat sound starts as the player goes down and stops however the down ends.
    void StartHeartbeat() noexcept;
    void StopHeartbeat() noexcept;
    //! While up: where the player stood lately, to tell a fall (m_downFell).
    void SampleHeight(std::chrono::steady_clock::time_point aNow) noexcept;
    //! How the player went down, as the death card says it ("Lydia was slain by Bandit Chief using Iron War Axe").
    std::string DeathLine() const noexcept;
    //! Who and what landed the blow that downed the player, with their names as they are now.
    DeathSentence::Cause DowningCause() const noexcept;
    /**
     * @brief Make sure difficulty doesn't get changed while connected
     */
    void RunDifficultyUpdates() const noexcept;
    void RunLevelUpdates() const noexcept;
    /**
     * Send the player's look when their race changed, so that the others rebuild the player's copy.
     * That covers beast form, becoming a vampire, a cure and a console setrace.
     */
    void RunRaceChangeDetection() const noexcept;
    void RunPlaceUpdates() noexcept;
    void RunCrashPlaceNote() noexcept;
    void RunNpcPluginReport() noexcept;
#ifdef SKYRIMVR
    /**
     * @brief Take the world map away from a player who is losing health.
     */
    void RunMapCloseUpdates() noexcept;
#endif

    void ToggleDeathSystem(bool aSet) noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    enum class DownState
    {
        kUp,
        kDown,       // in bleedout, waiting for a revive until m_respawnDeadline
        kRespawning, // fading out, respawning at m_respawnAt
    };
    DownState m_downState = DownState::kUp;
    // The party members holding this downed player now, the newest last: the banner names the newest.
    TiltedPhoques::Vector<uint32_t> m_revivers;
    std::chrono::steady_clock::time_point m_downedAt{};
    // Whether health given while down was taken back yet in this down (KeepDownedHealthAtZero), for its one log line.
    bool m_healthTakenBackThisDown = false;
    std::chrono::steady_clock::time_point m_respawnDeadline{};
    // The server's revive window for this down, 0 until it is told, when it ends, and when the countdown is next shown.
    uint32_t m_downedSeconds = 0;
    std::chrono::steady_clock::time_point m_downedUntil{};
    std::chrono::steady_clock::time_point m_nextCountdownAt{};
    std::chrono::steady_clock::time_point m_respawnAt{};
    SafePoint m_respawnPoint{};
    SafePoint m_ownSafePoint{};
    // For RunSafePointUpdates: the loading screens counted and the rest menu as last seen, when to record the next safe point, and whether a loading screen showed since going down or starting the respawn.
    uint32_t m_loadingScreens = 0;
    bool m_restMenuOpen = false;
    // A save was loaded since the player went down; the game's event comes on another thread than the update.
    std::atomic<bool> m_saveLoaded{false};
    std::chrono::steady_clock::time_point m_nextMenuCheck{};
    std::chrono::steady_clock::time_point m_safePointAt{};
    // After a revive, bleedout recovery is blocked again once the player has stood up (or the wait gives up).
    bool m_standingUp = false;
    float m_revivedHealth = 0.f;
    std::chrono::steady_clock::time_point m_standUpDeadline{};
    // The cues of being down: the heartbeat's sound and when its beats began, when both grips began to be held, and how long a revive's pulse lasts.
    GameSound::Handle m_heartbeatSound{};
    std::chrono::steady_clock::time_point m_heartbeatSince{};
    std::chrono::steady_clock::time_point m_giveUpSince{};
    std::chrono::steady_clock::time_point m_revivePulseUntil{};
    // The player's height lately (SampleHeight), and whether it had just dropped from high up when it went down.
    std::array<std::pair<std::chrono::steady_clock::time_point, float>, 32> m_heights{};
    size_t m_nextHeight = 0;
    bool m_downFell = false;
    // How the player went down, told once the game has told of the blow (RunRespawnUpdates); the death line is made from it later.
    // Told only then, blows on the downed player could push that one out of DeathCause's few slots, and its attacker could be gone.
    std::optional<DeathSentence::Cause> m_downingCause;
    //! No difficulty known: past the game's last one, so PlayerCharacter::SetDifficulty leaves the game's as it is.
    static constexpr int32_t cNoDifficulty = 6;
    int32_t m_serverDifficulty = cNoDifficulty;
    //! The player's own difficulty, from before the server's first settings of a session, put back when it ends.
    int32_t m_previousDifficulty = cNoDifficulty;

    bool m_isDeathSystemEnabled = true;

    bool m_knockdownStart = false;
    std::chrono::steady_clock::time_point m_knockdownDeadline{};

    bool m_godmodeStart = false;
    std::chrono::steady_clock::time_point m_godmodeDeadline{};

    uint32_t m_cachedMainSpellId = 0;
    uint32_t m_cachedSecondarySpellId = 0;
    uint32_t m_cachedPowerId = 0;

#ifdef SKYRIMVR
    // The health the last update saw. Negative until the first one, so that sample sets the baseline.
    float m_lastHealth = -1.f;
#endif

    //! This connection has sent the plugins adding or changing NPCs (RequestNpcPlugins).
    bool m_npcPluginsSent = false;

    // The last place sent for the public server page, and when to check again.
    String m_lastPlace;
    std::chrono::steady_clock::time_point m_nextPlaceCheck{};

    // For RunCrashPlaceNote: when to note again, and where the player last stood outside.
    std::chrono::steady_clock::time_point m_nextCrashPlaceNote{};
    String m_outsideWorldSpace; // its editor id (hex form id when it has none); empty before the first exterior
    float m_outsideX = 0.f;
    float m_outsideY = 0.f;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_settingsConnection;
    entt::scoped_connection m_notifyRespawnConnection;
    entt::scoped_connection m_downedStateConnection;
    entt::scoped_connection m_npcPluginsConnection;
    entt::scoped_connection m_gridCellChangeConnection;
    entt::scoped_connection m_cellChangeConnection;
    entt::scoped_connection m_playerDialogueConnection;
    entt::scoped_connection m_playerLevelConnection;
    entt::scoped_connection m_partyJoinedConnection;
    entt::scoped_connection m_partyLeftConnection;
};
