#include <Services/TradeService.h>

#include <Services/TradeAskService.h>
#include <Services/TradeItems.h>
#include <Services/MenuService.h>
#include <Services/TransportService.h>

#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>

#include <Components/FormIdComponent.h>
#include <Components/PlayerComponent.h>

#include <Messages/NotifyTradeEnd.h>
#include <Messages/NotifyTradeInvite.h>
#include <Messages/NotifyTradeState.h>
#include <Messages/TradeAnswerRequest.h>
#include <Messages/TradeCancelRequest.h>
#include <Messages/TradeConfirmRequest.h>
#include <Messages/TradeHandOverReport.h>
#include <Messages/TradeInviteRequest.h>
#include <Messages/TradeOfferRequest.h>
#include <Messages/TradeResumeRequest.h>

#include <Helpers/GameScreens.h>
#include <Forms/TESForm.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

namespace
{
/**
 * Tell whether the player is in the world and not behind a loading screen or at the main menu, so items can be moved now.
 *
 * @return True when items can be added to and taken from the player.
 */
bool IsPlayerReady() noexcept
{
    // At the main menu a save is about to replace the inventory, so nothing added there would last.
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    return pPlayer && pPlayer->GetNiNode() && !GameScreens::IsLoading() && !GameScreens::IsMainMenu();
}
} // namespace

/**
 * Listen for the server's trade messages, the connection and the frames.
 *
 * @param aWorld The client's world.
 * @param aDispatcher Where the client's events come from.
 * @param aTransport Where messages to the server go.
 */
TradeService::TradeService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_inviteConnection = aDispatcher.sink<NotifyTradeInvite>().connect<&TradeService::OnInvite>(this);
    m_stateConnection = aDispatcher.sink<NotifyTradeState>().connect<&TradeService::OnState>(this);
    m_handOverConnection = aDispatcher.sink<NotifyTradeHandOver>().connect<&TradeService::OnHandOver>(this);
    m_endConnection = aDispatcher.sink<NotifyTradeEnd>().connect<&TradeService::OnEnd>(this);
    m_connectedConnection = aDispatcher.sink<ConnectedEvent>().connect<&TradeService::OnConnected>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&TradeService::OnDisconnected>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&TradeService::OnUpdate>(this);
}

/**
 * Ask a player to trade.
 *
 * @param aPlayerId The other player's server id.
 */
void TradeService::Invite(const uint32_t aPlayerId) noexcept
{
    TradeInviteRequest request{};
    request.PlayerId = aPlayerId;
    m_transport.Send(request);
    spdlog::info("Trade: asked player {} to trade", aPlayerId);
}

/**
 * Ask the player behind a character in this game to trade, as activating them does.
 *
 * @param aFormId The form id of the other player's character here.
 */
void TradeService::InviteByFormId(const uint32_t aFormId) noexcept
{
    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    const auto cEntity = Utils::FindByFormId(view, aFormId);
    if (!cEntity)
    {
        spdlog::warn("Trade: character {:X} is no other player's; no invitation", aFormId);
        return;
    }
    Invite(view.get<PlayerComponent>(*cEntity).Id);
    Utils::ShowModHudMessage("Trade invitation sent");
}

/**
 * Accept or decline one player's invitation.
 *
 * @param aInviterId The inviting player's server id.
 * @param aAccept True to open the trade.
 */
void TradeService::Answer(const uint32_t aInviterId, const bool aAccept) noexcept
{
    TradeAnswerRequest answer{};
    answer.InviterId = aInviterId;
    answer.Accept = aAccept;
    m_transport.Send(answer);
    spdlog::info("Trade: {} player {}'s invitation", aAccept ? "accepted" : "declined", aInviterId);
    // Answered here or in the menu, the invitation's box closes.
    m_world.ctx().at<TradeAskService>().Answered(aInviterId);
}

/**
 * Set the player's whole offer in the open trade, cleaned as the server keeps it.
 *
 * @param acOffer What the player offers.
 */
void TradeService::SetOffer(const TradeOffer& acOffer) noexcept
{
    TradeOfferRequest request{};
    request.TradeId = m_tradeId;
    request.Offer = acOffer.Sanitized();
    m_transport.Send(request);
    spdlog::info("Trade: offered {} entries in trade {}", request.Offer.Entries.size(), m_tradeId);
}

