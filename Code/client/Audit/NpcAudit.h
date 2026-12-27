#pragma once

#include <Audit/LegSwing.h>
#include <Structs/AuditRecord.h>

#include <vector>

struct World;
struct TESForm;
struct Actor;

/**
 * What each NPC with a server id shows in this game, for the sync audit (AuditService sends it).
 * Every reading is the game's own, never a value received from the owner: its cell, its legs and pelvis (ShownBody), what its hands hold, the horse under it, and whether it is thrown down.
 * The armour it wears is what the game says it wears.
 * Body readings come only from NPCs this game runs fully (near the player), as a far one's graph may not move.
 * The server compares each with the owner's game at the same report.
 * Used between frames on the main thread only: in a frame the game's jobs change bodies and inventories.
 */
class NpcAudit
{
public:
    /**
     * Keep the world, to find its NPCs at each sample and report.
     *
     * @param aWorld The client's world.
     */
    explicit NpcAudit(World& aWorld) noexcept;

    /**
     * A few times a second between reports: sample each NPC's legs, and tell the audit of each NPC that has just died here.
     */
    void Sample() noexcept;

    /**
     * Add every NPC's records to a report, and start new leg windows.
     *
     * @param aRecords The report's records.
     */
    void Collect(TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

    /**
     * Forget every NPC seen: a loading screen or the end of the session takes them away.
     */
    void ForgetAll() noexcept;

private:
    /** An NPC this game shows, with its server id. */
    struct ShownNpc
    {
        Actor* pActor = nullptr;
        uint32_t ServerId{};
        //! This game runs it; otherwise it is a copy.
        bool Own{};
    };

    /**
     * List the NPCs this game shows: those with a server id, enabled and with their 3D, players left out.
     *
     * @return The NPCs.
     */
    std::vector<ShownNpc> ShownNpcs() const noexcept;

    /**
     * Add an NPC's cell and world.
     *
     * @param acNpc The NPC.
     * @param aRecords The report's records.
     */
    void AddCell(const ShownNpc& acNpc, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add what an NPC's body shows: its legs, its pelvis height, what its hands hold, and the horse under it.
     *
     * @param acNpc The NPC.
     * @param acMounts The horses this game shows.
     * @param aRecords The report's records.
     */
    void AddBody(const ShownNpc& acNpc, const std::vector<ShownNpc>& acMounts, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

    /**
     * Add where a dead NPC's body lies, by its drawn pelvis, as its ragdoll and not its reference shows where it is; only for a humanoid.
     *
     * @param acNpc The dead NPC.
     * @param aRecords The report's records.
     */
    void AddLyingBody(const ShownNpc& acNpc, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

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
    static uint32_t MountUnder(float aPelvisX, float aPelvisY, float aPelvisZ, const std::vector<ShownNpc>& acMounts) noexcept;

    /**
     * Tell whether this game runs an NPC fully: with its middle process data, as an actor near the player has.
     * A far one's graph may not move, so its body is not read.
     *
     * @param apActor The NPC.
     * @return True when it does.
     */
    static bool IsFullyRun(Actor* apActor) noexcept;

    /**
     * Add the armour an NPC wears: how many pieces, a fingerprint of which, and as many of the pieces as a record holds, so one that differs is named.
     *
     * @param acNpc The NPC.
     * @param acWorn The pieces it wears (WornArmour).
     * @param aRecords The report's records.
     */
    void AddWorn(const ShownNpc& acNpc, const std::vector<const TESForm*>& acWorn, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add which of the pieces an NPC wears its body really shows: the slots where one has its model attached, and a fingerprint of them.
     * What it wears can be right with no model on the body, and it then stands there naked.
     * Bare skin and hair fill slots too and are left out, as is the shield, which is told with what it holds.
     *
     * @param acNpc The NPC.
     * @param acWorn The pieces it wears (WornArmour).
     * @param aRecords The report's records.
     */
    void AddDressed(const ShownNpc& acNpc, const std::vector<const TESForm*>& acWorn, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    World& m_world;
    //! Each NPC's legs over the current window, by server id.
    TiltedPhoques::Map<uint32_t, LegSwing> m_legs;
    /** Whether an NPC was dead when last sampled, and when that was. */
    struct LifeSeen
    {
        bool Dead{};
        std::chrono::steady_clock::time_point At{};
    };

    //! Each NPC's life at its last sample, by server id, so its death is told once, when it happens here; kept a while for one briefly not shown.
    TiltedPhoques::Map<uint32_t, LifeSeen> m_lives;
};
