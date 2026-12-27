#include "Bot.h"
#include "BotParse.h"

#include <Messages/NotifyTradeEnd.h>
#include <Messages/NotifyTradeHandOver.h>
#include <Messages/NotifyTradeInvite.h>
#include <Messages/NotifyTradeState.h>
#include <Messages/TradeAnswerRequest.h>
#include <Messages/TradeCancelRequest.h>
#include <Messages/TradeConfirmRequest.h>
#include <Messages/TradeHandOverReport.h>
#include <Messages/TradeInviteRequest.h>
#include <Messages/TradeOfferRequest.h>
#include <Messages/TradeResumeRequest.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <utility>

namespace
{
//! The poison a stack marked "poisoned" carries: Skyrim.esm's weak poison, three doses.
constexpr uint32_t kWeakPoisonId = 0x3A5A4;
constexpr uint32_t kPoisonDoses = 3;

//! The enchantment a stack marked "enchanted" carries: Skyrim.esm's EnchWeaponFireDamage01, with a charge.
constexpr uint32_t kFireEnchantmentId = 0x49BB7;
constexpr uint16_t kEnchantmentCharge = 500;

/**
 * Give a stack the extra data its mark names, as a game would send it.
 *
 * @param acMark The mark: tempered, enchanted, poisoned, worn or quest.
 * @param aSkyrimModId The id the server gave Skyrim.esm.
 * @param aEntry The stack.
 * @return False for a mark it does not know.
 */
bool ApplyMark(const std::string& acMark, const uint32_t aSkyrimModId, Inventory::Entry& aEntry) noexcept
{
    if (acMark.empty())
        return true;
    if (acMark == "tempered")
        aEntry.ExtraHealth = BotParse::kFineTemper;
    else if (acMark == "enchanted")
    {
        aEntry.ExtraEnchantId = GameId(aSkyrimModId, kFireEnchantmentId);
        aEntry.ExtraEnchantCharge = kEnchantmentCharge;
    }
    else if (acMark == "poisoned")
    {
        aEntry.ExtraPoisonId = GameId(aSkyrimModId, kWeakPoisonId);
        aEntry.ExtraPoisonCount = kPoisonDoses;
    }
    else if (acMark == "worn")
        aEntry.ExtraWorn = true;
    else if (acMark == "quest")
        aEntry.IsQuestItem = true;
    else
        return false;
    return true;
}

/**
 * Describe an offer for the log: each stack's base and count, with its extra data.
 *
 * @param acOffer The offer.
 * @return For example "F x100, 12EB7 x1 tempered".
 */
std::string DescribeOffer(const TradeOffer& acOffer)
{
    std::string text;
    for (const Inventory::Entry& cEntry : acOffer.Entries)
    {
        if (!text.empty())
            text += ", ";
        text += fmt::format("{:X} x{}", cEntry.BaseId.BaseId, cEntry.Count);
        if (cEntry.ExtraHealth > 0.f)
            text += " tempered";
        if (cEntry.ExtraEnchantId)
            text += " enchanted";
        if (cEntry.ExtraPoisonId)
            text += " poisoned";
        if (!cEntry.BrewedPotion.IsEmpty())
            text += " brewed";
    }
    return text.empty() ? "nothing" : text;
}

/**
 * Count every item in an offer, stacks added up.
 *
 * @param acOffer The offer.
 * @return The number of items.
 */
int64_t CountItems(const TradeOffer& acOffer) noexcept
{
    int64_t count = 0;
    for (const Inventory::Entry& cEntry : acOffer.Entries)
        count += cEntry.Count;
    return count;
}
} // namespace

/**
 * Run one "trade ..." script line: invite, answer, offer, accept, cancel, resume, or set how the next exchange steps go.
 *
 * @param acArgs The line's words after "trade".
 * @return True: a trade line never waits; one it cannot read is logged and skipped.
 */
