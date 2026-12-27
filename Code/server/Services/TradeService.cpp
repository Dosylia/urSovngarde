#include <Services/TradeService.h>

#include <GameServer.h>
#include <ServerClock.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyTradeEnd.h>
#include <Messages/NotifyTradeHandOver.h>
#include <Messages/NotifyTradeInvite.h>
#include <Messages/NotifyTradeState.h>

#include <Services/HourMoveService.h>

#include "Game/Player.h"

#include <random>

namespace
{
//! How often the trade timeouts run, in milliseconds.
constexpr uint64_t kTickEveryMs = 1000;

//! Players whose actors are synced as any other character's, not as a dragon's wider range.
constexpr bool kNotDragon = false;

/**
 * Turn a state notice into its message.
 *
 * @param acNotice The notice.
 * @return The message.
 */
NotifyTradeState MakeStateMessage(const TradeBook::Notice& acNotice)
{
    NotifyTradeState message{};
    message.TradeId = acNotice.TradeId;
    message.PartnerId = acNotice.PartnerId;
    message.Revision = acNotice.Revision;
    message.OwnOffer = acNotice.OwnOffer;
    message.PartnerOffer = acNotice.PartnerOffer;
    message.OwnConfirmed = acNotice.OwnConfirmed;
    message.PartnerConfirmed = acNotice.PartnerConfirmed;
    return message;
}

/**
 * Turn an exchange step notice into its message.
 *
 * @param acNotice The notice.
 * @return The message.
 */
NotifyTradeHandOver MakeHandOverMessage(const TradeBook::Notice& acNotice)
{
    NotifyTradeHandOver message{};
    message.TradeId = acNotice.TradeId;
    message.Token = acNotice.Token;
    message.Step = acNotice.Step;
    message.Items = acNotice.OwnOffer;
    return message;
}

/**
 * Say what an exchange step asks, in words for the logs.
 *
 * @param aStep The step.
 * @return A few words.
 */
const char* DescribeStep(const HandOverStep aStep) noexcept
{
    switch (aStep)
    {
    case HandOverStep::kTakeOut: return "take out";
    case HandOverStep::kReceive: return "receive";
    case HandOverStep::kGiveBack: return "give back";
    case HandOverStep::kUnknown: return "unknown, give back";
    default: return "?";
    }
}
} // namespace

/**
 * Listen for the players' trade messages, their departures and the server's ticks.
 *
 * @param aWorld The server's world, for the players, their cells and their combat state.
 * @param aDispatcher Where the server's events come from.
 */
TradeService::TradeService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_book(&TradeService::NewToken)
{
    m_inviteConnection = aDispatcher.sink<PacketEvent<TradeInviteRequest>>().connect<&TradeService::OnInvite>(this);
    m_answerConnection = aDispatcher.sink<PacketEvent<TradeAnswerRequest>>().connect<&TradeService::OnAnswer>(this);
    m_offerConnection = aDispatcher.sink<PacketEvent<TradeOfferRequest>>().connect<&TradeService::OnOffer>(this);
    m_confirmConnection = aDispatcher.sink<PacketEvent<TradeConfirmRequest>>().connect<&TradeService::OnConfirm>(this);
    m_cancelConnection = aDispatcher.sink<PacketEvent<TradeCancelRequest>>().connect<&TradeService::OnCancel>(this);
    m_reportConnection = aDispatcher.sink<PacketEvent<TradeHandOverReport>>().connect<&TradeService::OnHandOverReport>(this);
    m_resumeConnection = aDispatcher.sink<PacketEvent<TradeResumeRequest>>().connect<&TradeService::OnResume>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&TradeService::OnPlayerLeave>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&TradeService::OnUpdate>(this);
}

/**
 * A player asks another to trade.
 *
 * @param acMessage The player asked and the player who asks.
 */
void TradeService::OnInvite(const PacketEvent<TradeInviteRequest>& acMessage) noexcept
{
    const uint32_t cInviterId = acMessage.pPlayer->GetId();
    const uint32_t cInviteeId = acMessage.Packet.PlayerId;
    spdlog::info("Trade: player {:X} asks player {:X}", cInviterId, cInviteeId);
    Send(m_book.Invite(cInviterId, cInviteeId, AreInRange(cInviterId, cInviteeId), IsEitherInCombat(cInviterId, cInviteeId), GameServer::Get()->GetTick()));
}

