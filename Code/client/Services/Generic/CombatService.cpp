#include <Services/CombatService.h>
#include <Services/AuditService.h>
#include <AuditKinds.h>
#include <Audit/ImpactAudit.h>
#include <Helpers/PerfScope.h>
#include <Services/TransportService.h>

#include <Events/UpdateEvent.h>
#include <Events/ProjectileLaunchedEvent.h>
#include <Events/HitEvent.h>

#include <Messages/ProjectileLaunchRequest.h>
#include <Messages/NotifyProjectileLaunch.h>

#include <Systems/ModSystem.h>
#include <World.h>
#include <Utils.h>

#include <Projectiles/Projectile.h>
#include <Forms/TESObjectWEAP.h>
#include <Forms/TESAmmo.h>
#include <Games/ActorExtension.h>
#include <PlayerCharacter.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Services/PvpProjectiles.h>
#include <Services/PartyService.h>

namespace
{
// One line per NPC every 10 s: a flame's hits come four times a second.
void SayFriendlyHitIgnored(Actor* apActor, const uint32_t aAttackerPlayerId) noexcept
{
    static TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> s_saidAt;
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_saidAt.begin(); it != s_saidAt.end();)
        it = cNow - it->second > std::chrono::seconds(60) ? s_saidAt.erase(it) : std::next(it);
    auto& saidAt = s_saidAt[apActor->formID];
    if (saidAt.time_since_epoch().count() && cNow - saidAt < std::chrono::seconds(10))
        return;
    saidAt = cNow;
    spdlog::info("Combat: actor {:X} lets player {}'s hit go, as the game does for a friendly hit ({})", apActor->formID, aAttackerPlayerId,
                 apActor->IsPlayerTeammate() ? "a follower" : "it ignores friendly hits");
}
} // namespace

CombatService::CombatService(World& aWorld, TransportService& aTransport, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CombatService::OnUpdate>(this);
    m_hitConnection = aDispatcher.sink<HitEvent>().connect<&CombatService::OnHitEvent>(this);
    m_localComponentRemoved = m_world.on_destroy<LocalComponent>().connect<&CombatService::OnLocalComponentRemoved>(this);
    m_projectileLaunchedConnection = aDispatcher.sink<ProjectileLaunchedEvent>().connect<&CombatService::OnProjectileLaunchedEvent>(this);
    m_projectileLaunchConnection = aDispatcher.sink<NotifyProjectileLaunch>().connect<&CombatService::OnNotifyProjectileLaunch>(this);
}

bool CombatService::CanFight(Actor* apActor) noexcept
{
    const ActorExtension* pExtension = apActor ? apActor->GetExtension() : nullptr;
    return pExtension && pExtension->IsLocal() && !pExtension->IsPlayer() && !apActor->IsDead() && !apActor->actorState.IsBleedingOut();
}

bool CombatService::SetOnTarget(Actor* apActor, Actor* apTarget) const noexcept
{
    if (!CanFight(apActor) || !apTarget || apTarget == apActor || apTarget->IsDead() || apTarget->IsDisabled() || !apTarget->GetNiNode())
        return false;
    apActor->StartCombatEx(apTarget);
    return true;
}

/**
 * Find whom an NPC this game runs fights, by server id.
 *
 * @param apActor The NPC.
 * @return Its target's server id; 0 for nobody, or for a target without one.
 */
uint32_t CombatService::FightOf(Actor* apActor) const noexcept
{
    if (!CanFight(apActor))
        return 0;
    const Actor* pTarget = apActor->GetCombatTarget();
    if (!pTarget)
        return 0;
    return Utils::FindServerIdByFormId(m_world.view<FormIdComponent>(), pTarget->formID).value_or(0);
}