bool Bot::RunTradeCommand(const std::vector<std::string>& acArgs) noexcept
{
    const std::string cVerb = acArgs.empty() ? std::string{} : acArgs[0];

    // "trade invite other|<player id>": ask a player to trade, as the player list's Trade button does.
    if (cVerb == "invite" && acArgs.size() > 1)
    {
        TradeInviteRequest request{};
        if (acArgs[1] == "other")
        {
            for (const KnownPlayer& cPlayer : m_players)
            {
                if (cPlayer.PlayerId != m_playerId)
                    request.PlayerId = cPlayer.PlayerId;
            }
        }
        else
            request.PlayerId = static_cast<uint32_t>(std::atoi(acArgs[1].c_str()));
        // A new invitation starts a new trade: the one known before is done, even if its end was lost with a connection.
        m_trade.TradeId = 0;
        SendMsg(request);
        spdlog::info("[script] Trade: asked player {} to trade", request.PlayerId);
        return true;
    }

    // "trade accept" / "trade decline": answer the last invitation.
    if (cVerb == "accept" || cVerb == "decline")
    {
        // An accepted invitation starts a new trade too, for the same reason; a decline starts none.
        if (cVerb == "accept")
            m_trade.TradeId = 0;
        TradeAnswerRequest answer{};
        answer.InviterId = m_trade.InviterId;
        answer.Accept = cVerb == "accept";
        SendMsg(answer);
        spdlog::info("[script] Trade: {} player {}'s invitation", cVerb == "accept" ? "accepted" : "declined", answer.InviterId);
        return true;
    }

    // "trade offer <base>:<count>[:tempered|enchanted|poisoned|worn|quest] ..." or "trade offer clear": the whole offer.
    if (cVerb == "offer")
    {
        TradeOfferRequest request{};
        request.TradeId = m_trade.TradeId;
        for (size_t i = 1; i < acArgs.size() && acArgs[i] != "clear"; ++i)
        {
            uint32_t baseId = 0;
            Inventory::Entry entry{};
            std::string mark;
            if (!BotParse::ParseStack(acArgs[i], baseId, entry.Count, mark))
            {
                spdlog::error("[script] Trade: cannot read the stack '{}'", acArgs[i]);
                return true;
            }
            entry.BaseId = Skyrim(baseId);
            if (!ApplyMark(mark, m_skyrimModId, entry))
            {
                spdlog::error("[script] Trade: unknown mark '{}'", mark);
                return true;
            }
            request.Offer.Entries.push_back(entry);
        }
        SendMsg(request);
        spdlog::info("[script] Trade: offered {} in trade {}", DescribeOffer(request.Offer), request.TradeId);
        return true;
    }

    // "trade confirm [stale]" / "trade unconfirm": accept both offers at the revision seen, or one older, or take it back.
    if (cVerb == "confirm" || cVerb == "unconfirm")
    {
        const bool cStale = acArgs.size() > 1 && acArgs[1] == "stale";
        TradeConfirmRequest request{};
        request.TradeId = m_trade.TradeId;
        request.Revision = cStale && m_trade.Revision > 0 ? m_trade.Revision - 1 : m_trade.Revision;
        request.Confirmed = cVerb == "confirm";
        SendMsg(request);
        spdlog::info("[script] Trade: {} trade {} at revision {}", request.Confirmed ? "accepted" : "took back", request.TradeId, request.Revision);
        return true;
    }

    if (cVerb == "cancel")
    {
        TradeCancelRequest request{};
        request.TradeId = m_trade.TradeId;
        SendMsg(request);
        spdlog::info("[script] Trade: cancelled trade {}", request.TradeId);
        return true;
    }

    // "trade step1 ok|fail|hold <seconds>|vanish": how this bot does the next take-out step.
    if (cVerb == "step1" && acArgs.size() > 1)
    {
        const std::string& cMode = acArgs[1];
        float holdSeconds = 0.f;
        if (cMode == "hold" && (acArgs.size() < 3 || !BotParse::ParseFloat(acArgs[2], holdSeconds)))
        {
            spdlog::error("[script] Trade: step1 hold needs its seconds; the mode is unchanged");
            return true;
        }
        if (cMode == "ok")
            m_trade.TakeOutMode = TradeScript::TakeOut::kReport;
        else if (cMode == "fail")
            m_trade.TakeOutMode = TradeScript::TakeOut::kFail;
        else if (cMode == "hold")
            m_trade.TakeOutMode = TradeScript::TakeOut::kHold;
        else if (cMode == "vanish")
            m_trade.TakeOutMode = TradeScript::TakeOut::kVanish;
        else
        {
            spdlog::error("[script] Trade: unknown step1 mode '{}'", cMode);
            return true;
        }
        m_trade.HoldSeconds = holdSeconds;
        spdlog::info("[script] Trade: the next take-out goes '{}'", cMode);
        return true;
    }

    // "trade step2 ok|vanish": how this bot does the next receive step.
    if (cVerb == "step2" && acArgs.size() > 1)
    {
        m_trade.ReceiveMode = acArgs[1] == "vanish" ? TradeScript::Receive::kVanish : TradeScript::Receive::kApply;
        spdlog::info("[script] Trade: the next receive goes '{}'", acArgs[1]);
        return true;
    }

    // "trade resume": after a reconnect, ask what became of the exchange this bot took part in.
    if (cVerb == "resume")
    {
        TradeResumeRequest request{};
        request.Token = m_trade.Token;
        SendMsg(request);
        spdlog::info("[script] Trade: resuming token {:X}", request.Token);
        return true;
    }

    spdlog::error("[script] Trade: cannot read the trade line '{}'", cVerb);
    return true;
}

