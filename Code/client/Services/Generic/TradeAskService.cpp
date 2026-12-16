#include <Services/TradeAskService.h>

#include <Services/MenuService.h>
#include <Services/TradeService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>

#include <Components/FormIdComponent.h>
#include <Components/PlayerComponent.h>

#include <Messages/NotifyTradeEnd.h>
#include <Messages/NotifyTradeInvite.h>
#include <Messages/NotifyTradeState.h>

#include <Games/Skyrim/Interface/ChoiceBox.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Helpers/GameScreens.h>
#include <Forms/TESForm.h>
#include <Forms/TESNPC.h>
#include <Actor.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

namespace
{
//! The game's menus during which no box of ours opens: the player is busy with them, and a box would sit behind or on top.
constexpr const char* kBusyMenus[] = {
    "InventoryMenu", "MagicMenu",    "TweenMenu",    "StatsMenu",      "Journal Menu",     "MapMenu",         "Dialogue Menu",  "BarterMenu",
    "ContainerMenu", "GiftMenu",     "MessageBoxMenu", "Sleep/Wait Menu", "Lockpicking Menu", "Book Menu",       "Crafting Menu",  "Training Menu",
    "FavoritesMenu", "Console",      "LevelUp Menu", "Loading Menu",   "Main Menu",        "RaceSex Menu",    "Tutorial Menu",
};

//! "Let's trade", the first button of the box that opens on talking to another player.
constexpr uint32_t kLetsTrade = 0;
//! "Trade", the first button of the invitation's box.
constexpr uint32_t kTrade = 0;

/**
 * Tell whether any game menu that keeps the player busy is open.
 *
 * @return True when one is.
 */
bool IsBusyMenuOpen() noexcept
{
    for (const char* pName : kBusyMenus)
        if (UI::FindOpenMenu(BSFixedString(pName)))
            return true;
    return false;
}

/**
 * A character's name as the game shows it.
 *
 * @param apActor The character.
 * @return The name; empty when it has none.
 */
std::string NameOf(const Actor* apActor) noexcept
{
    const TESNPC* pBase = apActor ? Cast<TESNPC>(apActor->baseForm) : nullptr;
    const char* pName = pBase ? pBase->fullName.value.AsAscii() : nullptr;
    return pName ? pName : "";
}
} // namespace

/**
 * Listen for invitations, their end, the frames and the connection.
 *
 * @param aWorld The client's world.
 * @param aDispatcher Where the client's events come from.
 */
TradeAskService::TradeAskService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_inviteConnection = aDispatcher.sink<NotifyTradeInvite>().connect<&TradeAskService::OnInvite>(this);
    m_stateConnection = aDispatcher.sink<NotifyTradeState>().connect<&TradeAskService::OnState>(this);
    m_endConnection = aDispatcher.sink<NotifyTradeEnd>().connect<&TradeAskService::OnEnd>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&TradeAskService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&TradeAskService::OnDisconnected>(this);
}

/**
 * Talk to another player, as activating them does: a box with their name, "Let's trade" and "Never mind".
 *
 * @param aFormId The form id of the other player's character here.
 */
void TradeAskService::Talk(const uint32_t aFormId) noexcept
{
    // A box opened in a fight would hold the player's controls until answered; the server refuses a trade in combat anyway.
    const TradeAskRule::Moment cMoment = ReadMoment();
    if (!TradeAskRule::MayTalkNow(cMoment))
    {
        spdlog::info("Trade: not talking to {:X} now (in combat {}, down {}, a game menu open {})", aFormId, cMoment.InCombat, cMoment.Down, cMoment.GameMenuOpen);
        if (cMoment.InCombat)
            Utils::ShowModHudMessage("You cannot trade in combat");
        return;
    }
    const std::string cName = NameOf(Cast<Actor>(TESForm::GetById(aFormId)));
    const uint64_t cAsked = ChoiceBox::Show(cName.empty() ? "Another player" : cName, {"Let's trade", "Never mind"}, [aFormId](const uint32_t aButton) {
        spdlog::info("Trade: talking to {:X}, the player chose {}", aFormId, aButton == kLetsTrade ? "to trade" : "never mind");
        if (aButton == kLetsTrade)
            World::Get().ctx().at<TradeService>().InviteByFormId(aFormId);
    });
    if (cAsked)
    {
        spdlog::info("Trade: talking to {:X} ('{}')", aFormId, cName);
        return;
    }
    // A box of ours already waits: this activation is a second press, and does nothing.
    if (ChoiceBox::IsOpen())
        return;
    // No box can open here (the flat build): activating asks to trade at once, as before.
    m_world.ctx().at<TradeService>().InviteByFormId(aFormId);
}

/**
 * Forget a waiting invitation the player answered elsewhere (the urSovngarde menu), closing its box.
 *
 * @param aInviterId The inviting player's server id.
 */
void TradeAskService::Answered(const uint32_t aInviterId) noexcept
{
    if (m_pending && m_pending->InviterId == aInviterId)
        DropPending();
}

/**
 * Keep a new invitation, asked on the next frame the player is free.
 *
 * @param acMessage Who asks, and for how long.
 */
void TradeAskService::OnInvite(const NotifyTradeInvite& acMessage) noexcept
{
    // A newer invitation replaces a waiting one: its box closes, the new one asks.
    DropPending();
    Pending pending{};
    pending.InviterId = acMessage.InviterId;
    pending.ExpiresAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(acMessage.ExpiresInMs);
    m_pending = pending;
}

/**
 * Forget the waiting invitation once the trade with the player who asked opened.
 *
 * @param acMessage The trade.
 */
