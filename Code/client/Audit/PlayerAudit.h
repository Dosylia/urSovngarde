#pragma once

#include <Structs/AuditRecord.h>

#include <cstdint>

struct World;
struct Actor;

/**
 * What each player character shows in this game, for the sync audit (AuditService sends it): this game's own player, and the copy of every other.
 * Every reading is the game's own, never a value received from the other player: that it is here at all, what it wears and shows, what it holds and how that sits in its hands, its race and sex, its health, and whether it is up.
 * The server compares each copy with its player's own game at the same report; where a VR player's body is goes as its points (BodyAudit).
 * Used between frames on the main thread only: in a frame the game's jobs change bodies and inventories.
 */
class PlayerAudit
{
public:
    /**
     * Keep the world, to find its players at each report.
     *
     * @param aWorld The client's world.
     */
    explicit PlayerAudit(World& aWorld) noexcept;

    /**
     * Add every player character's records to a report.
     *
     * @param aRecords The report's records.
     */
    void Collect(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

private:
    /**
     * Add one player character's records, when this game shows it: enabled and with its 3D.
     *
     * @param apPlayer The player character, or its copy.
     * @param aServerId Its server id.
     * @param aRecords The report's records.
     */
    void Add(Actor* apPlayer, uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add what a player character has in each hand, whether it is drawn, and whether a hand really shows the right one's weapon.
     *
     * @param apPlayer The player character, or its copy.
     * @param aServerId Its server id.
     * @param aRecords The report's records.
     */
    void AddHeld(Actor* apPlayer, uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add a hand's item to a record: its GameId, or the mark of one made at run time; fists count as nothing.
     *
     * @param apItem The item; null for none.
     * @param aNumbers The record's numbers.
     */
    void AddItem(const struct TESForm* apItem, TiltedPhoques::Vector<int64_t>& aNumbers) const noexcept;

    World& m_world;
};
