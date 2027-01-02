#include <TiltedOnlinePCH.h>

#include <Audit/NpcAudit.h>
#include <Audit/ShownBody.h>
#include <Audit/ShownGear.h>
#include <Audit/ShownLook.h>
#include <Audit/GameIdNumbers.h>
#include <Services/AuditService.h>

#include <AuditKinds.h>
#include <World.h>
#include <Games/ActorExtension.h>

#include <AI/AIProcess.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>

#include <algorithm>

namespace
{
//! A legs window with fewer samples than this says nothing: a body just loaded or a game that hitched.
constexpr uint32_t cFewestLegSamples = 4;
//! A horse whose position is this close to a rider's pelvis, across the ground, is under it.
constexpr float cMountReach = 80.f;
//! A seated rider's pelvis sits this high over its horse's position: higher than anyone standing beside it, lower than someone standing on the saddle.
constexpr float cSaddleLowest = 95.f;
constexpr float cSaddleHighest = 190.f;
//! An NPC not shown for this long is forgotten: it unloaded or left.
constexpr auto cForgetLifeAfter = std::chrono::seconds(10);
//! An NPC shown this long with no server id is one no other game will show: an answer takes a second, and one a script switched on waits up to some seconds for the leader's game.
constexpr auto cUnsharedAfter = std::chrono::seconds(20);
} // namespace

/**
 * Keep the world, to find its NPCs at each sample and report.
 *
 * @param aWorld The client's world.
 */
NpcAudit::NpcAudit(World& aWorld) noexcept
    : m_world(aWorld)
{
}

/**
 * A few times a second between reports: sample each NPC's legs, and tell the audit of each NPC that has just died here.
 */
void NpcAudit::Sample() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (const ShownNpc& acNpc : ShownNpcs())
    {
        const bool cDead = acNpc.pActor->IsDead();
        // Only a death seen happening: one already dead when it came is no moment of this game's.
        LifeSeen& life = m_lives[acNpc.ServerId];
        if (cDead && life.At != std::chrono::steady_clock::time_point{} && !life.Dead)
            AuditService::NoteEvent(AuditKinds::kDeath, acNpc.ServerId, 0, {});
        life = LifeSeen{cDead, cNow};
        ShownBody::Reading reading;
        if (!cDead && IsFullyRun(acNpc.pActor) && ShownBody::Read(acNpc.pActor, reading))
            m_legs[acNpc.ServerId].Add(reading.FootX, reading.FootY);
    }
    // One not shown for a moment, its 3D rebuilt or its copy replaced, keeps its life a while.
    for (auto it = m_lives.begin(); it != m_lives.end();)
        it = cNow - it->second.At > cForgetLifeAfter ? m_lives.erase(it) : std::next(it);
}

/**
 * Add every NPC's records to a report, and start new leg windows.
 *
 * @param aRecords The report's records.
 */
void NpcAudit::Collect(TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    const std::vector<ShownNpc> cNpcs = ShownNpcs();
    std::vector<ShownNpc> mounts;
    std::copy_if(cNpcs.begin(), cNpcs.end(), std::back_inserter(mounts), [](const ShownNpc& acNpc) { return acNpc.pActor->IsMount(); });

    for (const ShownNpc& acNpc : cNpcs)
    {
        AddCell(acNpc, aRecords);
        ShownLook::AddNpc(m_world.GetModSystem(), acNpc.pActor, acNpc.ServerId, aRecords);
        ShownGear::AddWornAndShown(m_world.GetModSystem(), acNpc.pActor, acNpc.ServerId, AuditKinds::kNpcWorn, AuditKinds::kNpcDressed, aRecords);
        // The dead neither walk, sit, ride nor hold: a body keeps only what it wears and where it lies.
        if (acNpc.pActor->IsDead())
        {
            AddLyingBody(acNpc, aRecords);
            continue;
        }
        AddBody(acNpc, mounts, aRecords);
        aRecords.push_back(AuditRecord{AuditKinds::kNpcKnock, acNpc.ServerId, 0, 0, {static_cast<int64_t>(acNpc.pActor->actorState.KnockState())}});
    }
    AddUnshared(aRecords);
    m_legs.clear();
    ShownBody::ForgetUnread();
}