/**
 * Add a stack of the player's inventory to the offer, or clear the offer, and send the whole offer.
 * The first stack of the item that is neither worn nor a quest item is offered, with its extra data.
 *
 * @param aFormId The item's form id in this game.
 * @param aCount How many to offer; 0 clears the whole offer.
 */
void TradeService::OfferFromInventory(const uint32_t aFormId, const int32_t aCount) noexcept
{
    if (aCount <= 0)
    {
        m_draft.Entries.clear();
        SetOffer(m_draft);
        return;
    }

    const TESForm* pItem = TESForm::GetById(aFormId);
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    GameId baseId{};
    Inventory::PotionData brew{};
    if (!pItem || !pPlayer || !TESObjectREFR::GetServerItemId(*pItem, baseId, brew))
    {
        spdlog::warn("Trade: item {:X} cannot be offered", aFormId);
        return;
    }

    for (const Inventory::Entry& cEntry : pPlayer->GetInventory().Entries)
    {
        if (cEntry.BaseId != baseId || !(cEntry.BrewedPotion == brew) || cEntry.IsWorn() || cEntry.IsQuestItem)
            continue;
        Inventory::Entry offered = cEntry;
        offered.Count = aCount;
        m_draft.Entries.push_back(offered);
        SetOffer(m_draft);
        return;
    }
    spdlog::warn("Trade: the player holds no tradable stack of item {:X}", aFormId);
}

/**
 * Set the offer the trade window picked from the player's listed stacks, and send it.
 *
 * @param acPicks The picks, written "index:count,index:count" with the indexes of the list the page was sent; a count above what is held is cut.
 */
void TradeService::OfferFromPage(const std::string& acPicks) noexcept
{
    TradeOffer offer{};
    size_t start = 0;
    while (start < acPicks.size())
    {
        const size_t cEnd = std::min(acPicks.find(',', start), acPicks.size());
        const std::string cPick = acPicks.substr(start, cEnd - start);
        start = cEnd + 1;

        const size_t cColon = cPick.find(':');
        if (cColon == std::string::npos)
            continue;
        const size_t cIndex = static_cast<size_t>(std::strtoul(cPick.c_str(), nullptr, 10));
        const int32_t cCount = static_cast<int32_t>(std::strtol(cPick.c_str() + cColon + 1, nullptr, 10));
        if (cIndex >= m_tradable.size() || cCount <= 0)
            continue;

        Inventory::Entry offered = m_tradable[cIndex].Entry;
        offered.Count = std::min(cCount, offered.Count);
        offer.Entries.push_back(offered);
    }
    m_draft = offer;
    SetOffer(m_draft);
}

/**
 * Accept both offers as they stand now, or take the acceptance back; refused in combat, and while the escrow still holds an earlier exchange.
 * A held escrow refuses the new exchange's take-out, which voids a trade with an offer but not one without: the server counts an empty offer taken out at once.
 * That player would then acknowledge the partner's items without adding them, so they are lost.
 *
 * @param aConfirmed True to accept.
 */
void TradeService::Confirm(const bool aConfirmed) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (aConfirmed && pPlayer && pPlayer->IsInCombat())
    {
        Utils::ShowModHudMessage("You cannot accept a trade in combat");
        return;
    }
    if (aConfirmed && m_escrow.IsHolding())
    {
        spdlog::warn("Trade: accepting trade {} refused: the items of exchange {:X} are still held until its server says what became of them", m_tradeId, m_escrow.GetToken());
        Utils::ShowModHudMessage("You cannot accept a trade until your last exchange is settled");
        return;
    }

    TradeConfirmRequest request{};
    request.TradeId = m_tradeId;
    request.Revision = m_revision;
    request.Confirmed = aConfirmed;
    m_transport.Send(request);
    spdlog::info("Trade: {} trade {} at revision {}", aConfirmed ? "accepted" : "took back", m_tradeId, m_revision);
}

/**
 * Cancel the open trade, or withdraw the player's own invitation.
 */
void TradeService::Cancel() noexcept
{
    TradeCancelRequest request{};
    request.TradeId = m_tradeId;
    m_transport.Send(request);
    spdlog::info("Trade: cancelled trade {}", m_tradeId);
}

/**
 * Note an invitation and show it in the menu; TradeAskService asks the player.
 *
 * @param acMessage Who asks.
 */
void TradeService::OnInvite(const NotifyTradeInvite& acMessage) noexcept
{
    m_inviterId = acMessage.InviterId;
    spdlog::info("Trade: player {} asks to trade, {} ms to answer", acMessage.InviterId, acMessage.ExpiresInMs);
    TradePage::SendInvited(acMessage.InviterId);
}

