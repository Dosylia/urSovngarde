#include <TiltedOnlinePCH.h>

#include <OverlayRenderHandler.hpp>
#include <DInputHook.hpp>

#include <Services/TradeService.h>
#include <Services/OverlayClient.h>
#include <Services/TransportService.h>
#include <Services/VoiceService.h>
#include <Services/VRConnectService.h>
#include <Services/MenuService.h>
#include <Services/LauncherLinkService.h>
#include <Services/SteamFriendsService.h>
#include <Services/CurseGiftService.h>

#include <Messages/SendChatMessageRequest.h>
#include <Messages/TeleportRequest.h>

#include <Events/SetTimeCommandEvent.h>

#include <World.h>
#include <Utils.h>

OverlayClient::OverlayClient(TransportService& aTransport, TiltedPhoques::OverlayRenderHandler* apHandler)
    : TiltedPhoques::OverlayClient(apHandler)
    , m_transport(aTransport)
{
}

OverlayClient::~OverlayClient() noexcept
{
}

bool OverlayClient::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefProcessId source_process, CefRefPtr<CefProcessMessage> message)
{
    if (message->GetName() == "ui-event")
    {
        auto pArguments = message->GetArgumentList();

        auto eventName = pArguments->GetString(0).ToString();
        auto eventArgs = pArguments->GetList(1);

        // Only the name: an event's arguments can hold a server password.
        spdlog::info(eventName);

#ifndef PUBLIC_BUILD
        LOG(INFO) << "event=ui_event name=" << eventName;
#endif

        if (eventName == "connect")
            ProcessConnectMessage(eventArgs);
        else if (eventName == "disconnect")
            ProcessDisconnectMessage();
        else if (eventName == "revealPlayers")
            ProcessRevealPlayersMessage();
        else if (eventName == "sendMessage")
            ProcessChatMessage(eventArgs);
        else if (eventName == "setTime")
            ProcessSetTimeCommand(eventArgs);
        else if (eventName == "launchParty")
            World::Get().GetPartyService().CreateParty();
        else if (eventName == "leaveParty")
            World::Get().GetPartyService().LeaveParty();
        else if (eventName == "createPartyInvite")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetPartyService().CreateInvite(aPlayerId);
        }
        else if (eventName == "acceptPartyInvite")
        {
            uint32_t aInviterId = eventArgs->GetInt(0);
            // push to main thread because the party service has to check validity of invite thread safely
            World::Get().GetRunner().Queue([aInviterId]() { World::Get().GetPartyService().AcceptInvite(aInviterId); });
        }
        else if (eventName == "askCurseGift")
        {
            const uint32_t cGiverId = eventArgs->GetInt(0);
            const auto cKind = static_cast<CurseGift>(eventArgs->GetInt(1));
            // On the game's thread: asking reads the player's spells and race.
            World::Get().GetRunner().Queue([cGiverId, cKind]() { World::Get().ctx().at<CurseGiftService>().Ask(cGiverId, cKind); });
        }
        else if (eventName == "answerCurseGift")
        {
            const uint32_t cAskerId = eventArgs->GetInt(0);
            const auto cKind = static_cast<CurseGift>(eventArgs->GetInt(1));
            const bool cAccept = eventArgs->GetBool(2);
            World::Get().GetRunner().Queue([cAskerId, cKind, cAccept]() { World::Get().ctx().at<CurseGiftService>().Answer(cAskerId, cKind, cAccept); });
        }
        else if (eventName == "kickPartyMember")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetPartyService().KickPartyMember(aPlayerId);
        }
        else if (eventName == "changePartyLeader")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetPartyService().ChangePartyLeader(aPlayerId);
        }
        else if (eventName == "teleportToPlayer")
            ProcessTeleportMessage(eventArgs);
        else if (eventName == "toggleDebugUI")
            ProcessToggleDebugUI();
        else if (eventName == "testMicrophone")
            World::Get().GetRunner().Queue([]() { World::Get().ctx().at<VoiceService>().StartMicrophoneTest(); });
        else if (eventName == "setVoiceEnabled")
        {
            const bool cEnabled = eventArgs->GetBool(0);
            World::Get().GetRunner().Queue([cEnabled]() { World::Get().ctx().at<VoiceService>().SetEnabled(cEnabled); });
        }
        else if (eventName == "setVoiceVolume")
        {
            // A whole number from JavaScript arrives as an int.
            const float cVolume = eventArgs->GetType(0) == VTYPE_INT ? static_cast<float>(eventArgs->GetInt(0)) : static_cast<float>(eventArgs->GetDouble(0));
            World::Get().GetRunner().Queue([cVolume]() { World::Get().ctx().at<VoiceService>().SetVolume(cVolume); });
        }
        else if (eventName == "setVoicePartyNearbyOnly")
        {
            const bool cNearbyOnly = eventArgs->GetBool(0);
            World::Get().GetRunner().Queue([cNearbyOnly]() { World::Get().ctx().at<VoiceService>().SetPartyNearbyOnly(cNearbyOnly); });
        }
        else if (eventName == "setPlayerVoiceMuted")
        {
            const uint32_t cPlayerId = eventArgs->GetInt(0);
            const bool cMuted = eventArgs->GetBool(1);
            World::Get().GetRunner().Queue([cPlayerId, cMuted]() { World::Get().ctx().at<VoiceService>().SetPlayerMuted(cPlayerId, cMuted); });
        }
        else if (eventName == "launcherJoin")
        {
            const std::string cRequest = eventArgs->GetString(0);
            const std::string cCode = eventArgs->GetString(1);
            const std::string cName = eventArgs->GetString(2);
            const std::string cPassword = eventArgs->GetString(3);
            World::Get().GetRunner().Queue([cRequest, cCode, cName, cPassword]() { World::Get().ctx().at<LauncherLinkService>().RequestJoin(cRequest, cCode, cName, cPassword); });
        }
        else if (eventName == "connectFromLauncher")
            World::Get().GetRunner().Queue([]() { World::Get().ctx().at<VRConnectService>().ConnectNow(); });
        else if (eventName == "setShareWithSteamFriends")
        {
            const bool cSharing = eventArgs->GetBool(0);
            World::Get().GetRunner().Queue([cSharing]() { World::Get().ctx().at<SteamFriendsService>().SetSharing(cSharing); });
        }
        else if (eventName == "joinSteamFriend")
        {
            const std::string cFriendId = eventArgs->GetString(0);
            const std::string cPassword = eventArgs->GetString(1);
            World::Get().GetRunner().Queue([cFriendId, cPassword]() { World::Get().ctx().at<SteamFriendsService>().JoinFriend(cFriendId, cPassword); });
        }
        else if (eventName.starts_with("trade"))
            ProcessTradeMessage(eventName, eventArgs);
        else if (eventName == "launcherCancel")
            World::Get().GetRunner().Queue([]() { World::Get().ctx().at<LauncherLinkService>().CancelRequest(); });
        else if (eventName == "showHudMessage")
        {
            // From the menu, so a player who closed the dashboard still learns how a join ended.
            const std::string cText = std::string(eventArgs->GetString(0)).substr(0, 200);
            World::Get().GetRunner().Queue([cText]() { Utils::ShowModHudMessage(cText.c_str()); });
        }

        return true;
    }

    return false;
}