void CombatService::FightBack(Actor* apActor, const uint32_t aAttackerPlayerId, const float aDeltaHealth) const noexcept
{
    // An NPC's combat runs on its owner, so a hit from another player must put that player into it.
    // Otherwise an NPC hostile to one player ignores the other, however hard they hit it.
    if (!apActor || !aAttackerPlayerId)
        return;

    // Damage only. The client adds the delta, so a hit is negative; a heal or a buff must never start a fight.
    if (aDeltaHealth >= 0.f)
        return;

    if (!CanFight(apActor))
        return;

    // The game's own rule for a friendly hit, which never runs here: the hit arrives as a health message.
    // A party is one side, so a member's hit is a friend's for an NPC that is no enemy of this game's player.
    // A follower, and an NPC told to ignore friendly hits (a quest's companion, a siege's own soldiers), let it go.
    // The flag alone is not enough: a siege sets it on both sides, and the game applies it to friends only.
    const auto& cMembers = m_world.GetPartyService().GetPartyMembers();
    const bool cPartyMember = std::find(cMembers.begin(), cMembers.end(), aAttackerPlayerId) != cMembers.end();
    if (cPartyMember && (apActor->IsPlayerTeammate() || (apActor->GetIgnoreFriendlyHit() && !apActor->IsHostileToActor(PlayerCharacter::Get()))))
    {
        SayFriendlyHitIgnored(apActor, aAttackerPlayerId);
        return;
    }

    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    const auto cAttackerEntity = Utils::FindById<PlayerComponent>(view, aAttackerPlayerId);
    if (!cAttackerEntity)
        return;

    Actor* pAttacker = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(*cAttackerEntity).Id));
    if (!pAttacker || pAttacker == apActor)
        return;

    // A flurry of arrows would otherwise restart combat every frame.
    static TiltedPhoques::Map<uint32_t, std::chrono::steady_clock::time_point> s_startedAt;
    const auto now = std::chrono::steady_clock::now();
    for (auto entry = s_startedAt.begin(); entry != s_startedAt.end();)
        entry = now - entry->second > std::chrono::seconds(30) ? s_startedAt.erase(entry) : std::next(entry);

    auto& startedAt = s_startedAt[apActor->formID];
    if (startedAt.time_since_epoch().count() && now - startedAt < std::chrono::seconds(3))
        return;
    startedAt = now;

    if (!SetOnTarget(apActor, pAttacker))
        return;
    spdlog::info("Combat: actor {:X} now also fights player {} (copy {:X}), which hit it for {:.0f}", apActor->formID, aAttackerPlayerId, pAttacker->formID, -aDeltaHealth);
}

// A character gained while its last owner's game had it fighting fights the same one here.
// Left to itself, this game's AI starts it afresh: it puts its weapon away or goes back to its routine.
// The target is found by server id: the local player, another player's character or an NPC.
void CombatService::CarryOnFight(Actor* apActor, const uint32_t aServerId, const uint32_t aTargetServerId) const noexcept
{
    if (!aTargetServerId || !CanFight(apActor))
        return;

    const auto cTargetEntity = Utils::FindEntityByServerId(aTargetServerId);
    const auto* pTargetForm = cTargetEntity ? m_world.try_get<FormIdComponent>(*cTargetEntity) : nullptr;
    Actor* pTarget = pTargetForm ? Cast<Actor>(TESForm::GetById(pTargetForm->Id)) : nullptr;
    if (!SetOnTarget(apActor, pTarget))
    {
        spdlog::info("Combat: actor {:X} (server id {:X}) was fighting server character {:X} at its last owner, which is not here to fight; left to this game's AI",
                     apActor->formID, aServerId, aTargetServerId);
        return;
    }

    spdlog::info("Combat: actor {:X} (server id {:X}) fights {:X} (server id {:X}) here, as at its last owner; now in combat: {}", apActor->formID, aServerId, pTarget->formID,
                 aTargetServerId, apActor->IsInCombat());
}

void CombatService::OnUpdate(const UpdateEvent& acEvent) const noexcept
{
    PerfScope perfScope("CombatService::OnUpdate");

    RunTargetUpdates(static_cast<float>(acEvent.Delta));
}

void CombatService::OnLocalComponentRemoved(entt::registry& aRegistry, entt::entity aEntity) const noexcept
{
    m_world.remove<CombatComponent>(aEntity);
}

/**
 * Send a projectile this game's own shooter launched, so the other games launch it from its copy, and tell the sync audit.
 *
 * @param acEvent The launch, as this game made it.
 */
