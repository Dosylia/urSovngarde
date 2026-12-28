#include <Services/CurseGiftService.h>

#include <World.h>
#include <Utils.h>

#include <Events/UpdateEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>

#include <Messages/CurseGiftRequest.h>
#include <Messages/CursesToGiveRequest.h>
#include <Messages/NotifyCurseGift.h>
#include <Messages/NotifyCursesToGive.h>

#include <Services/OverlayService.h>
#include <Services/PartyService.h>
#include <Services/TransportService.h>

#include <PlayerCharacter.h>
#include <Forms/TESForm.h>

namespace
{
// Skyrim.esm's DiseaseSanguinareVampiris: the disease a vampire's bite passes on.
constexpr uint32_t cSanguinareVampiris = 0xB8780;
// Dawnguard.esm's DLC1VampireChange: the Vampire Lord power.
constexpr uint32_t cVampireLordPower = 0x200283B;
// Skyrim.esm's WerewolfChange: the Beast Form power.
constexpr uint32_t cBeastFormPower = 0x92C48;
// How often the player's curses are read again: a gift, a quest, a cure or a death shows in the menus within that time.
constexpr std::chrono::seconds cReportInterval{1};

/**
 * Find the spell form that carries a curse.
 *
 * @param aFormId The spell's form id.
 * @return The spell, or null when the game has no such form or it is not a spell.
 */
TESForm* FindCurseSpell(const uint32_t aFormId) noexcept
{
    TESForm* pForm = TESForm::GetById(aFormId);
    return pForm && pForm->formType == FormType::Spell ? pForm : nullptr;
}

/**
 * Find the spell a curse gives the receiver.
 *
 * @param aKind The curse.
 * @return The form id of the disease or power it gives; 0 for an unknown curse.
 */
uint32_t SpellOfCurse(const CurseGift aKind) noexcept
{
    switch (aKind)
    {
    case CurseGift::kVampireBite: return cSanguinareVampiris;
    case CurseGift::kVampireLordBite: return cVampireLordPower;
    case CurseGift::kWerewolfBlood: return cBeastFormPower;
    case CurseGift::kCount: break;
    }
    return 0;
}

/**
 * Say what an ask's end means, in words for the asker.
 *
 * @param aStep How the ask ended.
 * @return A short phrase that follows the other player's name.
 */
const char* DescribeEnd(const CurseGiftStep aStep) noexcept
{
    switch (aStep)
    {
    case CurseGiftStep::kDeclined: return "said no";
    case CurseGiftStep::kCannotGive: return "has no such curse to pass on";
    case CurseGiftStep::kTurnedOff: return "cannot be asked: the server does not allow passing curses";
    case CurseGiftStep::kTooFar: return "is too far away; stand next to them";
    case CurseGiftStep::kAlreadyAsked: return "cannot be asked yet: your last ask still waits";
    case CurseGiftStep::kNotAvailable: return "is not here";
    // Never the end of an ask that failed.
    case CurseGiftStep::kAsk:
    case CurseGiftStep::kAccepted:
    case CurseGiftStep::kCount: break;
    }
    return "did not answer";
}
} // namespace

/**
 * Listen for the server's curse messages, the game's updates, and the start and end of the connection.
 *
 * @param aWorld The client's world.
 * @param aDispatcher Where the client's events and the server's messages arrive.
 * @param aTransport The connection to the server.
 */
CurseGiftService::CurseGiftService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_curseGiftConnection(aDispatcher.sink<NotifyCurseGift>().connect<&CurseGiftService::OnNotifyCurseGift>(this))
    , m_cursesToGiveConnection(aDispatcher.sink<NotifyCursesToGive>().connect<&CurseGiftService::OnNotifyCursesToGive>(this))
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&CurseGiftService::OnUpdate>(this))
    , m_connectedConnection(aDispatcher.sink<ConnectedEvent>().connect<&CurseGiftService::OnConnected>(this))
    , m_disconnectedConnection(aDispatcher.sink<DisconnectedEvent>().connect<&CurseGiftService::OnDisconnected>(this))
{
}

/**
 * Ask another player for a curse, from the menu's player list.
 * Nothing is sent when this player may not take it; the player is told why.
 *
 * @param aGiverId Player id of the player asked.
 * @param aKind The curse asked for; an unknown value is ignored.
 */
