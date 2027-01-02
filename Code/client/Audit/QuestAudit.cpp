#include <TiltedOnlinePCH.h>

#include <Audit/QuestAudit.h>

#include <AuditKinds.h>
#include <World.h>
#include <Services/QuestService.h>

#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/TESQuest.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>

#include <mutex>

namespace
{
/** A stage set here, waiting for the next report. */
struct StageSet
{
    uint32_t QuestFormId{};
    uint16_t Stage{};
    std::chrono::steady_clock::time_point At{};
};

//! The most stages kept between two reports.
constexpr size_t cMostStagesSet = 256;

std::mutex s_stagesLock;
TiltedPhoques::Vector<StageSet> s_stagesSet;
//! The quests a stage was set of this session, by form id here.
TiltedPhoques::Set<uint32_t> s_touched;
} // namespace

/**
 * Keep the world, to read its quests at each report.
 *
 * @param aWorld The client's world.
 */
QuestAudit::QuestAudit(World& aWorld) noexcept
    : m_world(aWorld)
{
}

/**
 * Add the party quests' stages, the stages set since the last report, the scenes playing, the quest items held,
 * and how many the player holds of each item the server asked about.
 *
 * @param aRecords The report's records.
 * @param aNowTick The server's clock now, for the moments of the stages set.
 * @param acAskedItems The items the server asked about, as packed GameIds.
 */
void QuestAudit::Collect(TiltedPhoques::Vector<AuditRecord>& aRecords, const uint64_t aNowTick, const TiltedPhoques::Set<uint64_t>& acAskedItems) noexcept
{
    for (TESQuest* pQuest : ModManager::Get()->quests)
    {
        if (!pQuest || !IsPartyQuest(pQuest))
            continue;
        if (WasTouched(pQuest->formID))
        {
            AddQuest(pQuest, aRecords);
            AddObjectives(pQuest, aRecords);
        }
        if (pQuest->IsEnabled())
            AddScenes(pQuest, aRecords);
    }
    AddStagesSet(aRecords, aNowTick);
    const TiltedPhoques::Map<uint64_t, int64_t> cHeld = CountHeld();
    if (!m_hasHeldAtStart)
    {
        m_heldAtStart = cHeld;
        m_hasHeldAtStart = true;
    }
    AddQuestItems(aRecords, cHeld);
    AddAskedItems(aRecords, acAskedItems, cHeld);
}

/**
 * Forget this session: the quests a stage was set of, and what the player held when connecting.
 */
void QuestAudit::ForgetSession() noexcept
{
    {
        std::scoped_lock lock(s_stagesLock);
        s_touched.clear();
        s_stagesSet.clear();
    }
    m_heldAtStart.clear();
    m_hasHeldAtStart = false;
}

/**
 * Note a quest stage set in this game, when it happens, from any thread; it is judged and sent with the next report.
 *
 * @param aQuestFormId The quest, by form id here.
 * @param aStage The stage.
 */
void QuestAudit::NoteStageSet(const uint32_t aQuestFormId, const uint16_t aStage) noexcept
{
    // Stage 0 is where a quest starts, which the games do not set as a stage alike.
    if (aStage == 0)
        return;
    std::scoped_lock lock(s_stagesLock);
    s_touched.insert(aQuestFormId);
    if (s_stagesSet.size() < cMostStagesSet)
        s_stagesSet.push_back(StageSet{aQuestFormId, aStage, std::chrono::steady_clock::now()});
}

/**
 * Tell whether a stage of a quest was set this session.
 *
 * @param aQuestFormId The quest.
 * @return True when one was.
 */
bool QuestAudit::WasTouched(const uint32_t aQuestFormId) noexcept
{
    std::scoped_lock lock(s_stagesLock);
    return s_touched.contains(aQuestFormId);
}

/**
 * Count every item the player holds, by packed GameId.
 *
 * @return The counts.
 */
TiltedPhoques::Map<uint64_t, int64_t> QuestAudit::CountHeld() const noexcept
{
    TiltedPhoques::Map<uint64_t, int64_t> held;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const ExtraContainerChanges::Data* pChanges = pPlayer ? pPlayer->GetContainerChanges() : nullptr;
    if (!pChanges || !pChanges->entries)
        return held;
    for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
    {
        uint64_t item = 0;
        if (pEntry && pEntry->form && PackedGameIdOf(pEntry->form->formID, item))
            held[item] += pEntry->count;
    }
    return held;
}

/**
 * Tell how many more of an item the player holds than when connecting.
 *
 * @param acHeld What the player holds now.
 * @param aItem The item.
 * @return How many more; 0 when not more.
 */
int64_t QuestAudit::GotThisSession(const TiltedPhoques::Map<uint64_t, int64_t>& acHeld, const uint64_t aItem) const noexcept
{
    const auto cNow = acHeld.find(aItem);
    const auto cAtStart = m_heldAtStart.find(aItem);
    const int64_t cGot = (cNow != acHeld.end() ? cNow->second : 0) - (cAtStart != m_heldAtStart.end() ? cAtStart->second : 0);
    return std::max<int64_t>(cGot, 0);
}

/**
 * Tell whether the party shares a quest: of a kind the party syncs, and not one never synced.
 *
 * @param apQuest The quest.
 * @return True when it does.
 */
bool QuestAudit::IsPartyQuest(TESQuest* apQuest) noexcept
{
    return !QuestService::IsPlayersOwnKind(apQuest) && !QuestService::IsNonSyncableQuest(apQuest);
}

/**
 * Add one party quest's stage, when it is running or done.
 *
 * @param apQuest The quest.
 * @param aRecords The report's records.
 */
