#include <TiltedOnlinePCH.h>

#include <Copies/QuestTwins.h>
#include <Copies/QuestTwinRule.h>
#include <Copies/CopyRegistry.h>

#include <World.h>
#include <Utils.h>
#include <Actor.h>
#include <Forms/TESQuest.h>
#include <ExtraData/ExtraAliasInstanceArray.h>
#include <Services/PartyService.h>
#include <Services/QuestService.h>
#include <Messages/CharacterSpawnRequest.h>

namespace
{
// A character the server sent with the quest alias that created it in its maker's game, by server id.
struct Noted
{
    QuestAliasKey Key{};
    uint32_t MadeBy{};
    std::chrono::steady_clock::time_point LastSeen{};
};
TiltedPhoques::Map<uint32_t, Noted> s_noted;

// This game's own actors hidden behind another game's: own form id -> the other actor's server id.
TiltedPhoques::Map<uint32_t, uint32_t> s_hidden;

// A noted character that has no entity here for this long is forgotten: it went out of range, or its spawn was never made.
constexpr auto cForgetUnseenAfter = std::chrono::seconds(60);

// An alias that may have created the actor, read under the alias array's lock and checked after it.
struct Candidate
{
    TESQuest* pQuest{};
    uint32_t AliasId{};
};

/**
 * Read the aliases holding a reference that were filled by "create a reference", of synced quests.
 * Read under the array's own lock, which the game's scripts take as they fill or clear an alias.
 *
 * @param acAliases The reference's alias array.
 * @return The aliases, in the array's order.
 */
TiltedPhoques::Vector<Candidate> ReadCreatingAliases(const ExtraAliasInstanceArray& acAliases) noexcept
{
    TiltedPhoques::Vector<Candidate> candidates;
    acAliases.lock.LockForRead();
    for (uint32_t i = 0; i < acAliases.aliases.length; ++i)
    {
        const QuestAliasInstance* pInstance = acAliases.aliases[i];
        if (!pInstance || !pInstance->pQuest || !pInstance->pAlias)
            continue;
        const QuestAliasDefinition& acAlias = *pInstance->pAlias;
        if (acAlias.pOwningQuest == pInstance->pQuest && acAlias.fillType == QuestAliasDefinition::kCreated)
            candidates.push_back(Candidate{pInstance->pQuest, acAlias.aliasId});
    }
    acAliases.lock.UnlockForRead();
    return candidates;
}

/**
 * Find the form id this game shows a server character with, run here or by another game.
 *
 * @param aWorld The world.
 * @param aServerId The character's server id.
 * @return Its form id, or 0 when this game has no actor for it.
 */
uint32_t FormIdOfCharacter(World& aWorld, const uint32_t aServerId) noexcept
{
    const auto remoteView = aWorld.view<RemoteComponent, FormIdComponent>();
    if (const auto cEntity = Utils::FindById<RemoteComponent>(remoteView, aServerId))
        return remoteView.get<FormIdComponent>(*cEntity).Id;
    const auto localView = aWorld.view<LocalComponent, FormIdComponent>();
    if (const auto cEntity = Utils::FindById<LocalComponent>(localView, aServerId))
        return localView.get<FormIdComponent>(*cEntity).Id;
    return 0;
}

/**
 * Find this game's own actor that the quest created for that alias, if it still stands apart from the twin.
 * A copy of ours, a ghost already, or the twin itself (this game runs it now) is none.
 *
 * @param aWorld The world, for the game's ids.
 * @param acKey The quest alias.
 * @param aTwinFormId The form id this game shows the other game's actor with.
 * @return The actor's form id, or 0.
 */
uint32_t OwnActorOfAlias(World& aWorld, const QuestAliasKey& acKey, const uint32_t aTwinFormId) noexcept
{
    TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acKey.QuestId)));
    if (!pQuest)
        return 0;
    const Actor* pOwn = Cast<Actor>(pQuest->GetAliasedRef(acKey.AliasId));
    if (!pOwn || !pOwn->IsTemporary() || pOwn->formID == aTwinFormId)
        return 0;
    if (CopyRegistry::IsOwnCopy(pOwn->formID) || CopyRegistry::IsGhost(pOwn->formID))
        return 0;
    return pOwn->formID;
}

/**
 * The rule's view of an actor made by that player, from this game's party.
 *
 * @param aWorld The world, for the party.
 * @param aMadeBy The player whose game made the other actor (0: unknown).
 * @return What the rule reads.
 */
QuestTwinRule::Seen SeenFromParty(World& aWorld, const uint32_t aMadeBy) noexcept
{
    const PartyService& acParty = aWorld.GetPartyService();
    return QuestTwinRule::Seen{acParty.IsInParty(), acParty.IsLeader(), acParty.GetLeaderPlayerId(), aMadeBy};
}

/**
 * Add the own actors that give way to the noted characters; forget a noted character long without an actor here.
 *
 * @param aWorld The world.
 * @param aGiveWays Where the actors go.
 */
void CollectGiveWays(World& aWorld, TiltedPhoques::Vector<QuestTwins::GiveWay>& aGiveWays) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_noted.begin(); it != s_noted.end();)
    {
        Noted& noted = it.value();
        const uint32_t cTwinFormId = FormIdOfCharacter(aWorld, it->first);
        if (cTwinFormId == 0)
        {
            it = cNow - noted.LastSeen > cForgetUnseenAfter ? s_noted.erase(it) : std::next(it);
            continue;
        }
        noted.LastSeen = cNow;

        if (QuestTwinRule::GivesWay(SeenFromParty(aWorld, noted.MadeBy)) && TESForm::GetById(cTwinFormId))
            if (const uint32_t cOwnFormId = OwnActorOfAlias(aWorld, noted.Key, cTwinFormId))
                aGiveWays.push_back(QuestTwins::GiveWay{cOwnFormId, cTwinFormId, it->first});
        ++it;
    }
}

