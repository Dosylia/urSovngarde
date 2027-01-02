#pragma once

#include <Structs/AuditRecord.h>

#include <optional>
#include <utility>
#include <vector>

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

    /**
     * Add the lists the server asked for in full, as their fingerprints differ from another game's.
     * One of a cell the player is no longer in, or of a container not there, is left out.
     *
     * @param acAsks What the server asked: each a kind and what the list is of.
     * @param aRecords The report's records.
     */
    void AddLists(const TiltedPhoques::Vector<AuditRecord>& acAsks, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

private:
    //! Things by packed GameId and how many, one thing possibly more than once.
    using Counts = std::vector<std::pair<uint64_t, int64_t>>;

    /** The lists of one cell. */
    struct CellThings
    {
        //! The references the leader's scripts switch for the party that are switched off.
        Counts SwitchedOff{};
        //! The items lying there that both games should show.
        Counts Lying{};
    };

    /**
     * Find the cell whose objects are compared: the one the player is in.
     *
     * @return The cell; null while it is not loaded, and for a player home the server keeps apart.
     */
    const TESObjectCELL* AuditedCell() const noexcept;

    /**
     * List what is switched off and what lies in a cell.
     *
     * @param acCell The cell.
     * @return Both lists.
     */
    CellThings ThingsIn(const TESObjectCELL& acCell) const noexcept;

    /**
     * List what a container holds beyond its form's own list, without quest items.
     *
     * @param apContainer The container.
     * @return The items; nothing at all when its contents were never made in this game.
     */
    std::optional<Counts> ContentsOf(const TESObjectREFR* apContainer) const noexcept;

    /**
     * Find a list the server asks for in full.
     *
     * @param acCell The cell the player is in.
     * @param aKind The kind.
     * @param aSubject What the list is of.
     * @return The list; nothing when it is not of this cell.
     */
    std::optional<Counts> ListOf(const TESObjectCELL& acCell, uint16_t aKind, uint64_t aSubject) const noexcept;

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
