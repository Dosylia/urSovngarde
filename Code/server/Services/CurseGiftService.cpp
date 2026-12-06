#include <Services/CurseGiftService.h>

#include <World.h>
#include <GameServer.h>
#include <Setting.h>
#include <Game/PlayerPlace.h>
#include <Events/PlayerJoinEvent.h>
#include <Events/PlayerLeaveEvent.h>

#include <Messages/CurseGiftRequest.h>
#include <Messages/CursesToGiveRequest.h>
#include <Messages/NotifyCurseGift.h>
#include <Messages/NotifyCursesToGive.h>

namespace
{
Console::Setting bEnableCurseGifts{
    "Gameplay:bEnableCurseGifts", "Lets players pass vampirism or lycanthropy to each other when both agree, around the Companions and Dawnguard quests", true};

/**
 * Say how far apart the two players of an ask stand, for the server log.
 *
 * @param acCheck What the server knows about the ask.
 * @return The distance in game units, or why there is none.
 */
std::string DescribeApart(const CurseGiftRules::AskCheck& acCheck) noexcept
{
    if (!acCheck.PlacesKnown)
        return "places not known";
    if (!acCheck.SamePlace)
        return "in different places";
    return fmt::format("{:.0f} units apart", acCheck.Distance);
}

/**
 * Make the message that tells the others which curses a player can pass on.
 * It says none while the server's setting is off, so that no menu offers an ask the server would refuse.
 *
 * @param aPlayerId Player id of the player who can pass them on.
 * @param aCurses The curses that player's game named.
 * @return The message.
 */
NotifyCursesToGive MakeCursesToGiveNotice(const uint32_t aPlayerId, const CurseGiftSet aCurses) noexcept
{
    NotifyCursesToGive notify{};
    notify.PlayerId = aPlayerId;
    notify.Curses = bEnableCurseGifts ? aCurses : CurseGiftSet{};
    return notify;
}
} // namespace

/**
 * Listen for curse messages and for players who join or leave.
 *
 * @param aWorld The server's world.
 * @param aDispatcher Where the server's events and messages arrive.
 */
CurseGiftService::CurseGiftService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_curseGiftConnection(aDispatcher.sink<PacketEvent<CurseGiftRequest>>().connect<&CurseGiftService::OnCurseGift>(this))
    , m_cursesToGiveConnection(aDispatcher.sink<PacketEvent<CursesToGiveRequest>>().connect<&CurseGiftService::OnCursesToGive>(this))
    , m_joinConnection(aDispatcher.sink<PlayerJoinEvent>().connect<&CurseGiftService::OnPlayerJoin>(this))
    , m_leaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&CurseGiftService::OnPlayerLeave>(this))
{
}

/**
 * Pass an ask on to the giver, or an answer on to the asker, or tell the sender why not.
 *
 * @param acMessage The message and the player who sent it.
 */
void CurseGiftService::OnCurseGift(const PacketEvent<CurseGiftRequest>& acMessage) noexcept
{
    if (acMessage.Packet.Step == CurseGiftStep::kAsk)
        PassAsk(acMessage.pPlayer, acMessage.Packet);
    else if (CurseGiftRules::IsAnswer(acMessage.Packet.Step))
        PassAnswer(acMessage.pPlayer, acMessage.Packet);
    else
        spdlog::warn("CurseGift: player {} sent step {}, which only the server sends; ignored", acMessage.pPlayer->GetId(), static_cast<int>(acMessage.Packet.Step));
}

/**
 * Keep the curses a player can pass on now, and tell the other players.
 *
 * @param acMessage The player's set and the player who sent it.
 */
void CurseGiftService::OnCursesToGive(const PacketEvent<CursesToGiveRequest>& acMessage) noexcept
{
    Player* pPlayer = acMessage.pPlayer;
    const CurseGiftSet cCurses = acMessage.Packet.Curses & cAllCurseGifts;
    m_cursesToGive[pPlayer->GetId()] = cCurses;
    spdlog::info("CurseGift: player {} '{}' can pass on: {}", pPlayer->GetId(), pPlayer->GetUsername().c_str(), DescribeCurseGiftSet(cCurses));

    GameServer::Get()->SendToPlayers(MakeCursesToGiveNotice(pPlayer->GetId(), cCurses), pPlayer);
}

/**
 * Tell a player who joins which curses each player already there can pass on.
 *
 * @param acEvent Names the player who joined.
 */