void CurseGiftService::Ask(const uint32_t aGiverId, const CurseGift aKind) noexcept
{
    if (aKind >= CurseGift::kCount)
        return;

    const auto cNow = Clock::now();
    if (m_ownAsk && cNow < m_ownAsk->Until)
    {
        Utils::ShowModHudMessage(String("still waiting for ") + NameOf(m_ownAsk->GiverId) + " to answer your last ask");
        return;
    }

    const auto cRefusal = CurseState::CheckReceive(aKind, ReadCurses());
    if (cRefusal != CurseState::Refusal::kNone)
    {
        spdlog::info("CurseGift: not asking player {} for {}: {}", aGiverId, CurseGiftName(aKind), CurseState::Describe(cRefusal));
        Utils::ShowModHudMessage(String("you cannot take ") + CurseGiftName(aKind) + ": " + CurseState::Describe(cRefusal));
        return;
    }

    m_ownAsk = OwnAsk{aGiverId, aKind, cNow + cCurseAskWait};
    SendStep(aGiverId, aKind, CurseGiftStep::kAsk);
    spdlog::info("CurseGift: asked player {} for {}", aGiverId, CurseGiftName(aKind));
    Utils::ShowModHudMessage(String("you asked ") + NameOf(aGiverId) + " for " + CurseGiftName(aKind));
}

/**
 * Answer another player's ask, from the menu's player list.
 *
 * @param aAskerId Player id of the asker.
 * @param aKind The curse they asked for.
 * @param aAccept True to give it, false to refuse.
 */
void CurseGiftService::Answer(const uint32_t aAskerId, const CurseGift aKind, const bool aAccept) noexcept
{
    const auto cAsk = m_asksHere.find(aAskerId);
    if (cAsk == m_asksHere.end() || cAsk->second != aKind)
        return;
    m_asksHere.erase(cAsk);
    HideAskInMenu(aAskerId);

    // The player may have been cured since the ask came.
    CurseGiftStep step = aAccept ? CurseGiftStep::kAccepted : CurseGiftStep::kDeclined;
    if (aAccept && !CurseState::CanGive(aKind, ReadCurses()))
        step = CurseGiftStep::kCannotGive;

    SendStep(aAskerId, aKind, step);
    spdlog::info("CurseGift: answered player {}'s ask for {}: {}", aAskerId, CurseGiftName(aKind), DescribeCurseGiftStep(step));
    if (step == CurseGiftStep::kAccepted)
        Utils::ShowModHudMessage(String("you gave ") + NameOf(aAskerId) + " " + CurseGiftName(aKind));
    else if (step == CurseGiftStep::kCannotGive)
        Utils::ShowModHudMessage(String("you no longer have ") + CurseGiftName(aKind) + " to give");
}

/**
 * Act on the server's word: an ask for this player's curse, or the answer to this player's own ask.
 *
 * @param acMessage The server's message.
 */
void CurseGiftService::OnNotifyCurseGift(const NotifyCurseGift& acMessage) noexcept
{
    if (acMessage.Kind >= CurseGift::kCount)
        return;

    const bool cOwnAsk = m_ownAsk && m_ownAsk->GiverId == acMessage.PlayerId && m_ownAsk->Kind == acMessage.Kind;
    if (acMessage.Step == CurseGiftStep::kAsk)
        TakeAsk(acMessage.PlayerId, acMessage.Kind);
    else if (acMessage.Step == CurseGiftStep::kAccepted && cOwnAsk)
        ReceiveCurse(acMessage.PlayerId, acMessage.Kind);
    else if (cOwnAsk)
        TellAskEnded(acMessage.PlayerId, acMessage.Kind, acMessage.Step);
    else if (acMessage.Step == CurseGiftStep::kNotAvailable)
    {
        // This player's answer came after the ask ran out on the server, or after the asker left.
        spdlog::info("CurseGift: the ask of player {} for {} no longer waits on the server", acMessage.PlayerId, CurseGiftName(acMessage.Kind));
        Utils::ShowModHudMessage(String("the ask of ") + NameOf(acMessage.PlayerId) + " no longer waits");
    }
    else
        spdlog::info("CurseGift: player {} sent '{}' about an ask this player did not make; ignored", acMessage.PlayerId, DescribeCurseGiftStep(acMessage.Step));
}

/**
 * Show in the menu which curses another player can pass on now.
 *
 * @param acMessage The server's message.
 */
void CurseGiftService::OnNotifyCursesToGive(const NotifyCursesToGive& acMessage) noexcept
{
    spdlog::info("CurseGift: player {} can pass on: {}", acMessage.PlayerId, DescribeCurseGiftSet(acMessage.Curses));
    ShowCursesToGiveInMenu(acMessage.PlayerId, acMessage.Curses);
}

/**
 * Once a second, report what this player's curses allow (ReportCurses).
 *
 * @param acEvent Unused.
 */