/**
 * Keep the open trade's state and pass it to the menu, which opens for a new trade.
 *
 * @param acMessage The trade, both offers and both acceptances.
 */
void TradeService::OnState(const NotifyTradeState& acMessage) noexcept
{
    if (acMessage.TradeId != m_tradeId)
        ShowNewTrade();
    m_tradeId = acMessage.TradeId;
    m_revision = acMessage.Revision;
    // The server's copy of the offer is the truth the next change builds on.
    m_draft = acMessage.OwnOffer;
    if (const PlayerCharacter* pPlayer = PlayerCharacter::Get())
        m_tradable = TradePage::ListTradable(pPlayer->GetInventory());
    TradePage::SendState(acMessage, m_tradable);
    spdlog::info("Trade: trade {} at revision {}: {} and {} entries offered, accepted {}/{}", acMessage.TradeId, acMessage.Revision, acMessage.OwnOffer.Entries.size(),
                 acMessage.PartnerOffer.Entries.size(), acMessage.OwnConfirmed, acMessage.PartnerConfirmed);
}

/**
 * Queue an exchange step, done on the next frame the player is in the world.
 *
 * @param acMessage The step and its items.
 */
void TradeService::OnHandOver(const NotifyTradeHandOver& acMessage) noexcept
{
    if (acMessage.Step == HandOverStep::kTakeOut && !BeginEscrow(acMessage.Token))
        return;
    if (acMessage.Step == HandOverStep::kTakeOut)
        TradePage::SendExchanging();
    m_steps.push_back(acMessage);
}

/**
 * Start the escrow of a take-out as soon as it arrives, so a reconnect before it runs still asks the server what became of it.
 * An escrow still holding another exchange's items is never overwritten: the take-out is reported failed, and nothing moves.
 *
 * @param aToken The take-out's token.
 * @return True when the take-out may run.
 */
bool TradeService::BeginEscrow(const uint64_t aToken) noexcept
{
    if (m_escrow.IsHolding() && m_escrow.GetToken() != aToken)
    {
        spdlog::warn("Trade: still holding the items of exchange {:X}; the take-out of {:X} is refused", m_escrow.GetToken(), aToken);
        SendStepReport(aToken, HandOverReport::kTakeOutFailed);
        return false;
    }
    m_escrow.Begin(aToken, m_transport.GetServerEndpoint());
    return true;
}

/**
 * Forget the ended trade, tell the player why it ended, and close the menu the trade opened.
 *
 * @param acMessage The trade and the reason.
 */
void TradeService::OnEnd(const NotifyTradeEnd& acMessage) noexcept
{
    const bool cCloseMenu = acMessage.TradeId && acMessage.TradeId == m_tradeId && m_menuOpenedForTrade;
    if (acMessage.TradeId == m_tradeId)
        ForgetOpenTrade();
    spdlog::info("Trade: trade {} with player {} ended: {}", acMessage.TradeId, acMessage.PartnerId, DescribeTradeEnd(acMessage.Reason));
    // A declined invitation is told by TradeAskService, with the other player's name.
    const char* cpWhat = acMessage.TradeId ? "Trade ended" : "Trade invitation ended";
    if (acMessage.TradeId || acMessage.Reason != TradeEnd::kDeclined)
        Utils::ShowModHudMessage(fmt::format("{}: {}", cpWhat, DescribeTradeEnd(acMessage.Reason)).c_str());
    TradePage::SendEnded(acMessage.Reason, acMessage.PartnerId, acMessage.TradeId);
    if (cCloseMenu)
        CloseMenuOpenedForTrade(acMessage.TradeId);
}

/**
 * Ask the server what became of an exchange held across a lost connection.
 *
 * @param acEvent The new connection.
 */
void TradeService::OnConnected(const ConnectedEvent& acEvent) noexcept
{
    ForgetOpenTrade();
    if (!m_escrow.IsHolding())
        return;

    TradeResumeRequest request{};
    request.Token = m_escrow.GetToken();
    m_transport.Send(request);
    spdlog::info("Trade: back online; asking what became of the exchange with token {:X}", request.Token);
}

/**
 * Close the trade window when the connection goes: the server ends the open trade with the other player only.
 * Items already taken out stay in the escrow, and the reconnect asks what became of them.
 *
 * @param acEvent The lost connection.
 */
void TradeService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    if (m_tradeId)
        TradePage::SendConnectionLost(m_tradeId);
    ForgetOpenTrade();
}