void QuestAudit::AddQuest(TESQuest* apQuest, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    const bool cCompleted = (apQuest->flags & TESQuest::Completed) != 0;
    uint64_t quest = 0;
    if ((!apQuest->IsEnabled() && !cCompleted) || !PackedGameIdOf(apQuest->formID, quest))
        return;
    const bool cFailed = (apQuest->flags & TESQuest::Failed) != 0;
    aRecords.push_back(AuditRecord{AuditKinds::kQuestStage, quest, 0, 0, {apQuest->currentStage, cCompleted ? 1 : 0, cFailed ? 1 : 0}});
}

/**
 * Add the objectives a party quest shows or has finished, in the journal's terms: which, and how each stands.
 *
 * @param apQuest The quest.
 * @param aRecords The report's records.
 */
void QuestAudit::AddObjectives(TESQuest* apQuest, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    constexpr uint8_t cNotShownYet = 0;
    uint64_t quest = 0;
    if (!PackedGameIdOf(apQuest->formID, quest))
        return;
    std::vector<uint64_t> shown;
    for (const TESQuest::Objective* pObjective : apQuest->objectives)
        if (pObjective && pObjective->state != cNotShownYet)
            shown.push_back(static_cast<uint64_t>(pObjective->stageId) << 8 | pObjective->state);
    std::sort(shown.begin(), shown.end());
    aRecords.push_back(AuditRecord{AuditKinds::kQuestObjectives, quest, 0, 0, {static_cast<int64_t>(shown.size()), static_cast<int64_t>(AuditKinds::FingerprintOfList(shown))}});
}

/**
 * Add each scene of a running party quest that plays here, with its phase.
 *
 * @param apQuest The quest.
 * @param aRecords The report's records.
 */
void QuestAudit::AddScenes(TESQuest* apQuest, TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    for (BGSScene* pScene : apQuest->scenes)
    {
        uint64_t scene = 0;
        if (pScene && pScene->isPlaying && PackedGameIdOf(pScene->formID, scene))
            aRecords.push_back(AuditRecord{AuditKinds::kScene, scene, 0, 0, {static_cast<int64_t>(pScene->GetNextPhaseIndex())}});
    }
}

/**
 * Add the stages of party quests set since the last report, each with its moment on the server's clock.
 *
 * @param aRecords The report's records.
 * @param aNowTick The server's clock now.
 */
void QuestAudit::AddStagesSet(TiltedPhoques::Vector<AuditRecord>& aRecords, const uint64_t aNowTick) const noexcept
{
    TiltedPhoques::Vector<StageSet> stages;
    {
        std::scoped_lock lock(s_stagesLock);
        stages.swap(s_stagesSet);
    }
    const auto cNow = std::chrono::steady_clock::now();
    for (const StageSet& acStage : stages)
    {
        // A stage the party never shares is no event the other games could see.
        TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(acStage.QuestFormId));
        uint64_t quest = 0;
        if (!pQuest || !IsPartyQuest(pQuest) || !PackedGameIdOf(acStage.QuestFormId, quest))
            continue;
        const auto cWaitedMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(cNow - acStage.At).count());
        aRecords.push_back(AuditRecord{AuditKinds::kQuestStageSet, quest, acStage.Stage, aNowTick > cWaitedMs ? aNowTick - cWaitedMs : 1, {}});
    }
}

/**
 * Add the quest items the player got this session, with how many more of each than when connecting.
 *
 * @param aRecords The report's records.
 * @param acHeld What the player holds now.
 */
void QuestAudit::AddQuestItems(TiltedPhoques::Vector<AuditRecord>& aRecords, const TiltedPhoques::Map<uint64_t, int64_t>& acHeld) const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const ExtraContainerChanges::Data* pChanges = pPlayer ? pPlayer->GetContainerChanges() : nullptr;
    if (!pChanges || !pChanges->entries)
        return;
    for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
    {
        if (!pEntry || !pEntry->form || !pEntry->dataList)
            continue;
        bool questItem = false;
        for (ExtraDataList* pList : *pEntry->dataList)
            questItem = questItem || (pList && pList->HasQuestObjectAlias());
        uint64_t item = 0;
        if (!questItem || !PackedGameIdOf(pEntry->form->formID, item))
            continue;
        if (const int64_t cGot = GotThisSession(acHeld, item); cGot > 0)
            aRecords.push_back(AuditRecord{AuditKinds::kQuestItem, item, 0, 0, {cGot}});
    }
}

/**
 * Add how many more the player holds of each item the server asked about than when connecting, in any stack: an item handed over carries no quest mark.
 *
 * @param aRecords The report's records.
 * @param acAskedItems The items asked about, as packed GameIds.
 * @param acHeld What the player holds now.
 */
void QuestAudit::AddAskedItems(TiltedPhoques::Vector<AuditRecord>& aRecords, const TiltedPhoques::Set<uint64_t>& acAskedItems, const TiltedPhoques::Map<uint64_t, int64_t>& acHeld) const noexcept
{
    for (const uint64_t cItem : acAskedItems)
        aRecords.push_back(AuditRecord{AuditKinds::kItemHeld, cItem, 0, 0, {GotThisSession(acHeld, cItem)}});
}

/**
 * Turn a form id into the GameId the server knows it by, packed.
 *
 * @param aFormId The form id here.
 * @param aPacked Set to the packed GameId.
 * @return False when the server cannot know it (a light plugin it was not told of), so the record would not compare.
 */
bool QuestAudit::PackedGameIdOf(const uint32_t aFormId, uint64_t& aPacked) const noexcept
{
    uint32_t modId = 0;
    uint32_t baseId = 0;
    if (!m_world.GetModSystem().GetServerModId(aFormId, modId, baseId))
        return false;
    aPacked = AuditKinds::PackGameId(modId, baseId);
    return true;
}