/**
 * Add the hidden own actors that no longer give way: the party or its leader changed.
 * One no longer a ghost (its stand-in went, and it came back) is only forgotten.
 *
 * @param aWorld The world.
 * @param aTakeBacks Where the actors go.
 */
void CollectTakeBacks(World& aWorld, TiltedPhoques::Vector<uint32_t>& aTakeBacks) noexcept
{
    for (auto it = s_hidden.begin(); it != s_hidden.end();)
    {
        if (!CopyRegistry::IsGhost(it->first))
        {
            it = s_hidden.erase(it);
            continue;
        }
        const auto cNoted = s_noted.find(it->second);
        const uint32_t cMadeBy = cNoted != s_noted.end() ? cNoted->second.MadeBy : 0;
        if (QuestTwinRule::GivesWay(SeenFromParty(aWorld, cMadeBy)))
        {
            ++it;
            continue;
        }
        aTakeBacks.push_back(it->first);
        it = s_hidden.erase(it);
    }
}
} // namespace

namespace QuestTwins
{
/**
 * Read the quest alias that created a temporary actor in this game, for its announcement.
 * The quest's own lookup must give back the actor, so a wrong read of the game's alias data never makes a key.
 *
 * @param aWorld The world, for the server's ids.
 * @param apActor The actor.
 * @return The key, or an empty one.
 */
QuestAliasKey KeyOf(World& aWorld, const Actor* apActor) noexcept
{
    if (!apActor || !apActor->IsTemporary() || CopyRegistry::IsOwnCopy(apActor->formID))
        return {};
    const auto* pAliases = Cast<ExtraAliasInstanceArray>(apActor->extraData.GetByType(ExtraDataType::AliasInstanceArray));
    if (!pAliases)
        return {};

    // Checked outside the array's lock: the quest's lookup takes the quest's own, and a script may hold that one while it waits for ours.
    for (const Candidate& candidate : ReadCreatingAliases(*pAliases))
    {
        if (QuestService::IsNonSyncableQuest(candidate.pQuest) || candidate.pQuest->GetAliasedRef(candidate.AliasId) != apActor)
            continue;
        QuestAliasKey key{};
        if (!aWorld.GetModSystem().GetServerModId(candidate.pQuest->formID, key.QuestId))
            continue;
        key.AliasId = candidate.AliasId;
        spdlog::info("QuestTwins: actor {:X} was created by alias {} of quest {:X}", apActor->formID, key.AliasId, candidate.pQuest->formID);
        return key;
    }
    return {};
}

/**
 * Note a character the server sent with the quest alias that created it in its maker's game.
 *
 * @param acMessage The spawn message.
 */
void Note(const CharacterSpawnRequest& acMessage) noexcept
{
    if (!acMessage.QuestAlias.IsSet())
        return;
    s_noted[acMessage.ServerId] = Noted{acMessage.QuestAlias, acMessage.MadeByPlayerId, std::chrono::steady_clock::now()};
}

/**
 * Find this game's own actors that give way to the leader's (QuestTwinRule::GivesWay), and those hidden that no longer do.
 *
 * @param aWorld The world.
 * @return What to hide and what to show again.
 */
Changes FindChanges(World& aWorld) noexcept
{
    Changes changes;
    CollectGiveWays(aWorld, changes.GiveWays);
    CollectTakeBacks(aWorld, changes.TakeBacks);
    return changes;
}

/**
 * Note that this game's own actor now hides behind the other game's.
 *
 * @param acGiveWay The actor and its twin.
 */
void NoteGaveWay(const GiveWay& acGiveWay) noexcept
{
    s_hidden[acGiveWay.OwnFormId] = acGiveWay.TwinServerId;
}

/**
 * Say which ghost stays switched off as the character with that server id leaves the server; forget its note either way.
 *
 * @param aServerId The character's server id.
 * @param aDeletedByOwner True when the game that ran it deleted it.
 * @return The ghost to leave switched off, or 0 to let it come back as usual.
 */
uint32_t GhostLeftOffWhenGone(const uint32_t aServerId, const bool aDeletedByOwner) noexcept
{
    s_noted.erase(aServerId);
    if (!aDeletedByOwner)
        return 0;
    const uint32_t cTwinFormId = FormIdOfCharacter(World::Get(), aServerId);
    const auto cEntry = cTwinFormId ? CopyRegistry::StandInEntryOf(cTwinFormId) : std::nullopt;
    if (!cEntry || cEntry->second != cTwinFormId || s_hidden.erase(cEntry->first) == 0)
        return 0;
    return cEntry->first;
}

/**
 * Forget an own actor the game freed, so that the next actor given its temporary id is not taken for a ghost.
 *
 * @param aFormId The actor's form id.
 * @return True when it was one of this game's own hidden actors.
 */
bool ForgetFreedActor(const uint32_t aFormId) noexcept
{
    if (s_hidden.erase(aFormId) == 0)
        return false;
    CopyRegistry::ForgetGhost(aFormId);
    return true;
}

/**
 * Forget every noted character and hidden actor, on disconnect (the ghosts themselves come back with all the others).
 */
void Forget() noexcept
{
    s_noted.clear();
    s_hidden.clear();
}
} // namespace QuestTwins