void CurseGiftService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextReport)
        return;

    m_nextReport = cNow + cReportInterval;
    ReportCurses();
}

/**
 * Have the next report tell the server and the menu again: the server starts each connection knowing nothing of this player's curses.
 *
 * @param acEvent Unused.
 */
void CurseGiftService::OnConnected(const ConnectedEvent&) noexcept
{
    m_toGiveSent = 0;
    m_toTakeShown.reset();
}

/**
 * Forget every ask, which the server forgets too.
 *
 * @param acEvent Unused.
 */
void CurseGiftService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_ownAsk.reset();
    for (const auto& [askerId, kind] : m_asksHere)
        HideAskInMenu(askerId);
    m_asksHere.clear();
}

/**
 * Read from the game which curses this player carries.
 *
 * @return What the player carries; nothing when there is no player.
 */
CurseState::Curses CurseGiftService::ReadCurses() const noexcept
{
    CurseState::Curses curses{};
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return curses;

    curses.VampireLord = pPlayer->IsVampireLord() || pPlayer->HasSpell(FindCurseSpell(cVampireLordPower));
    curses.Vampire = curses.VampireLord || Actor::IsVampireRace(pPlayer->race);
    curses.Werewolf = pPlayer->IsWerewolf() || pPlayer->HasSpell(FindCurseSpell(cBeastFormPower));
    curses.Sanguinare = pPlayer->HasSpell(FindCurseSpell(cSanguinareVampiris));
    curses.Dead = pPlayer->IsDead();
    return curses;
}

/**
 * Tell the server which curses this player can pass on, and the menu which ones this player may take, each when it changed.
 */
void CurseGiftService::ReportCurses() noexcept
{
    if (!m_transport.IsOnline())
        return;

    const CurseState::Curses cCurses = ReadCurses();
    const CurseGiftSet cToGive = CurseState::CursesToGive(cCurses);
    if (cToGive != m_toGiveSent)
    {
        CursesToGiveRequest request{};
        request.Curses = cToGive;
        m_transport.Send(request);
        m_toGiveSent = cToGive;
        spdlog::info("CurseGift: this player can now pass on: {}", DescribeCurseGiftSet(cToGive));
    }

    const CurseGiftSet cToTake = CurseState::CursesToTake(cCurses);
    if (cToTake != m_toTakeShown && ShowCursesToTakeInMenu(cToTake))
        m_toTakeShown = cToTake;
}

/**
 * Keep an ask for this player's curse for the menu, or answer it at once when this player has no such curse.
 *
 * @param aAskerId Player id of the asker.
 * @param aKind The curse asked for.
 */
void CurseGiftService::TakeAsk(const uint32_t aAskerId, const CurseGift aKind) noexcept
{
    if (!CurseState::CanGive(aKind, ReadCurses()))
    {
        spdlog::info("CurseGift: player {} asks for {}, which this player does not have; told so", aAskerId, CurseGiftName(aKind));
        SendStep(aAskerId, aKind, CurseGiftStep::kCannotGive);
        return;
    }

    m_asksHere[aAskerId] = aKind;
    ShowAskInMenu(aAskerId, aKind);
    spdlog::info("CurseGift: player {} asks for {}; waiting for this player's answer in the menu", aAskerId, CurseGiftName(aKind));
    Utils::ShowModHudMessage(NameOf(aAskerId) + " asks for " + CurseGiftName(aKind) + "; answer in the player list");
}

/**
 * Give this player the curse the giver agreed to pass on, when this player asked for it and may still take it.
 *
 * @param aGiverId Player id of the giver.
 * @param aKind The curse.
 */
void CurseGiftService::ReceiveCurse(const uint32_t aGiverId, const CurseGift aKind) noexcept
{
    m_ownAsk.reset();
    const String cGiver = NameOf(aGiverId);

    // The player may have changed since asking: a cure, another gift, a death.
    const auto cRefusal = CurseState::CheckReceive(aKind, ReadCurses());
    if (cRefusal != CurseState::Refusal::kNone)
    {
        spdlog::info("CurseGift: player {} gave {}, but this player cannot take it now: {}", aGiverId, CurseGiftName(aKind), CurseState::Describe(cRefusal));
        Utils::ShowModHudMessage(cGiver + " agreed, but you cannot take " + CurseGiftName(aKind) + ": " + CurseState::Describe(cRefusal));
        return;
    }

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cSpellId = SpellOfCurse(aKind);
    TESForm* pSpell = FindCurseSpell(cSpellId);
    const bool cAdded = pPlayer && pSpell && pPlayer->AddSpell(pSpell);
    const char* pOutcome = "added";
    if (!pSpell)
        pOutcome = "not found in this game";
    else if (!cAdded)
        pOutcome = "not added by the game";
    spdlog::info("CurseGift: player {} gave {}; spell {:X} {}", aGiverId, CurseGiftName(aKind), cSpellId, pOutcome);
    if (!cAdded)
    {
        Utils::ShowModHudMessage(cGiver + " agreed, but the game did not give you " + CurseGiftName(aKind));
        return;
    }

    if (aKind == CurseGift::kVampireBite)
        Utils::ShowModHudMessage(cGiver + " bit you: Sanguinare Vampiris will make you a vampire in three days unless cured");
    else
        Utils::ShowModHudMessage(cGiver + " gave you " + CurseGiftName(aKind));
}