/**
 * The invited player accepts or declines.
 *
 * @param acMessage Who asked, the answer, and the player who answers.
 */
void TradeService::OnAnswer(const PacketEvent<TradeAnswerRequest>& acMessage) noexcept
{
    const uint32_t cInviteeId = acMessage.pPlayer->GetId();
    const uint32_t cInviterId = acMessage.Packet.InviterId;
    const bool cAccept = acMessage.Packet.Accept;
    spdlog::info("Trade: player {:X} {} player {:X}'s invitation", cInviteeId, cAccept ? "accepts" : "declines", cInviterId);
    Send(m_book.Answer(cInviteeId, cInviterId, cAccept, AreInRange(cInviterId, cInviteeId), IsEitherInCombat(cInviterId, cInviteeId), GameServer::Get()->GetTick()));
}

/**
 * A player sets their whole offer.
 *
 * @param acMessage The trade, the offer and the player.
 */
void TradeService::OnOffer(const PacketEvent<TradeOfferRequest>& acMessage) noexcept
{
    const uint32_t cPlayerId = acMessage.pPlayer->GetId();
    spdlog::info("Trade: player {:X} offers {} entries in trade {}", cPlayerId, acMessage.Packet.Offer.Entries.size(), acMessage.Packet.TradeId);
    Send(m_book.SetOffer(cPlayerId, acMessage.Packet.TradeId, acMessage.Packet.Offer, GameServer::Get()->GetTick()));
}

/**
 * A player accepts, or takes back their acceptance of, both offers.
 *
 * @param acMessage The trade, the revision, the acceptance and the player.
 */
void TradeService::OnConfirm(const PacketEvent<TradeConfirmRequest>& acMessage) noexcept
{
    const uint32_t cPlayerId = acMessage.pPlayer->GetId();
    const TradeConfirmRequest& cRequest = acMessage.Packet;
    spdlog::info("Trade: player {:X} {} trade {} at revision {}", cPlayerId, cRequest.Confirmed ? "accepts" : "takes back", cRequest.TradeId, cRequest.Revision);

    const uint32_t cPartnerId = m_book.FindPartner(cPlayerId, cRequest.TradeId);
    const bool cInRange = cPartnerId != 0 && AreInRange(cPlayerId, cPartnerId);
    const bool cInCombat = cPartnerId != 0 && IsEitherInCombat(cPlayerId, cPartnerId);
    Send(m_book.Confirm(cPlayerId, cRequest.TradeId, cRequest.Revision, cRequest.Confirmed, cInRange, cInCombat, GameServer::Get()->GetTick()));
}

/**
 * A player cancels a trade or withdraws an invitation.
 *
 * @param acMessage The trade and the player.
 */
void TradeService::OnCancel(const PacketEvent<TradeCancelRequest>& acMessage) noexcept
{
    spdlog::info("Trade: player {:X} cancels trade {}", acMessage.pPlayer->GetId(), acMessage.Packet.TradeId);
    Send(m_book.Cancel(acMessage.pPlayer->GetId(), acMessage.Packet.TradeId));
}

/**
 * A game reports how it did an exchange step.
 *
 * @param acMessage The token, the report and the player.
 */
void TradeService::OnHandOverReport(const PacketEvent<TradeHandOverReport>& acMessage) noexcept
{
    spdlog::info("Trade: player {:X} reports {} for token {:X}", acMessage.pPlayer->GetId(), static_cast<int>(acMessage.Packet.Report), acMessage.Packet.Token);
    Send(m_book.Report(acMessage.pPlayer->GetId(), acMessage.Packet.Token, acMessage.Packet.Report, GameServer::Get()->GetTick()));
}

/**
 * A game that reconnected asks what became of its exchange.
 *
 * @param acMessage The token and the player.
 */
void TradeService::OnResume(const PacketEvent<TradeResumeRequest>& acMessage) noexcept
{
    spdlog::info("Trade: player {:X} resumes token {:X}", acMessage.pPlayer->GetId(), acMessage.Packet.Token);
    Send(m_book.Resume(acMessage.Packet.Token, acMessage.pPlayer->GetId()));
}

/**
 * End a departing player's invitations and open trades; an exchange they took out for waits for them.
 *
 * @param acEvent The player who disconnected.
 */
void TradeService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    Send(m_book.Leave(acEvent.pPlayer->GetId(), GameServer::Get()->GetTick()));
}

