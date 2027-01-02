#pragma once

#include <Games/Events.h>
#include <Events/EventDispatcher.h>
#include <Events/AddTargetEvent.h>
#include <Messages/AddTargetRequest.h>
#include <Messages/NotifyAddTarget.h>
#include <Messages/NotifyRemoveSpell.h>
#include <spdlog/spdlog.h>
#include <chrono>

struct World;
struct TransportService;
struct Actor;

struct UpdateEvent;
struct SpellCastEvent;
struct InterruptCastEvent;
struct AddTargetEvent;
struct RemoveSpellEvent;

struct NotifySpellCast;
struct NotifyInterruptCast;

/**
 * @brief Handles magic spell casting and magic effects.
 *
 * To the poor sod that thinks of venturing into this part of the code base..
 * Yes, the magic sync code is a mess. It is easily the ugliest part of the codebase.
 * I did not get around to refactoring this before going open source, but it definitely should be.
 * I'm sorry, and good luck.
 *
 * Contact cosideci for more info.
 */
struct MagicService
{
    MagicService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~MagicService() noexcept = default;

    TP_NOCOPYMOVE(MagicService);

    /**
     * @brief Starts revealing remote players for a few seconds
     * @see UpdateRevealOtherPlayersEffect
     */
    void StartRevealingOtherPlayers() noexcept;

  protected:
    /**
     * @brief Checks to apply queued effects on each frame.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    /**
     * @brief Sends local spell cast to the server.
     */
    void OnSpellCastEvent(const SpellCastEvent& acSpellCastEvent) const noexcept;
    /**
     * @brief Casts a spell based on a server message.
     */
    void OnNotifySpellCast(const NotifySpellCast& acMessage) const noexcept;
    /**
     * @brief Sends local interruption of spell cast to the server.
     * Only for a character this game runs and the server knows; the others are left out without a line in the log.
     * @param acEvent Who stopped casting, and from which hand or source.
     */
    void OnInterruptCastEvent(const InterruptCastEvent& acEvent) const noexcept;
    /**
     * @brief Interrupts a spell cast based on a server message.
     */
    void OnNotifyInterruptCast(const NotifyInterruptCast& acMessage) const noexcept;
    /**
     * @brief Sends magic effect and its target to the server.
     */
    void OnAddTargetEvent(const AddTargetEvent& acEvent) noexcept;
    /**
     * @brief Applies a magic effect based on a server message.
     */
    void OnNotifyAddTarget(const NotifyAddTarget& acMessage) noexcept;
    /**
     * @brief Sends a message to remove a spell from a player.
     */
    void OnRemoveSpellEvent(const RemoveSpellEvent& acEvent) noexcept;
    /*
     * @brief Handles removal of a spell
     */
    void OnNotifyRemoveSpell(const NotifyRemoveSpell& acMessage) noexcept;

  private:
    /**
     * Find the copy that cast a spell in another game, by its server id, as an actor loaded in this game.
     * A copy may be gone from this game (unloaded, being replaced) while its id is still known.
     *
     * @param aCasterId The caster's server id, as the message names it.
     * @return The copy, or null when no copy has that id or it is not a loaded actor here (each logged).
     */
    Actor* FindRemoteCaster(uint32_t aCasterId) const noexcept;

    /**
     * Check if a casting source from another game is one this game knows: left hand, right hand, other (powers and shouts) or instant.
     *
     * @param aCastingSource The source as the message carries it.
     * @return True for a source this game can cast from.
     */
    static bool IsKnownCastingSource(int32_t aCastingSource) noexcept;

    /**
     * Retry the magic effects held back because their target or caster was not known yet, such as a beast just summoned.
     * At most every 100 ms: this game's effects are sent once their target and caster have server ids, and other players' effects are applied once their target and caster exist here.
     * Each queue is taken in order and stops at the first effect still waiting; an effect queued too long is dropped.
     */
    void ApplyQueuedEffects() noexcept;

    /**
     * Apply the "reveal players" effect on remote players.
     */
    void UpdateRevealOtherPlayersEffect(bool aForceTrigger = false) noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;
    bool m_revealingOtherPlayers = false;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_spellCastEventConnection;
    entt::scoped_connection m_notifySpellCastConnection;
    entt::scoped_connection m_interruptCastEventConnection;
    entt::scoped_connection m_notifyInterruptCastConnection;
    entt::scoped_connection m_addTargetEventConnection;
    entt::scoped_connection m_notifyAddTargetConnection;
    entt::scoped_connection m_removeSpellEventConnection;
    entt::scoped_connection m_notifyRemoveSpell;

    /*
     * @brief Queued magic effects.
     * @see ApplyQueuedEffects
     * Tracks effects queued for incompletely constructed actors / targets
     * There may be multiple. There may be sequencing between the targets
     * that matters. And, the objects might also be destroyed
     * before application, so they must time out
     */
  public:
    class MagicQueue
    {
      public:
        MagicQueue() = default;
        MagicQueue(const MagicQueue&) = default;
        ~MagicQueue() noexcept = default;

        bool Expired() const noexcept { return std::chrono::steady_clock::now() > m_expiration; }
        static spdlog::level::level_enum m_logLevel; // Initializer at file end, non-const so debugger can change.
        template <typename... Args> static inline void Spdlog(spdlog::format_string_t<Args...> aFmt, Args&&... args)
        {
            spdlog::log(m_logLevel, aFmt, std::forward<Args>(args)...);
        }

      private:
        const std::chrono::steady_clock::duration m_queueLimit{std::chrono::seconds(4)};
        const std::chrono::steady_clock::time_point m_expiration{std::chrono::steady_clock::now() + m_queueLimit};
    };

    class MagicAddTargetEventQueue : public MagicQueue
    {
      public:
        MagicAddTargetEventQueue() = default;
        MagicAddTargetEventQueue(const AddTargetEvent& aTarget) : m_AddTargetEvent(aTarget) {};
        ~MagicAddTargetEventQueue() noexcept = default;
        const AddTargetEvent& Target() const noexcept           { return m_AddTargetEvent; }

      private:
        AddTargetEvent m_AddTargetEvent;
    };

    class MagicNotifyAddTargetQueue : public MagicQueue
    {
      public:
        MagicNotifyAddTargetQueue() = default;
        MagicNotifyAddTargetQueue(const NotifyAddTarget& aTarget) : m_NotifyAddTarget(aTarget) {};
        ~MagicNotifyAddTargetQueue() noexcept = default;
        const NotifyAddTarget& Target() const noexcept            { return m_NotifyAddTarget; }

      private:
        NotifyAddTarget m_NotifyAddTarget;
    };

  private:
    std::queue<MagicAddTargetEventQueue> m_queuedEffects;
    std::queue<MagicNotifyAddTargetQueue> m_queuedRemoteEffects;
};

// Exposed so we can increase log level of just this tricky code, in debugger or a build.
// Non-const has to be initialized outside of class.
spdlog::level::level_enum MagicService::MagicQueue::m_logLevel{spdlog::level::debug};