void CombatService::OnProjectileLaunchedEvent(const ProjectileLaunchedEvent& acEvent) const noexcept
{
    ModSystem& modSystem = m_world.Get().GetModSystem();

    uint32_t shooterFormId = acEvent.ShooterID;
    auto view = m_world.view<FormIdComponent, LocalComponent>();
    const auto cShooterEntity = Utils::FindByFormId(view, shooterFormId);

    if (!cShooterEntity)
        return;

    LocalComponent& localComponent = view.get<LocalComponent>(*cShooterEntity);

    ProjectileLaunchRequest request{};

    request.OriginX = acEvent.Origin.x;
    request.OriginY = acEvent.Origin.y;
    request.OriginZ = acEvent.Origin.z;

    modSystem.GetServerModId(acEvent.ProjectileBaseID, request.ProjectileBaseID);
    modSystem.GetServerModId(acEvent.WeaponID, request.WeaponID);
    modSystem.GetServerModId(acEvent.AmmoID, request.AmmoID);

    request.ShooterID = localComponent.Id;

    request.ZAngle = acEvent.ZAngle;
    request.XAngle = acEvent.XAngle;
    request.YAngle = acEvent.YAngle;

    modSystem.GetServerModId(acEvent.ParentCellID, request.ParentCellID);
    modSystem.GetServerModId(acEvent.SpellID, request.SpellID);

    request.CastingSource = acEvent.CastingSource;

    request.Area = acEvent.Area;
    request.Power = acEvent.Power;
    request.Scale = acEvent.Scale;

    request.AlwaysHit = acEvent.AlwaysHit;
    request.NoDamageOutsideCombat = acEvent.NoDamageOutsideCombat;
    request.AutoAim = acEvent.AutoAim;
    request.DeferInitialization = acEvent.DeferInitialization;
    request.ForceConeOfFire = acEvent.ForceConeOfFire;

    request.UnkBool1 = acEvent.UnkBool1;
    request.UnkBool2 = acEvent.UnkBool2;

    m_transport.Send(request);
    // The sync audit matches it with its replay in each other game.
    FightAudit::NoteProjectile(request.ShooterID, request.ProjectileBaseID, FightAudit::kPlayed);
}

/**
 * Read the point a launch left from.
 *
 * @param acMessage The launch, as the shooter's game sent it.
 * @return The point.
 */
static NiPoint3 OriginOf(const NotifyProjectileLaunch& acMessage) noexcept
{
    NiPoint3 origin{};
    origin.x = acMessage.OriginX;
    origin.y = acMessage.OriginY;
    origin.z = acMessage.OriginZ;
    return origin;
}

/**
 * Launch a projectile another player's game launched, and tell the sync audit what came of it.
 *
 * @param acMessage The launch, as the shooter's game sent it.
 */
void CombatService::OnNotifyProjectileLaunch(const NotifyProjectileLaunch& acMessage) const noexcept
{
    const FightAudit::Outcome cOutcome = LaunchRemoteProjectile(acMessage);
    FightAudit::NoteProjectile(acMessage.ShooterID, acMessage.ProjectileBaseID, cOutcome);
    // These two are named with the projectile, and a paused game shows no shot on purpose; any other shot not shown here is named by its missing impact.
    const bool cNamedWithProjectile = cOutcome == FightAudit::kRefused || cOutcome == FightAudit::kNoSuchFormHere;
    if (cNamedWithProjectile || UI::IsGamePaused())
        ImpactAudit::NoteNotLaunched(acMessage.ShooterID, OriginOf(acMessage));
}

/**
 * Launch a projectile another player's game launched, from its shooter's copy here.
 *
 * @param acMessage The launch, as the shooter's game sent it.
 * @return Launched; refused by the game; its projectile does not exist here; or not shown here (no copy of the shooter, this game paused, its cell not here).
 */