/**
 * Add each NPC this game has shown a while and no other game can know: it has no server id. Each is told once.
 *
 * @param aRecords The report's records.
 */
void NpcAudit::AddUnshared(TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    TiltedPhoques::Map<uint32_t, Unshared> still;
    const auto view = m_world.view<FormIdComponent>(entt::exclude<LocalComponent, RemoteComponent>);
    for (const auto cEntity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(cEntity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (!pExtension || pExtension->IsPlayer() || pActor->IsDisabled() || !pActor->GetNiNode() || !pActor->baseForm)
            continue;
        const auto cBefore = m_unshared.find(cFormId);
        Unshared seen = cBefore != m_unshared.end() ? cBefore->second : Unshared{cNow, false};
        if (!seen.Told && cNow - seen.Since >= cUnsharedAfter)
        {
            AuditRecord record{AuditKinds::kNpcUnshared, cFormId, 0, 0, {}};
            if (!AddGameIdNumbers(m_world.GetModSystem(), pActor->baseForm->formID, record.Numbers))
                record.Numbers = {AuditKinds::kMadeAtRunTime, AuditKinds::kMadeAtRunTime};
            aRecords.push_back(std::move(record));
            seen.Told = true;
        }
        still[cFormId] = seen;
    }
    m_unshared = std::move(still);
}

/**
 * Forget every NPC seen: a loading screen or the end of the session takes them away.
 */
void NpcAudit::ForgetAll() noexcept
{
    m_legs.clear();
    m_lives.clear();
    m_unshared.clear();
    ShownBody::ForgetAll();
}

/**
 * List the NPCs this game shows: those with a server id, enabled and with their 3D, players left out.
 *
 * @return The NPCs.
 */
std::vector<NpcAudit::ShownNpc> NpcAudit::ShownNpcs() const noexcept
{
    std::vector<ShownNpc> npcs;
    const auto add = [this, &npcs](const entt::entity aEntity, const uint32_t aServerId, const bool aOwn)
    {
        const auto* pFormId = m_world.try_get<FormIdComponent>(aEntity);
        Actor* pActor = pFormId ? Cast<Actor>(TESForm::GetById(pFormId->Id)) : nullptr;
        const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (pExtension && !pExtension->IsPlayer() && !pActor->IsDisabled() && pActor->GetNiNode())
            npcs.push_back(ShownNpc{pActor, aServerId, aOwn});
    };
    const auto localView = m_world.view<LocalComponent>();
    for (const auto cEntity : localView)
        add(cEntity, localView.get<LocalComponent>(cEntity).Id, true);
    const auto remoteView = m_world.view<RemoteComponent>();
    for (const auto cEntity : remoteView)
        add(cEntity, remoteView.get<RemoteComponent>(cEntity).Id, false);
    return npcs;
}

/**
 * Add an NPC's cell and world.
 *
 * @param acNpc The NPC.
 * @param aRecords The report's records.
 */
void NpcAudit::AddCell(const ShownNpc& acNpc, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    const TESObjectCELL* pCell = acNpc.pActor->GetParentCellEx();
    if (!pCell)
        return;
    const TESWorldSpace* pWorld = acNpc.pActor->GetWorldSpace();
    AuditRecord record{AuditKinds::kNpcCell, acNpc.ServerId, 0, 0, {}};
    if (AddGameIdNumbers(m_world.GetModSystem(), pCell->formID, record.Numbers) && AddGameIdNumbers(m_world.GetModSystem(), pWorld ? pWorld->formID : 0, record.Numbers))
        aRecords.push_back(std::move(record));
}

/**
 * Add what an NPC's body shows: its legs, its pelvis height, what its hands hold, and the horse under it.
 *
 * @param acNpc The NPC.
 * @param acMounts The horses this game shows.
 * @param aRecords The report's records.
 */
void NpcAudit::AddBody(const ShownNpc& acNpc, const std::vector<ShownNpc>& acMounts, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    ShownBody::Reading reading;
    if (!IsFullyRun(acNpc.pActor) || !ShownBody::Read(acNpc.pActor, reading))
        return;

    const auto cLegs = m_legs.find(acNpc.ServerId);
    if (cLegs != m_legs.end() && cLegs->second.Samples() >= cFewestLegSamples)
        aRecords.push_back(AuditRecord{AuditKinds::kNpcLegs, acNpc.ServerId, 0, 0, {std::lround(cLegs->second.Span()), cLegs->second.Samples()}});
    aRecords.push_back(AuditRecord{AuditKinds::kNpcPosture, acNpc.ServerId, 0, 0, {std::lround(reading.PelvisAboveFoot)}});
    aRecords.push_back(AuditRecord{AuditKinds::kNpcMount, acNpc.ServerId, 0, 0, {MountUnder(reading.Pelvis.x, reading.Pelvis.y, reading.Pelvis.z, acMounts)}});

    AuditRecord held{AuditKinds::kNpcHeld, acNpc.ServerId, 0, 0, {}};
    const TESForm* pRight = acNpc.pActor->GetEquippedWeapon(1);
    if (!AddGameIdNumbers(m_world.GetModSystem(), pRight ? pRight->formID : 0, held.Numbers))
        held.Numbers = {AuditKinds::kMadeAtRunTime, AuditKinds::kMadeAtRunTime};
    held.Numbers.push_back(reading.RightHandHolds ? 1 : 0);
    held.Numbers.push_back(reading.WeaponInSheath ? 1 : 0);
    held.Numbers.push_back(reading.LeftHandHolds ? 1 : 0);
    aRecords.push_back(std::move(held));

    AuditRecord shown{AuditKinds::kNpcWeaponShown, acNpc.ServerId, 0, 0, {}};
    if (!AddGameIdNumbers(m_world.GetModSystem(), ShownGear::WeaponShownOn(acNpc.pActor), shown.Numbers))
        shown.Numbers = {AuditKinds::kMadeAtRunTime, AuditKinds::kMadeAtRunTime};
    aRecords.push_back(std::move(shown));
}

/**
 * Add where a dead NPC's body lies, by its drawn pelvis, as its ragdoll and not its reference shows where it is; only for a humanoid.
 *
 * @param acNpc The dead NPC.
 * @param aRecords The report's records.
 */
void NpcAudit::AddLyingBody(const ShownNpc& acNpc, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    ShownBody::Reading reading;
    if (!ShownBody::Read(acNpc.pActor, reading))
        return;
    aRecords.push_back(AuditRecord{AuditKinds::kNpcBody, acNpc.ServerId, 0, 0, {std::lround(reading.Pelvis.x), std::lround(reading.Pelvis.y), std::lround(reading.Pelvis.z)}});
}

/**
 * Find the horse an NPC sits on: a horse right below its pelvis, at a rider's height over it.
 * A rider standing on the saddle is too high, so it reads as on no horse.
 *
 * @param aPelvisX Where its pelvis is, east.
 * @param aPelvisY North.
 * @param aPelvisZ Up.
 * @param acMounts The horses this game shows.
 * @return The horse's server id; 0 for none.
 */
uint32_t NpcAudit::MountUnder(const float aPelvisX, const float aPelvisY, const float aPelvisZ, const std::vector<ShownNpc>& acMounts) noexcept
{
    uint32_t under = 0;
    float nearest = cMountReach;
    for (const ShownNpc& acMount : acMounts)
    {
        const auto& cAt = acMount.pActor->position;
        const float cAcross = std::hypot(cAt.x - aPelvisX, cAt.y - aPelvisY);
        const float cAbove = aPelvisZ - cAt.z;
        if (cAcross < nearest && cAbove >= cSaddleLowest && cAbove <= cSaddleHighest)
        {
            nearest = cAcross;
            under = acMount.ServerId;
        }
    }
    return under;
}

/**
 * Tell whether this game runs an NPC fully: with its middle process data, as an actor near the player has.
 * A far one's graph may not move, so its body is not read.
 *
 * @param apActor The NPC.
 * @return True when it does.
 */
bool NpcAudit::IsFullyRun(Actor* apActor) noexcept
{
    return apActor->currentProcess && apActor->currentProcess->middleProcess;
}