/**
 * Run the trade timeouts, at most once a second.
 *
 * @param acEvent The server's tick.
 */
void TradeService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    const uint64_t cNowMs = GameServer::Get()->GetTick();
    if (!ServerClock::HasPassed(m_lastTickMs, kTickEveryMs, cNowMs))
        return;
    m_lastTickMs = cNowMs;
    Send(m_book.Tick(cNowMs));
}

/**
 * Tell whether two players are in each other's range, as other players' actors are synced.
 *
 * @param aPlayerId One player's server id.
 * @param aOtherId The other player's server id.
 * @return False when either is not connected.
 */
bool TradeService::AreInRange(const uint32_t aPlayerId, const uint32_t aOtherId) const noexcept
{
    const Player* pPlayer = m_world.GetPlayerManager().GetById(aPlayerId);
    const Player* pOther = m_world.GetPlayerManager().GetById(aOtherId);
    // A player who has not told their cell yet is in range of nobody: two empty cells would compare equal.
    if (!pPlayer || !pOther || !pPlayer->GetCellComponent() || !pOther->GetCellComponent())
        return false;
    return pPlayer->GetCellComponent().IsInRange(pOther->GetCellComponent(), kNotDragon);
}

/**
 * Tell whether either of two players' games reports combat.
 *
 * @param aPlayerId One player's server id.
 * @param aOtherId The other player's server id.
 * @return True when either fights.
 */
bool TradeService::IsEitherInCombat(const uint32_t aPlayerId, const uint32_t aOtherId) const noexcept
{
    const HourMoveService& cCombat = m_world.ctx().at<const HourMoveService>();
    return cCombat.IsInCombat(aPlayerId) || cCombat.IsInCombat(aOtherId);
}

/**
 * Send each notice to its player as its message, and log it; a player no longer connected is skipped.
 *
 * @param acNotices What the trade record decided to tell.
 */
void TradeService::Send(const TradeBook::Notices& acNotices) const noexcept
{
    const uint64_t cNowMs = GameServer::Get()->GetTick();
    for (const TradeBook::Notice& cNotice : acNotices)
    {
        Player* pPlayer = m_world.GetPlayerManager().GetById(cNotice.PlayerId);
        if (!pPlayer)
            continue;

        switch (cNotice.What)
        {
        case TradeBook::Notice::Kind::kInvite:
        {
            NotifyTradeInvite message{};
            message.InviterId = cNotice.PartnerId;
            message.ExpiresInMs = cNotice.ExpiryMs > cNowMs ? cNotice.ExpiryMs - cNowMs : 0;
            pPlayer->Send(message);
            spdlog::info("Trade: player {:X} is asked by player {:X}", cNotice.PlayerId, cNotice.PartnerId);
            break;
        }
        case TradeBook::Notice::Kind::kState:
            pPlayer->Send(MakeStateMessage(cNotice));
            spdlog::info("Trade: player {:X} sees trade {} at revision {}, {} and {} entries", cNotice.PlayerId, cNotice.TradeId, cNotice.Revision,
                         cNotice.OwnOffer.Entries.size(), cNotice.PartnerOffer.Entries.size());
            break;
        case TradeBook::Notice::Kind::kHandOver:
            pPlayer->Send(MakeHandOverMessage(cNotice));
            spdlog::info("Trade: player {:X} is told to {} {} entries in trade {}", cNotice.PlayerId, DescribeStep(cNotice.Step), cNotice.OwnOffer.Entries.size(),
                         cNotice.TradeId);
            break;
        case TradeBook::Notice::Kind::kEnd:
        {
            NotifyTradeEnd message{};
            message.TradeId = cNotice.TradeId;
            message.PartnerId = cNotice.PartnerId;
            message.Reason = cNotice.Reason;
            pPlayer->Send(message);
            spdlog::info("Trade: player {:X}'s trade {} with player {:X} ended: {}", cNotice.PlayerId, cNotice.TradeId, cNotice.PartnerId, DescribeTradeEnd(cNotice.Reason));
            break;
        }
        }
    }
}

/**
 * Give a new random exchange token, from the system's secure random source, so no player can guess another's.
 *
 * @return The token.
 */
uint64_t TradeService::NewToken() noexcept
{
    constexpr uint32_t kHalfBits = 32;
    std::random_device source;
    return static_cast<uint64_t>(source()) << kHalfBits | source();
}