/**
 * Handle a trade message from the server: an invitation, a trade's state, an exchange step or a trade's end.
 *
 * @param acMessage The message.
 * @return True when it was a trade message.
 */
bool Bot::HandleTradeMessage(const ServerMessage& acMessage) noexcept
{
    const auto cOpcode = acMessage.GetOpcode();
    if (cOpcode == NotifyTradeInvite::Opcode)
    {
        const auto& cInvite = static_cast<const NotifyTradeInvite&>(acMessage);
        m_trade.InviterId = cInvite.InviterId;
        ++m_trade.Invitations;
        spdlog::info("Trade: asked to trade by player {}, {} ms to answer", cInvite.InviterId, cInvite.ExpiresInMs);
        return true;
    }

    if (cOpcode == NotifyTradeState::Opcode)
    {
        const auto& cState = static_cast<const NotifyTradeState&>(acMessage);
        m_trade.TradeId = cState.TradeId;
        m_trade.Revision = cState.Revision;
        m_trade.PartnerOffer = cState.PartnerOffer;
        m_trade.OwnConfirmed = cState.OwnConfirmed;
        m_trade.PartnerConfirmed = cState.PartnerConfirmed;
        spdlog::info("Trade: trade {} at revision {}: we offer {}, they offer {}, accepted {}/{}", cState.TradeId, cState.Revision, DescribeOffer(cState.OwnOffer),
                     DescribeOffer(cState.PartnerOffer), cState.OwnConfirmed ? "yes" : "no", cState.PartnerConfirmed ? "yes" : "no");
        return true;
    }

    if (cOpcode == NotifyTradeHandOver::Opcode)
    {
        const auto& cStep = static_cast<const NotifyTradeHandOver&>(acMessage);
        m_trade.Token = cStep.Token;
        spdlog::info("Trade: exchange step {} of trade {} with {}", static_cast<int>(cStep.Step), cStep.TradeId, DescribeOffer(cStep.Items));
        if (cStep.Step == HandOverStep::kTakeOut)
        {
            // The mode is for the next take-out only.
            const TradeScript::TakeOut cMode = std::exchange(m_trade.TakeOutMode, TradeScript::TakeOut::kReport);
            if (cMode == TradeScript::TakeOut::kVanish)
            {
                spdlog::info("Trade: vanishing before reporting the take-out");
                m_phase = Phase::Detached;
                Close();
            }
            else if (cMode == TradeScript::TakeOut::kHold)
                m_trade.ReportDue = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(m_trade.HoldSeconds));
            else
                ReportHandOver(cMode == TradeScript::TakeOut::kFail ? HandOverReport::kTakeOutFailed : HandOverReport::kTakenOut);
            return true;
        }

        if (cStep.Step == HandOverStep::kReceive && m_trade.ReceiveMode == TradeScript::Receive::kVanish)
        {
            spdlog::info("Trade: vanishing before applying the receive step");
            m_trade.ReceiveMode = TradeScript::Receive::kApply;
            m_phase = Phase::Detached;
            Close();
            return true;
        }

        if (cStep.Step == HandOverStep::kReceive)
        {
            ++m_trade.Received;
            m_trade.LastReceived = cStep.Items;
            spdlog::info("Trade: received {}", DescribeOffer(cStep.Items));
        }
        else
        {
            ++m_trade.GivenBack;
            spdlog::info("Trade: given back our own items");
        }
        ReportHandOver(HandOverReport::kApplied);
        return true;
    }

    if (cOpcode == NotifyTradeEnd::Opcode)
    {
        const auto& cEnd = static_cast<const NotifyTradeEnd&>(acMessage);
        ++m_trade.Ends[DescribeTradeEnd(cEnd.Reason)];
        if (cEnd.TradeId == m_trade.TradeId)
            m_trade.TradeId = 0;
        spdlog::info("Trade: trade {} with player {} ended: {}", cEnd.TradeId, cEnd.PartnerId, DescribeTradeEnd(cEnd.Reason));
        return true;
    }
    return false;
}