FightAudit::Outcome CombatService::LaunchRemoteProjectile(const NotifyProjectileLaunch& acMessage) const noexcept
{
    ModSystem& modSystem = World::Get().GetModSystem();

    auto remoteView = m_world.view<RemoteComponent, FormIdComponent>();
    const auto cShooterEntity = Utils::FindById<RemoteComponent>(remoteView, acMessage.ShooterID);

    if (!cShooterEntity)
    {
        spdlog::warn("Shooter with remote id {:X} not found.", acMessage.ShooterID);
        return FightAudit::kNotShownHere;
    }

    FormIdComponent formIdComponent = remoteView.get<FormIdComponent>(*cShooterEntity);

    // Not while this game is paused (the journal, the console).
    // A projectile launched into a paused world hangs where it was made, and all of them land at once on unpause.
    if (UI::IsGamePaused())
    {
        static std::chrono::steady_clock::time_point s_nextSaid{};
        if (std::chrono::steady_clock::now() >= s_nextSaid)
        {
            s_nextSaid = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            spdlog::info("Remote projectile from {:X} not launched: this game is paused, and it would land only on unpause", formIdComponent.Id);
        }
        return FightAudit::kNotShownHere;
    }

    Projectile::LaunchData launchData{};

    // Projectile::Launch relies on pParentCell being valid.
    // TODO: it's possible that more of these values must have a value, should probably check for that in the game code.
    const uint32_t cParentCellId = modSystem.GetGameId(acMessage.ParentCellID);
    launchData.pParentCell = Cast<TESObjectCELL>(TESForm::GetById(cParentCellId));

    if (!launchData.pParentCell)
    {
        spdlog::warn("Cannot launch projectile, invalid parent cell: {:X}", cParentCellId);
        return FightAudit::kNotShownHere;
    }

    // A projectile needs its shooter: the copy may be gone from this game (unloaded, being replaced) while its id is still known.
    launchData.pShooter = Cast<TESObjectREFR>(TESForm::GetById(formIdComponent.Id));
    if (!launchData.pShooter)
    {
        spdlog::debug("Remote projectile not launched: shooter {:X} is not loaded here", formIdComponent.Id);
        return FightAudit::kNotShownHere;
    }

    launchData.Origin = OriginOf(acMessage);

    const uint32_t cProjectileBaseId = modSystem.GetGameId(acMessage.ProjectileBaseID);
    launchData.pProjectileBase = TESForm::GetById(cProjectileBaseId);

    // A form a mod made at run time has an id only its own game knows (mod id FFFFFFFF), and a mod this game lacks resolves to nothing.
    // The game refuses a launch without a projectile.
    if (!launchData.pProjectileBase)
    {
        static std::chrono::steady_clock::time_point s_nextSaid{};
        if (std::chrono::steady_clock::now() >= s_nextSaid)
        {
            s_nextSaid = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            spdlog::info("Remote projectile from {:X} not launched: its projectile {:X}:{:X} of spell {:X}:{:X} does not exist here", formIdComponent.Id,
                         acMessage.ProjectileBaseID.ModId, acMessage.ProjectileBaseID.BaseId, acMessage.SpellID.ModId, acMessage.SpellID.BaseId);
        }
        return FightAudit::kNoSuchFormHere;
    }

    const uint32_t cFromWeaponId = modSystem.GetGameId(acMessage.WeaponID);
    launchData.pFromWeapon = Cast<TESObjectWEAP>(TESForm::GetById(cFromWeaponId));

    const uint32_t cFromAmmoId = modSystem.GetGameId(acMessage.AmmoID);
    launchData.pFromAmmo = Cast<TESAmmo>(TESForm::GetById(cFromAmmoId));

    launchData.fZAngle = acMessage.ZAngle;
    launchData.fXAngle = acMessage.XAngle;
    launchData.fYAngle = acMessage.YAngle;

    const uint32_t cSpellId = modSystem.GetGameId(acMessage.SpellID);
    launchData.pSpell = Cast<MagicItem>(TESForm::GetById(cSpellId));

    launchData.eCastingSource = (MagicSystem::CastingSource)acMessage.CastingSource;

    launchData.iArea = acMessage.Area;
    launchData.fPower = acMessage.Power;
    launchData.fScale = acMessage.Scale;

    launchData.bAlwaysHit = acMessage.AlwaysHit;
    launchData.bNoDamageOutsideCombat = acMessage.NoDamageOutsideCombat;
    launchData.bAutoAim = acMessage.AutoAim;

    launchData.bForceConeOfFire = acMessage.ForceConeOfFire;

    // always use origin, or it'll recalculate it and it desyncs
    launchData.bUseOrigin = true;

    launchData.bUnkBool1 = acMessage.UnkBool1;
    launchData.bUnkBool2 = acMessage.UnkBool2;

    BSPointerHandle<Projectile> result;

    Projectile::Launch(&result, launchData);

    // Its first impact here is compared with the shooter's game's, the shot known by the point the shooter's game sent.
    if (TESObjectREFR* pProjectile = result.handle.iBits != 0 ? TESObjectREFR::GetByHandle(result.handle.iBits) : nullptr)
        ImpactAudit::NoteLaunched(pProjectile, pProjectile->baseForm, formIdComponent.Id, NiPoint3(glm::vec3(acMessage.OriginX, acMessage.OriginY, acMessage.OriginZ)), false);

    // Another player's arrow: its hit or miss here decides the hit their game reports on this player (the defender's own copy).
    // A spell's hit is their game's alone: it is what the caster's game saw that counts, so a sword blow after it is not the spell.
    if (result.handle.iBits != 0 && acMessage.SpellID.BaseId == 0 && m_world.all_of<PlayerComponent>(*cShooterEntity))
        PvpProjectiles::NoteLaunched(formIdComponent.Id);

    // Pairs with the sender's "Projectile launch" line: what this side actually launched for a remote shooter.
    spdlog::info("Remote projectile launched: shooter {:X}, base {:X}, weapon {:X}, ammo {:X}, spell {:X}, handle {}", formIdComponent.Id, cProjectileBaseId, cFromWeaponId, cFromAmmoId,
                 cSpellId, result.handle.iBits != 0);
    return result.handle.iBits != 0 ? FightAudit::kPlayed : FightAudit::kRefused;
}

