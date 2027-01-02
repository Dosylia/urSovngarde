#pragma once

#include <Audit/FightAudit.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct ProjectileLaunchedEvent;
struct NotifyProjectileLaunch;
struct HitEvent;
struct Actor;

/**
 * @brief Responsible for projectiles, combat agro, etc.
 */
struct CombatService
{
    CombatService(World& aWorld, TransportService& aTransport, entt::dispatcher& aDispatcher);
    ~CombatService() noexcept = default;

    TP_NOCOPYMOVE(CombatService);

    //! A living NPC this game runs, which is not bleeding out: only the owner runs an NPC's AI, and players are never made to fight.
    static bool CanFight(Actor* apActor) noexcept;
    //! Sets an NPC that can fight on a target alive and drawn here; one already fighting is turned to it, never stopped first.
    bool SetOnTarget(Actor* apActor, Actor* apTarget) const noexcept;
    /**
     * Find whom an NPC this game runs fights, by server id.
     *
     * @param apActor The NPC.
     * @return Its target's server id; 0 for nobody, or for a target without one.
     */
    uint32_t FightOf(Actor* apActor) const noexcept;
    //! An NPC hit by another player fights that player too.
    void FightBack(Actor* apActor, uint32_t aAttackerPlayerId, float aDeltaHealth) const noexcept;
    //! A character gained while its last owner's game had it fighting fights the same one here.
    void CarryOnFight(Actor* apActor, uint32_t aServerId, uint32_t aTargetServerId) const noexcept;

protected:
    void OnUpdate(const UpdateEvent& acEvent) const noexcept;
    void OnLocalComponentRemoved(entt::registry& aRegistry, entt::entity aEntity) const noexcept;
    /**
     * Send a projectile this game's own shooter launched, so the other games launch it from its copy, and tell the sync audit.
     *
     * @param acEvent The launch, as this game made it.
     */
    void OnProjectileLaunchedEvent(const ProjectileLaunchedEvent& acEvent) const noexcept;

    /**
     * Launch a projectile another player's game launched, and tell the sync audit what came of it.
     *
     * @param acMessage The launch, as the shooter's game sent it.
     */
    void OnNotifyProjectileLaunch(const NotifyProjectileLaunch& acMessage) const noexcept;

    /**
     * Launch a projectile another player's game launched, from its shooter's copy here.
     *
     * @param acMessage The launch, as the shooter's game sent it.
     * @return Launched; refused by the game; or not shown here (no copy of the shooter, this game paused, its projectile or cell not here).
     */
    FightAudit::Outcome LaunchRemoteProjectile(const NotifyProjectileLaunch& acMessage) const noexcept;

    /**
     * Tell the sync audit that this game saw one actor hit another: at most once each half second for one pair, as a beam hits every frame.
     * Only a blow is told: the touch of another player's spell happens in this game alone, and the game that decides it has nothing to match it with.
     *
     * @param acEvent The hit.
     */
    void OnHitEvent(const HitEvent& acEvent) const noexcept;

    void RunTargetUpdates(const float acDelta) const noexcept;

private:
    World& m_world;
    TransportService& m_transport;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_localComponentRemoved;
    entt::scoped_connection m_projectileLaunchedConnection;
    entt::scoped_connection m_projectileLaunchConnection;
    entt::scoped_connection m_hitConnection;
};