void OverlayClient::ProcessConnectMessage(CefRefPtr<CefListValue> aEventArgs)
{
    std::string baseIp = aEventArgs->GetString(0);
    if (baseIp == "localhost")
    {
        baseIp = "127.0.0.1";
    }

    uint16_t port = aEventArgs->GetInt(1) ? aEventArgs->GetInt(1) : 10578;
    const std::string cPassword = aEventArgs->GetString(2);
    const std::string cEndpoint = baseIp + ":" + std::to_string(port);

    // Through the connect service, which then reconnects to this server after a drop or another character's save, not to connect.txt's.
    World::Get().GetRunner().Queue([cEndpoint, cPassword] { World::Get().ctx().at<VRConnectService>().ConnectToServer(cEndpoint, cPassword); });
}

/**
 * Pass one of the trade window's calls to the trade service, on the game's thread.
 * tradeAnswer (inviter id, accept), tradeOffer ("index:count,..." of the listed stacks), tradeConfirm (accept), tradeCancel.
 *
 * @param acEventName The call's name.
 * @param aEventArgs Its arguments.
 */
void OverlayClient::ProcessTradeMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs)
{
    auto& runner = World::Get().GetRunner();
    if (acEventName == "tradeAnswer")
    {
        const uint32_t cInviterId = static_cast<uint32_t>(aEventArgs->GetInt(0));
        const bool cAccept = aEventArgs->GetBool(1);
        runner.Queue([cInviterId, cAccept]() { World::Get().ctx().at<TradeService>().Answer(cInviterId, cAccept); });
    }
    else if (acEventName == "tradeOffer")
    {
        const std::string cOffer = aEventArgs->GetString(0);
        runner.Queue([cOffer]() { World::Get().ctx().at<TradeService>().OfferFromPage(cOffer); });
    }
    else if (acEventName == "tradeConfirm")
    {
        const bool cConfirmed = aEventArgs->GetBool(0);
        runner.Queue([cConfirmed]() { World::Get().ctx().at<TradeService>().Confirm(cConfirmed); });
    }
    else if (acEventName == "tradeCancel")
        runner.Queue([]() { World::Get().ctx().at<TradeService>().Cancel(); });
}