/**
 * Tell this player how their ask ended, when it did not end in the curse.
 *
 * @param aGiverId Player id of the player asked.
 * @param aKind The curse.
 * @param aStep How it ended.
 */
void CurseGiftService::TellAskEnded(const uint32_t aGiverId, const CurseGift aKind, const CurseGiftStep aStep) noexcept
{
    m_ownAsk.reset();
    spdlog::info("CurseGift: the ask to player {} for {} ended: {}", aGiverId, CurseGiftName(aKind), DescribeCurseGiftStep(aStep));
    Utils::ShowModHudMessage(NameOf(aGiverId) + " " + DescribeEnd(aStep));
}

/**
 * Send the server a step about a curse.
 *
 * @param aOtherId Player id of the other player.
 * @param aKind The curse.
 * @param aStep The step.
 */
void CurseGiftService::SendStep(const uint32_t aOtherId, const CurseGift aKind, const CurseGiftStep aStep) noexcept
{
    CurseGiftRequest request{};
    request.PlayerId = aOtherId;
    request.Kind = aKind;
    request.Step = aStep;
    m_transport.Send(request);
}

/**
 * Show an ask in the asker's row of the menu's player list, with the buttons to give or refuse.
 *
 * @param aAskerId Player id of the asker.
 * @param aKind The curse asked for.
 */
void CurseGiftService::ShowAskInMenu(const uint32_t aAskerId, const CurseGift aKind) const noexcept
{
    OverlayApp* pOverlay = m_world.GetOverlayService().GetOverlayApp();
    if (!pOverlay)
        return;

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, static_cast<int>(aAskerId));
    pArguments->SetInt(1, static_cast<int>(aKind));
    pOverlay->ExecuteAsync("curseGiftAsked", pArguments);
}

/**
 * Take an ask away from the asker's row of the menu's player list.
 *
 * @param aAskerId Player id of the asker.
 */
void CurseGiftService::HideAskInMenu(const uint32_t aAskerId) const noexcept
{
    OverlayApp* pOverlay = m_world.GetOverlayService().GetOverlayApp();
    if (!pOverlay)
        return;

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, static_cast<int>(aAskerId));
    pOverlay->ExecuteAsync("curseGiftEnded", pArguments);
}

/**
 * Tell the menu which curses another player can pass on: its row offers the asks for those this player may take.
 *
 * @param aPlayerId Player id of the other player.
 * @param aCurses The curses.
 */
void CurseGiftService::ShowCursesToGiveInMenu(const uint32_t aPlayerId, const CurseGiftSet aCurses) const noexcept
{
    OverlayApp* pOverlay = m_world.GetOverlayService().GetOverlayApp();
    if (!pOverlay)
        return;

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, static_cast<int>(aPlayerId));
    pArguments->SetInt(1, aCurses);
    pOverlay->ExecuteAsync("cursesToGive", pArguments);
}

/**
 * Tell the menu which curses this player may take: no row offers an ask for another one.
 *
 * @param aCurses The curses.
 * @return False when there is no menu to tell.
 */
bool CurseGiftService::ShowCursesToTakeInMenu(const CurseGiftSet aCurses) const noexcept
{
    OverlayApp* pOverlay = m_world.GetOverlayService().GetOverlayApp();
    if (!pOverlay)
        return false;

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, aCurses);
    pOverlay->ExecuteAsync("cursesToTake", pArguments);
    return true;
}

/**
 * Find another player's name.
 *
 * @param aPlayerId Player id.
 * @return The name, or "another player" when it is not known here.
 */
String CurseGiftService::NameOf(const uint32_t aPlayerId) const noexcept
{
    return m_world.GetPartyService().GetPlayerName(aPlayerId, "another player");
}
