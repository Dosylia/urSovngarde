#pragma once

#include <Structs/AuditRecord.h>

struct World;
struct TESObjectREFR;
struct TESObjectCELL;

/**
 * What this game's world is at, for the sync audit (AuditService sends it): the doors, containers and puzzle pieces of the cell its player is in, what is switched off and lying there, and the civil war.
 * A door says whether it is open, a door or container its lock, a container what it holds once its game has its contents.
 * Only what the mod syncs is read: the player's own cell, as the mod assigns its objects, and no player home, stash or quest chest it leaves apart.
 * The server compares each party member's game with its leader's, for the objects both games show.
 */
class WorldAudit
{
public:
    /**
     * Keep the world, to read the server's ids of the objects at each report.
     *
     * @param aWorld The client's world.
     */
    explicit WorldAudit(World& aWorld) noexcept;

    /**
     * Add the doors', containers' and puzzle pieces' states of the player's cell, what is switched off and lying there, and the civil war's holds and objectives.
     *
     * @param aRecords The report's records.
     */
    void Collect(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

private:
    /**
     * Add the doors and containers of the cell the player is in, and what is switched off and lying there.
     *
     * @param aRecords The report's records.
     */
    void AddCellObjects(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Tell whether an object of the player's cell is one the mod syncs, and so one the audit reads.
     *
     * @param apObject The door or container.
     * @param acStashes The stash containers (GetPlayerStashContainers).
     * @return False for a temporary reference (in this game only), one switched off or deleted, and those the mod leaves apart.
     */
    static bool IsAudited(const TESObjectREFR* apObject, const TiltedPhoques::Set<const TESObjectREFR*>& acStashes) noexcept;

    /**
     * Add which of the cell's references the leader's scripts switch for the party are switched off, and the items lying in it.
     *
     * @param acCell The player's cell.
     * @param aRecords The report's records.
     */
    void AddSwitchedOffAndLying(const TESObjectCELL& acCell, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add a door's open state, unless it leads elsewhere or is moving.
     *
     * @param apDoor The door.
     * @param aObject Its GameId, packed.
     * @param aRecords The report's records.
     */
    static void AddDoorOpen(TESObjectREFR* apDoor, uint64_t aObject, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

    /**
     * Add a door's or a container's lock: none counts as unlocked, and an unlocked one has no level.
     *
     * @param apObject The door or container.
     * @param aObject Its GameId, packed.
     * @param aRecords The report's records.
     */
    static void AddLock(const TESObjectREFR* apObject, uint64_t aObject, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

    /**
     * Add what a container holds beyond its form's own list, once its game has its contents; one whose contents were never made is left out.
     * Quest items are left out: each player keeps their own in a shared container on purpose, and the quest items kind compares them.
     *
     * @param apContainer The container.
     * @param aObject Its GameId, packed.
     * @param aRecords The report's records.
     */
    void AddContents(const TESObjectREFR* apContainer, uint64_t aObject, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add how each piece of a puzzle in the player's cell stands, unless it is turning.
     *
     * @param aRecords The report's records.
     */
    void AddPuzzlePieces(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add who holds each hold and the war quest's objectives, while this game's war quest runs.
     *
     * @param aRecords The report's records.
     */
    static void AddWar(TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

    World& m_world;
};