void CurseGiftService::OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept
{
    for (const auto& [playerId, curses] : m_cursesToGive)
    {
        if (curses != 0)
            acEvent.pPlayer->Send(MakeCursesToGiveNotice(playerId, curses));
    }
}

/**
 * Drop every ask the leaving player made or was asked, and the curses they could pass on.
 *
 * @param acEvent Names the player who left.
 */
void CurseGiftService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    if (!acEvent.pPlayer)
        return;

    m_asks.Forget(acEvent.pPlayer->GetId());
    m_cursesToGive.erase(acEvent.pPlayer->GetId());
}

/**
 * Check an ask and pass it on to the giver; the asker is told when it does not go on.
 *
 * @param apAsker The player who asks.
 * @param acRequest The ask.
 */
void CurseGiftService::PassAsk(Player* apAsker, const CurseGiftRequest& acRequest) noexcept
{
    Player* pGiver = m_world.GetPlayerManager().GetById(acRequest.PlayerId);

    CurseGiftRules::AskCheck check{};
    check.Enabled = bEnableCurseGifts;
    check.AskerId = apAsker->GetId();
    check.GiverId = acRequest.PlayerId;
    check.GiverHere = pGiver != nullptr;
    check.Kind = acRequest.Kind;
    CellIdComponent askerCell{};
    CellIdComponent giverCell{};
    glm::vec3 askerAt{};
    glm::vec3 giverAt{};
    check.PlacesKnown = GetPlayerPlace(m_world, apAsker, askerCell, askerAt) && GetPlayerPlace(m_world, pGiver, giverCell, giverAt);
    if (check.PlacesKnown)
    {
        check.SamePlace = IsSamePlace(askerCell, giverCell);
        check.Distance = glm::distance(askerAt, giverAt);
    }

    CurseGiftStep step = CurseGiftRules::CheckAsk(check);
    if (step == CurseGiftStep::kAsk)
        step = m_asks.Add(check.AskerId, check.GiverId, acRequest.Kind, std::chrono::steady_clock::now());

    spdlog::info(
        "CurseGift: player {} '{}' asked player {} for {}: {} ({})", check.AskerId, apAsker->GetUsername().c_str(), check.GiverId, CurseGiftName(acRequest.Kind),
        step == CurseGiftStep::kAsk ? "passed on" : DescribeCurseGiftStep(step), DescribeApart(check));

    if (step == CurseGiftStep::kAsk)
        Tell(pGiver, check.AskerId, acRequest.Kind, CurseGiftStep::kAsk);
    else
        Tell(apAsker, check.GiverId, acRequest.Kind, step);
}

/**
 * Pass a giver's answer on to the asker, when it answers an ask that waits.
 *
 * @param apGiver The player who answers.
 * @param acRequest The answer.
 */
void CurseGiftService::PassAnswer(Player* apGiver, const CurseGiftRequest& acRequest) noexcept
{
    const uint32_t cAskerId = acRequest.PlayerId;
    Player* pAsker = m_world.GetPlayerManager().GetById(cAskerId);
    const bool cWaited = m_asks.Take(cAskerId, apGiver->GetId(), acRequest.Kind, std::chrono::steady_clock::now());
    if (!cWaited || !pAsker)
    {
        spdlog::info(
            "CurseGift: player {} '{}' {} player {}'s ask for {}, but no such ask waits; dropped", apGiver->GetId(), apGiver->GetUsername().c_str(),
            DescribeCurseGiftStep(acRequest.Step), cAskerId, CurseGiftName(acRequest.Kind));
        Tell(apGiver, cAskerId, acRequest.Kind, CurseGiftStep::kNotAvailable);
        return;
    }

    spdlog::info(
        "CurseGift: player {} '{}' {} the ask of player {} '{}' for {}", apGiver->GetId(), apGiver->GetUsername().c_str(), DescribeCurseGiftStep(acRequest.Step), cAskerId,
        pAsker->GetUsername().c_str(), CurseGiftName(acRequest.Kind));
    Tell(pAsker, apGiver->GetId(), acRequest.Kind, acRequest.Step);
}

/**
 * Send one player a step about a curse.
 *
 * @param apTo The player told.
 * @param aOtherId Player id of the other player in the exchange.
 * @param aKind The curse.
 * @param aStep What happened.
 */
void CurseGiftService::Tell(Player* apTo, const uint32_t aOtherId, const CurseGift aKind, const CurseGiftStep aStep) const noexcept
{
    NotifyCurseGift notify{};
    notify.PlayerId = aOtherId;
    notify.Kind = aKind;
    notify.Step = aStep;
    apTo->Send(notify);
}
