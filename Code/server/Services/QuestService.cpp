#include <GameServer.h>
#include <Components.h>

#include <World.h>
#include <Services/QuestService.h>

#include <Messages/RequestQuestUpdate.h>
#include <Messages/NotifyQuestUpdate.h>
#include <Messages/RequestWarState.h>
#include <Messages/NotifyWarState.h>
#include <Messages/RequestSceneActionDone.h>
#include <Messages/NotifySceneActionDone.h>

#include <Setting.h>
namespace
{
Console::Setting bEnableMiscQuestSync{"Gameplay:bEnableMiscQuestSync", "(Experimental) Syncs miscellaneous quests when possible", false};

}

QuestService::QuestService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_questUpdateConnection = aDispatcher.sink<PacketEvent<RequestQuestUpdate>>().connect<&QuestService::OnQuestChanges>(this);
    m_warStateConnection = aDispatcher.sink<PacketEvent<RequestWarState>>().connect<&QuestService::OnWarState>(this);
    m_sceneActionDoneConnection = aDispatcher.sink<PacketEvent<RequestSceneActionDone>>().connect<&QuestService::OnSceneActionDone>(this);
}

void QuestService::OnWarState(const PacketEvent<RequestWarState>& acMessage) noexcept
{
    // Only the leader's war is followed: a member's stays its own.
    auto& partyService = m_world.GetPartyService();
    if (!partyService.GetPlayerParty(acMessage.pPlayer) || !partyService.IsPlayerLeader(acMessage.pPlayer))
        return;

    NotifyWarState notify{};
    notify.State = acMessage.Packet.State;
    GameServer::Get()->SendToParty(notify, acMessage.pPlayer->GetParty(), acMessage.GetSender());
}

/**
 * Tell the rest of the party that a scene's package action is complete in the game that runs its NPC.
 *
 * @param acMessage The scene and the action, from that game.
 */
void QuestService::OnSceneActionDone(const PacketEvent<RequestSceneActionDone>& acMessage) noexcept
{
    // Quests, and so their scenes, are shared in a party only.
    if (!m_world.GetPartyService().GetPlayerParty(acMessage.pPlayer))
        return;

    NotifySceneActionDone notify{};
    notify.SceneId = acMessage.Packet.SceneId;
    notify.ActionIndex = acMessage.Packet.ActionIndex;
    GameServer::Get()->SendToParty(notify, acMessage.pPlayer->GetParty(), acMessage.GetSender());
}

void QuestService::OnQuestChanges(const PacketEvent<RequestQuestUpdate>& acMessage) noexcept
{
    const auto& message = acMessage.Packet;

    auto* pPlayer = acMessage.pPlayer;

    auto& questComponent = pPlayer->GetQuestLogComponent();
    auto& entries = questComponent.QuestContent.Entries;

    auto questIt = std::find_if(entries.begin(), entries.end(), [&message](const auto& e) { return e.Id == message.Id; });

    NotifyQuestUpdate notify{};
    notify.Id = message.Id;
    notify.Stage = message.Stage;
    notify.Status = message.Status;
    notify.ClientQuestType = message.ClientQuestType;

    if (notify.ClientQuestType == 0 ||  notify.ClientQuestType == 6) // Types None or Miscellaneous. Hard-coded to avoid client header file.
    {
        if (!bEnableMiscQuestSync)
            return;
        spdlog::debug("{}: syncing type none/misc quest to party, gameId {:X} questStage {} questStatus {} questType {}",
                     __FUNCTION__, notify.Id.LogFormat(), notify.Stage, notify.Status, notify.ClientQuestType);
    }

    if (message.Status == RequestQuestUpdate::Started || message.Status == RequestQuestUpdate::StageUpdate)
    {
        // in order to prevent bugs when a quest is in progress
        // and being updated we add it as a new quest record to
        // maintain a proper remote questlog state.
        if (questIt == entries.end())
        {
            auto& newQuest = entries.emplace_back();
            newQuest.Id = message.Id;
            newQuest.Stage = message.Stage;

            if (message.Status == RequestQuestUpdate::Started)
            {
                spdlog::debug("Started quest: {:X} stage: {}", message.Id.LogFormat(), message.Stage);

                notify.Status = NotifyQuestUpdate::Started;
            }
            else
            {
                notify.Status = NotifyQuestUpdate::StageUpdate;
            }
        }
        else
        {
            spdlog::debug("Updated quest: {:X}, stage: {}", message.Id.LogFormat(), message.Stage);

            auto& record = *questIt;
            record.Id = message.Id;
            record.Stage = message.Stage;

            notify.Status = NotifyQuestUpdate::StageUpdate;
        }
    }
    else if (message.Status == RequestQuestUpdate::Stopped)
    {
        spdlog::debug("Stopped quest: {:X}, stage: {}", message.Id.LogFormat(), message.Stage);

        if (questIt != entries.end())
            entries.erase(questIt);
        else
            spdlog::warn("Unable to delete quest object {:X}", message.Id.LogFormat());

        notify.Status = NotifyQuestUpdate::Stopped;
    }

    const auto& partyComponent = acMessage.pPlayer->GetParty();
    PartyService::Party* pParty = m_world.GetPartyService().GetPlayerParty(pPlayer);
    if (!pParty)
        return;

    // Party members' scripts often reach the same stage on their own, only relay it once
    // Only shortly after the first relay: a reload or a reconnect brings the stages back, and no start comes to reset them.
    // A later one is relayed again, and a game that has already reached it skips it.
    if (message.Status == RequestQuestUpdate::StageUpdate)
    {
        constexpr auto cDuplicateWindow = std::chrono::seconds(30);
        const auto cNow = std::chrono::steady_clock::now();
        auto& stages = pParty->QuestStages[message.Id];
        const auto cRelayed = stages.find(message.Stage);
        if (cRelayed != stages.end() && cNow - cRelayed->second < cDuplicateWindow)
        {
            spdlog::debug("Dropped duplicate quest stage from player {}, quest: {:X}, stage: {}", pPlayer->GetId(), message.Id.LogFormat(), message.Stage);
            return;
        }
        stages[message.Stage] = cNow;
    }
    else
    {
        // A started quest has run none of its stages yet, a stopped one may run them again when restarted
        pParty->QuestStages.erase(message.Id);
    }

    GameServer::Get()->SendToParty(notify, partyComponent, acMessage.GetSender());
}