/**
 * Open the menu for a trade that just opened, so the inviter sees the window when the other player accepts.
 * The server never opens a trade in combat; when the menu cannot open now (a loading screen), the HUD says so instead.
 */
void TradeService::ShowNewTrade() noexcept
{
    MenuService& menu = m_world.ctx().at<MenuService>();
    m_menuOpenedForTrade = false;
    if (menu.IsOpen())
        return;
    m_menuOpenedForTrade = menu.Open(MenuService::kInGame);
    if (!m_menuOpenedForTrade)
        Utils::ShowModHudMessage("A trade is open: open the menu to trade");
}

/**
 * Close the menu a trade opened, now that the trade has ended; the HUD has said how it ended.
 * The page must be told of the end first, so its trade window closes without cancelling anything.
 *
 * @param aTradeId The trade that ended.
 */
void TradeService::CloseMenuOpenedForTrade(const uint32_t aTradeId) noexcept
{
    MenuService& menu = m_world.ctx().at<MenuService>();
    if (!menu.IsOpen())
        return;
    menu.Close();
    spdlog::info("Trade: closed the menu that trade {} opened", aTradeId);
}

/**
 * Forget the open trade and the offer drafted for it.
 */
void TradeService::ForgetOpenTrade() noexcept
{
    m_tradeId = 0;
    m_menuOpenedForTrade = false;
    m_draft.Entries.clear();
}

/**
 * Do the queued exchange steps while the player is in the world.
 *
 * @param acEvent The frame.
 */
void TradeService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    // Said once per wait: a step that arrives behind a loading screen is done once the player is back in the world.
    const bool cWaiting = !m_steps.empty() && !IsPlayerReady();
    if (cWaiting && !m_saidWaiting)
        spdlog::info("Trade: {} exchange step(s) wait until the player is in the world", m_steps.size());
    m_saidWaiting = cWaiting;
    while (!m_steps.empty() && IsPlayerReady())
    {
        const NotifyTradeHandOver cStep = std::move(m_steps.front());
        m_steps.pop_front();
        if (cStep.Step == HandOverStep::kTakeOut)
            TakeOut(cStep);
        else
            AddSettledItems(cStep);
    }
}

/**
 * Take the offer out of the player's inventory and report how it went.
 *
 * @param acStep The take-out step.
 */
void TradeService::TakeOut(const NotifyTradeHandOver& acStep) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cTakenOut = TradeItems::TakeOut(*pPlayer, acStep.Items, m_escrow);
    spdlog::info("Trade: {} the offer of trade {}", cTakenOut ? "took out" : "could not take out", acStep.TradeId);
    // A failed take-out gives back whatever it took before it stopped, which also releases the escrow.
    if (!cTakenOut)
        TradeItems::Give(*pPlayer, m_escrow.TakeBackAll());
    SendStepReport(acStep.Token, cTakenOut ? HandOverReport::kTakenOut : HandOverReport::kTakeOutFailed);
}

/**
 * Add what a receive, give-back or unknown step settles to the player's inventory and report it applied.
 *
 * @param acStep The step.
 */
void TradeService::AddSettledItems(const NotifyTradeHandOver& acStep) noexcept
{
    // A step this game holds no escrow for, such as one it applied before its connection dropped, is only acknowledged.
    const std::optional<TradeOffer> cSettled = m_escrow.Settle(acStep.Token, acStep.Step, acStep.Items, m_transport.GetServerEndpoint());
    if (cSettled)
    {
        TradeItems::Give(*PlayerCharacter::Get(), *cSettled);
        spdlog::info("Trade: added {} entries for trade {}", cSettled->Entries.size(), acStep.TradeId);
    }
    else if (acStep.Step == HandOverStep::kUnknown && m_escrow.IsHolding() && acStep.Token == m_escrow.GetToken())
        spdlog::warn("Trade: exchange {:X} is unknown to this server, and it ran on another; its items stay held until that server answers", acStep.Token);
    if (acStep.Step != HandOverStep::kUnknown)
        SendStepReport(acStep.Token, HandOverReport::kApplied);
}

/**
 * Report how this game did an exchange step.
 *
 * @param aToken The step's token.
 * @param aReport What it did.
 */
void TradeService::SendStepReport(const uint64_t aToken, const HandOverReport aReport) const noexcept
{
    TradeHandOverReport report{};
    report.Token = aToken;
    report.Report = aReport;
    m_transport.Send(report);
}