/**
 * Check a trade condition for "waitfor" and "expect".
 *
 * @param acArgs The condition's words, its name first.
 * @param aOutWhy Receives what the bot saw, for the log.
 * @return Whether it holds; nothing when the words are not a trade condition or cannot be read.
 */
std::optional<bool> Bot::EvaluateTrade(const std::vector<std::string>& acArgs, std::string& aOutWhy) const noexcept
{
    const std::string& cWhat = acArgs[0];

    // "tradeopen": a trade is open or exchanging.
    if (cWhat == "tradeopen")
    {
        aOutWhy = fmt::format("trade {}", m_trade.TradeId);
        return m_trade.TradeId != 0;
    }

    // "tradeend <reason words joined by _>": a trade ended for that reason at least once, such as "tradeend partner_left".
    if (cWhat == "tradeend" && acArgs.size() > 1)
    {
        std::string reason = acArgs[1];
        std::replace(reason.begin(), reason.end(), '_', ' ');
        const auto cIt = m_trade.Ends.find(reason);
        const uint32_t cTimes = cIt == m_trade.Ends.end() ? 0 : cIt->second;
        aOutWhy = fmt::format("{} trade(s) ended '{}'", cTimes, reason);
        return cTimes > 0;
    }

    // "tradeconfirmed self|partner": that side accepted the current revision.
    if (cWhat == "tradeconfirmed" && acArgs.size() > 1)
    {
        const bool cSelf = acArgs[1] == "self";
        aOutWhy = fmt::format("we {}, they {}", m_trade.OwnConfirmed ? "accepted" : "did not", m_trade.PartnerConfirmed ? "accepted" : "did not");
        return cSelf ? m_trade.OwnConfirmed : m_trade.PartnerConfirmed;
    }

    // "<counter> <op> <n>": tradeinvites, tradereceived, tradegivenback, tradepartneritems, traderevision.
    if (acArgs.size() < 3)
        return std::nullopt;
    float wanted = 0.f;
    if (!BotParse::ParseFloat(acArgs[2], wanted))
        return std::nullopt;

    float value = 0.f;
    if (cWhat == "tradeinvites")
        value = static_cast<float>(m_trade.Invitations);
    else if (cWhat == "tradereceived")
        value = static_cast<float>(m_trade.Received);
    else if (cWhat == "tradegivenback")
        value = static_cast<float>(m_trade.GivenBack);
    else if (cWhat == "tradepartneritems")
        value = static_cast<float>(CountItems(m_trade.PartnerOffer));
    else if (cWhat == "traderevision")
        value = static_cast<float>(m_trade.Revision);
    else
        return std::nullopt;

    aOutWhy = fmt::format("{} is {}; last received {}", cWhat, value, DescribeOffer(m_trade.LastReceived));
    return BotParse::Compare(acArgs[1], value, wanted);
}

/**
 * Send a held take-out report once its hold has passed.
 */
void Bot::StepTrade() noexcept
{
    if (!m_trade.ReportDue || Clock::now() < *m_trade.ReportDue)
        return;
    m_trade.ReportDue.reset();
    ReportHandOver(HandOverReport::kTakenOut);
}

/**
 * Report how this bot did the current exchange step.
 *
 * @param aReport What it did.
 */
void Bot::ReportHandOver(const HandOverReport aReport) noexcept
{
    TradeHandOverReport report{};
    report.Token = m_trade.Token;
    report.Report = aReport;
    SendMsg(report);
    spdlog::info("Trade: reported {} for token {:X}", static_cast<int>(aReport), report.Token);
}