void OverlayClient::ProcessDisconnectMessage()
{
    // Closing the transport directly looks like a dropped line to the connect service, which then reconnects.
    // Stop() marks the disconnect as chosen, whether the game was online, connecting or waiting to retry.
    World::Get().GetRunner().Queue([]() { World::Get().ctx().at<VRConnectService>().Stop(); });
}

void OverlayClient::ProcessRevealPlayersMessage()
{
    // A flat screen's menu closes so the player sees the glow.
    // In VR the menu stays: it says the players glow once it is closed.
    World::Get().GetRunner().Queue([]() { World::Get().ctx().at<MenuService>().CloseOn(MenuSurface::kScreen); });
    // The effect goes on actors, so it starts on the game's thread, not CEF's.
    World::Get().GetRunner().Queue([]() { World::Get().GetMagicService().StartRevealingOtherPlayers(); });
}

void OverlayClient::ProcessChatMessage(CefRefPtr<CefListValue> aEventArgs)
{
    std::string contents = aEventArgs->GetString(1).ToString();
    if (!contents.empty())
    {
        SendChatMessageRequest messageRequest;
        messageRequest.MessageType = static_cast<ChatMessageType>(aEventArgs->GetInt(0));
        messageRequest.ChatMessage = contents;

        spdlog::info(L"Send chat message of type {}: '{}' ", messageRequest.MessageType, aEventArgs->GetString(1).ToWString());

        m_transport.Send(messageRequest);
    }
}

void OverlayClient::ProcessSetTimeCommand(CefRefPtr<CefListValue> aEventArgs)
{
    const uint8_t hours = static_cast<uint8_t>(aEventArgs->GetInt(0));
    const uint8_t minutes = static_cast<uint8_t>(aEventArgs->GetInt(1));
    const uint32_t senderId = m_transport.GetLocalPlayerId();
    // The dispatcher belongs to the game thread and this runs on the browser's, so the event is raised on the game thread.
    World::Get().GetRunner().Queue([hours, minutes, senderId]() { World::Get().GetDispatcher().trigger(SetTimeCommandEvent(hours, minutes, senderId)); });
}

void OverlayClient::ProcessTeleportMessage(CefRefPtr<CefListValue> aEventArgs)
{
    TeleportRequest request{};
    request.PlayerId = aEventArgs->GetInt(0);

    m_transport.Send(request);
}

void OverlayClient::ProcessToggleDebugUI()
{
    World::Get().GetDebugService().m_showDebugStuff = !World::Get().GetDebugService().m_showDebugStuff;
}