void TradeAskService::OnState(const NotifyTradeState& acMessage) noexcept
{
    // Only the trade with the player who asked: a state of another trade leaves this invitation waiting.
    if (m_pending && m_pending->InviterId == acMessage.PartnerId)
        DropPending();
}

/**
 * Forget the waiting invitation when it ended, and tell an inviter whose invitation was declined.
 *
 * @param acMessage The trade or invitation, and why it ended.
 */
void TradeAskService::OnEnd(const NotifyTradeEnd& acMessage) noexcept
{
    if (m_pending && m_pending->InviterId == acMessage.PartnerId)
        DropPending();
    if (acMessage.TradeId == 0 && acMessage.Reason == TradeEnd::kDeclined)
        Utils::ShowModHudMessage(fmt::format("{} said not now", NameOfPlayer(acMessage.PartnerId)).c_str());
}

/**
 * Ask the waiting invitation when the player is free, or close its box when its time is up.
 *
 * @param acEvent The frame.
 */
void TradeAskService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    if (!m_pending)
        return;
    // Told in the HUD (no box here), only its time is watched; the menus need not be read each frame.
    if (m_pending->Told)
    {
        if (std::chrono::steady_clock::now() >= m_pending->ExpiresAt)
            m_pending.reset();
        return;
    }
    TradeAskRule::Moment moment = ReadMoment();
    if (moment.Expired)
    {
        spdlog::info("Trade: the invitation from player {} ran out{}", m_pending->InviterId, m_pending->Ticket ? "; its box closes" : "");
        DropPending();
        return;
    }
    if (m_pending->Ticket)
    {
        if (ChoiceBox::IsOpen(m_pending->Ticket))
            return;
        // The game closed the box unanswered (a loading screen): asked again once the player is free.
        spdlog::info("Trade: the box for player {}'s invitation went unanswered; it asks again", m_pending->InviterId);
        m_pending->Ticket = 0;
        m_pending->SaidWaiting = false;
    }
    if (TradeAskRule::MayAskNow(moment))
    {
        AskPending();
        return;
    }
    if (!m_pending->SaidWaiting)
    {
        m_pending->SaidWaiting = true;
        spdlog::info("Trade: the invitation from player {} waits (in the world {}, in combat {}, down {}, a game menu open {}, the urSovngarde menu open {})",
                     m_pending->InviterId, moment.InWorld, moment.InCombat, moment.Down, moment.GameMenuOpen, moment.OurMenuOpen);
    }
}

/**
 * Forget the waiting invitation when the connection goes.
 *
 * @param acEvent The lost connection.
 */
void TradeAskService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    DropPending();
}

/**
 * Read what the player is doing, for TradeAskRule.
 *
 * @return The moment.
 */
TradeAskRule::Moment TradeAskService::ReadMoment() const noexcept
{
    TradeAskRule::Moment moment{};
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    moment.InWorld = pPlayer && pPlayer->GetNiNode() && !GameScreens::IsLoading() && !GameScreens::IsMainMenu();
    moment.InCombat = pPlayer && pPlayer->IsInCombat();
    moment.Down = pPlayer && (pPlayer->IsDead() || pPlayer->actorState.IsBleedingOut());
    moment.GameMenuOpen = IsBusyMenuOpen();
    moment.OurMenuOpen = m_world.ctx().at<MenuService>().IsOpen();
    // Talking reads the moment too, with no invitation waiting.
    if (m_pending)
    {
        const auto cNowMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
        const auto cExpiresMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(m_pending->ExpiresAt.time_since_epoch()).count());
        moment.Expired = TradeAskRule::IsExpired(cNowMs, cExpiresMs);
    }
    return moment;
}

/**
 * Open the waiting invitation's box, or tell it in the HUD where no box can open.
 */
void TradeAskService::AskPending() noexcept
{
    const uint32_t cInviterId = m_pending->InviterId;
    const std::string cName = NameOfPlayer(cInviterId);
    // Answered, the invitation is no longer waiting: a later DropPending must not close another box of ours.
    const uint64_t cTicket = ChoiceBox::Show(fmt::format("{} wants to trade with you", cName), {"Trade", "Not now"}, [this, cInviterId](const uint32_t aButton) {
        if (m_pending && m_pending->InviterId == cInviterId)
            m_pending.reset();
        World::Get().ctx().at<TradeService>().Answer(cInviterId, aButton == kTrade);
    });
    if (cTicket)
    {
        m_pending->Ticket = cTicket;
        spdlog::info("Trade: asked whether to trade with player {} ('{}')", cInviterId, cName);
        return;
    }
    // Another box of ours is open (the player is talking to someone): asked on a later frame.
    if (ChoiceBox::IsOpen())
        return;
    // No box can open here (the flat build): the urSovngarde menu shows the invitation.
    m_pending->Told = true;
    Utils::ShowModHudMessage(fmt::format("{} wants to trade with you: open the menu to answer", cName).c_str());
}

/**
 * Forget the waiting invitation, closing its box if it is open.
 */
void TradeAskService::DropPending() noexcept
{
    if (m_pending && m_pending->Ticket)
        ChoiceBox::Close(m_pending->Ticket);
    m_pending.reset();
}

/**
 * Find another player's character name.
 *
 * @param aPlayerId The player's server id.
 * @return The name; "Another player" when their character is not here.
 */
std::string TradeAskService::NameOfPlayer(const uint32_t aPlayerId) const noexcept
{
    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    for (const auto cEntity : view)
    {
        if (view.get<PlayerComponent>(cEntity).Id != aPlayerId)
            continue;
        const std::string cName = NameOf(Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id)));
        if (!cName.empty())
            return cName;
    }
    return "Another player";
}
