#pragma once

#include <Structs/AuditRecord.h>

struct World;
struct TESQuest;

/**
 * What this game's quests are at, for the sync audit (AuditService sends it): the stage of each party quest a stage was set of this session, the moments stages were set,
 * the scenes of party quests playing, and the quest items the player got this session.
 * What each player brought from their own save never travels, so only what changed since connecting is compared.
 * Every game runs the party's quests itself and only stages travel, so each game's own reading says whether the two have the same quest.
 * The server compares each party member's game with its leader's.
 */
class QuestAudit
{
public:
    /**
     * Keep the world, to read its quests at each report.
     *
     * @param aWorld The client's world.
     */
    explicit QuestAudit(World& aWorld) noexcept;

    /**
     * Add the party quests' stages, the stages set since the last report, the scenes playing, the quest items held,
     * and how many the player holds of each item the server asked about.
     *
     * @param aRecords The report's records.
     * @param aNowTick The server's clock now, for the moments of the stages set.
     * @param acAskedItems The items the server asked about, as packed GameIds.
     */
    void Collect(TiltedPhoques::Vector<AuditRecord>& aRecords, uint64_t aNowTick, const TiltedPhoques::Set<uint64_t>& acAskedItems) noexcept;

    /**
     * Forget this session: the quests a stage was set of, and what the player held when connecting.
     */
    void ForgetSession() noexcept;

    /**
     * Note a quest stage set in this game, when it happens, from any thread; it is judged and sent with the next report.
     *
     * @param aQuestFormId The quest, by form id here.
     * @param aStage The stage.
     */
    static void NoteStageSet(uint32_t aQuestFormId, uint16_t aStage) noexcept;

private:
    /**
     * Tell whether the party shares a quest: of a kind the party syncs, and not one never synced.
     *
     * @param apQuest The quest.
     * @return True when it does.
     */
    static bool IsPartyQuest(TESQuest* apQuest) noexcept;

    /**
     * Tell whether a stage of a quest was set this session.
     *
     * @param aQuestFormId The quest.
     * @return True when one was.
     */
    static bool WasTouched(uint32_t aQuestFormId) noexcept;

    /**
     * Count every item the player holds, by packed GameId.
     *
     * @return The counts.
     */
    TiltedPhoques::Map<uint64_t, int64_t> CountHeld() const noexcept;

    /**
     * Tell how many more of an item the player holds than when connecting.
     *
     * @param acHeld What the player holds now.
     * @param aItem The item.
     * @return How many more; 0 when not more.
     */
    int64_t GotThisSession(const TiltedPhoques::Map<uint64_t, int64_t>& acHeld, uint64_t aItem) const noexcept;

    /**
     * Add one party quest's stage, when it is running or done.
     *
     * @param apQuest The quest.
     * @param aRecords The report's records.
     */
    void AddQuest(TESQuest* apQuest, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add the objectives a party quest shows or has finished, in the journal's terms: which, and how each stands.
     *
     * @param apQuest The quest.
     * @param aRecords The report's records.
     */
    void AddObjectives(TESQuest* apQuest, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add each scene of a running party quest that plays here, with its phase.
     *
     * @param apQuest The quest.
     * @param aRecords The report's records.
     */
    void AddScenes(TESQuest* apQuest, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add the stages of party quests set since the last report, each with its moment on the server's clock.
     *
     * @param aRecords The report's records.
     * @param aNowTick The server's clock now.
     */
    void AddStagesSet(TiltedPhoques::Vector<AuditRecord>& aRecords, uint64_t aNowTick) const noexcept;

    /**
     * Add the quest items the player got this session, with how many more of each than when connecting.
     *
     * @param aRecords The report's records.
     * @param acHeld What the player holds now.
     */
    void AddQuestItems(TiltedPhoques::Vector<AuditRecord>& aRecords, const TiltedPhoques::Map<uint64_t, int64_t>& acHeld) const noexcept;

    /**
     * Add how many more the player holds of each item the server asked about than when connecting, in any stack: an item handed over carries no quest mark.
     *
     * @param aRecords The report's records.
     * @param acAskedItems The items asked about, as packed GameIds.
     * @param acHeld What the player holds now.
     */
    void AddAskedItems(TiltedPhoques::Vector<AuditRecord>& aRecords, const TiltedPhoques::Set<uint64_t>& acAskedItems, const TiltedPhoques::Map<uint64_t, int64_t>& acHeld) const noexcept;

    /**
     * Turn a form id into the GameId the server knows it by, packed.
     *
     * @param aFormId The form id here.
     * @param aPacked Set to the packed GameId.
     * @return False when the server cannot know it (a light plugin it was not told of), so the record would not compare.
     */
    bool PackedGameIdOf(uint32_t aFormId, uint64_t& aPacked) const noexcept;

    World& m_world;
    //! What the player held when this session's first report was made, by packed GameId.
    TiltedPhoques::Map<uint64_t, int64_t> m_heldAtStart;
    bool m_hasHeldAtStart{};
};