/**
 * Tell the sync audit that this game saw one actor hit another: at most once each half second for one pair, as a beam hits every frame.
 * Only a blow is told: the touch of another player's spell happens in this game alone, and the game that decides it has nothing to match it with.
 *
 * @param acEvent The hit.
 */
void CombatService::OnHitEvent(const HitEvent& acEvent) const noexcept
{
    static TiltedPhoques::Map<uint64_t, std::chrono::steady_clock::time_point> s_lastNoted;
    const auto cNow = std::chrono::steady_clock::now();
    const uint64_t cPair = static_cast<uint64_t>(acEvent.HitterId) << 32 | acEvent.HitteeId;
    if (auto& lastNoted = s_lastNoted[cPair]; acEvent.IsBlow && cNow - lastNoted >= std::chrono::milliseconds(500))
    {
        lastNoted = cNow;
        AuditService::NoteFormEvent(AuditKinds::kHit, acEvent.HitteeId, acEvent.HitterId, true, 0, {});
    }
    if (s_lastNoted.size() > 4096)
        s_lastNoted.clear();

#if 0
    if (!m_transport.IsConnected())
        return;

    // The targeting system does not apply to players, and only local actors should be considered.
    auto* pHittee = Cast<Actor>(TESForm::GetById(acEvent.HitteeId));
    if (!pHittee || pHittee->GetExtension()->IsPlayer() || pHittee->GetExtension()->IsRemote())
        return;

    // NPCs should not affect targeting.
    auto* pHitter = Cast<Actor>(TESForm::GetById(acEvent.HitterId));
    if (!pHitter || !pHitter->GetExtension()->IsPlayer())
        return;

    // If the target is not in combat, don't start combat, let the game take care of that first.
    if (!pHittee->IsInCombat())
        return;

    auto view = m_world.view<FormIdComponent, LocalComponent>(entt::exclude<ObjectComponent>);

    const auto cHitteeEntity = Utils::FindByFormId(view, acEvent.HitteeId);

    if (!cHitteeEntity)
    {
        spdlog::warn(__FUNCTION__ ": hittee form id component not found, form id: {:X}", acEvent.HitterId);
        return;
    }

    if (m_world.any_of<CombatComponent>(*cHitteeEntity))
        return;

    m_world.emplace_or_replace<CombatComponent>(*cHitteeEntity, acEvent.HitterId);

    pHittee->SetCombatTargetEx(pHitter);
#endif
}

void CombatService::RunTargetUpdates(const float acDelta) const noexcept
{
#if 0
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 200ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    const auto view = m_world.view<FormIdComponent, CombatComponent>();

    Vector<entt::entity> toRemove{};

    for (const auto entity : view)
    {
        auto& combatComponent = view.get<CombatComponent>(entity);
        combatComponent.Timer = combatComponent.Timer - acDelta;

        if (combatComponent.Timer <= 0.f)
        {
            toRemove.push_back(entity);
            continue;
        }

        auto* pTarget = Cast<Actor>(TESForm::GetById(combatComponent.TargetFormId));
        if (!pTarget)
        {
            spdlog::warn(__FUNCTION__ ": combat target not found, form id {:X}", combatComponent.TargetFormId);
            toRemove.push_back(entity);
            continue;
        }

        const auto& formIdComponent = view.get<FormIdComponent>(entity);
        auto* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
        {
            spdlog::error(__FUNCTION__ ": actor not found, form id {:X}", formIdComponent.Id);
            toRemove.push_back(entity);
            continue;
        }
    }

    for (const auto entity : toRemove)
        m_world.remove<CombatComponent>(entity);
#endif
}
