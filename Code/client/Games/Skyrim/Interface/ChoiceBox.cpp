#include <Games/Skyrim/Interface/ChoiceBox.h>

#include <Games/Skyrim/Interface/ChoiceBoxButton.h>
#include <Games/Skyrim/Interface/IMenu.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Helpers/ReadableMemory.h>
#include <World.h>

#include <array>
#include <chrono>
#include <mutex>

namespace
{
//! A closed box the game never answered (a loading screen closes every menu): forgotten once the menu has been shut this long.
constexpr auto kGoneUnanswered = std::chrono::seconds(2);

//! Our open box, if any: its ticket, its answer, the function the game calls for it, how many buttons it has, and when it was shown.
struct OpenBox
{
    bool Open{};
    uint64_t Ticket{};
    ChoiceBox::Answer OnAnswer;
    const void* pCallback{};
    uint32_t ButtonCount{};
    std::chrono::steady_clock::time_point ShownAt{};
};

// Never held while calling into the game: the game's UI thread takes it from the box's callback, perhaps under the UI's own locks.
std::mutex s_lock;
OpenBox s_box;
uint64_t s_lastTicket = 0;

/**
 * Hand an answer to the main loop, where the caller's code runs.
 *
 * @param aAnswer The answer to call.
 * @param aButton The button pressed.
 */
void DeliverOnMainLoop(ChoiceBox::Answer aAnswer, const uint32_t aButton) noexcept
{
    if (aAnswer)
        World::Get().GetRunner().Queue([cAnswer = std::move(aAnswer), aButton] { cAnswer(aButton); });
}

/**
 * Take the open box's answer for a ticket, closing the box; an old ticket (a box closed since) gets nothing.
 *
 * @param aTicket The box's ticket; 0 for whichever of ours is open.
 * @param aButtonCount Filled with how many buttons the box had.
 * @return The answer to call; empty when the box is no longer ours.
 */
ChoiceBox::Answer TakeAnswer(const uint64_t aTicket, uint32_t& aButtonCount) noexcept
{
    std::scoped_lock lock(s_lock);
    if (!s_box.Open || (aTicket && s_box.Ticket != aTicket))
        return {};
    s_box.Open = false;
    aButtonCount = s_box.ButtonCount;
    return std::move(s_box.OnAnswer);
}

#ifdef SKYRIMVR
//! The game's list of message boxes waiting or shown (a BSTArray of MessageBoxData*), the one shown last in it,
//! and its handler for a press on the shown box's button, which answers the box, takes it off the list and closes or shows the next.
//! SkyrimVR 1.4.15, read from the handler at +0x8D8840 (no address library id); offsets from the game's image.
constexpr uintptr_t kBoxListData = 0x3013AC8;
constexpr uintptr_t kBoxListCount = 0x3013AD8;
constexpr uintptr_t kButtonPressHandler = 0x8D8840;
//! MessageBoxData's callback (CommonLibVR, MessageBoxData.h), and the function the game's OldMessageBoxCallback wraps.
constexpr size_t kBoxCallback = 0x40;
constexpr size_t kBoxDataSize = 0x50;
constexpr size_t kWrappedFunction = 0x10;
constexpr size_t kWrapperSize = 0x18;

//! The parts of Scaleform's FxDelegateArgs the press handler reads: its handler (the menu) at +0x18, its arguments at +0x28.
struct PressArgs
{
    uint8_t ResponseId[0x18]{};
    void* pHandler{};
    void* pMovie{};
    const void* pArguments{};
    uint32_t ArgumentCount{};
    uint32_t Pad{};
};
static_assert(offsetof(PressArgs, pHandler) == 0x18 && offsetof(PressArgs, pArguments) == 0x28);

//! A Scaleform GFxValue holding a number: the handler reads the number at +0x10.
struct NumberValue
{
    void* pObjectInterface{};
    uint32_t Type{};
    uint32_t Pad{};
    double Number{};
};
static_assert(offsetof(NumberValue, Number) == 0x10);

//! The game's message call takes a plain function, given the button pressed (ChoiceBoxButton), and wraps it in its OldMessageBoxCallback.
//! A plain function carries no context, so each box gets one of these functions in turn, and the function's slot holds its box's ticket:
//! a box pressed late (one closed while it was not shown) answers only its own ticket, never a newer box.
using TButtonFunction = void (*)(uint8_t aMessage);
constexpr uint32_t kSlotCount = 8;
//! Each slot's box ticket; guarded by s_lock.
std::array<uint64_t, kSlotCount> s_slotTickets{};

/**
 * Pass the game's answer to the box a slot holds.
 *
 * @param aSlot The slot of the function the game called.
 * @param aMessage The game's value for the button (ChoiceBoxButton).
 */
void AnswerFromGame(const uint32_t aSlot, const uint8_t aMessage) noexcept
{
    uint64_t ticket = 0;
    {
        std::scoped_lock lock(s_lock);
        ticket = s_slotTickets[aSlot];
    }
    uint32_t buttonCount = 0;
    ChoiceBox::Answer answer = ticket ? TakeAnswer(ticket, buttonCount) : ChoiceBox::Answer{};
    const uint32_t cButton = ChoiceBoxButton::FromGameMessage(aMessage, buttonCount);
    spdlog::info("ChoiceBox: the game answered with {}: button {}{}", aMessage, cButton, answer ? "" : " (the box was no longer ours)");
    DeliverOnMainLoop(std::move(answer), cButton);
}

/**
 * The function the game calls for a box in one slot.
 *
 * @param aMessage The game's value for the button.
 */
template <uint32_t TSlot> void OnGameButton(const uint8_t aMessage)
{
    AnswerFromGame(TSlot, aMessage);
}

//! One function per slot.
constexpr std::array<TButtonFunction, kSlotCount> kButtonFunctions{&OnGameButton<0>, &OnGameButton<1>, &OnGameButton<2>, &OnGameButton<3>,
                                                                   &OnGameButton<4>, &OnGameButton<5>, &OnGameButton<6>, &OnGameButton<7>};

/**
 * Make and queue a box through the game's own call for its message boxes (CreateMessage, as Debug.MessageBox uses it).
 *
 * @param acText The text.
 * @param acButtons One or two buttons' labels.
 * @param apFunction The function the game calls with the button pressed.
 * @return False when the game's call is missing.
 */
bool CreateGameMessage(const std::string& acText, const std::vector<std::string>& acButtons, const TButtonFunction apFunction) noexcept
{
    // The buttons' labels come as a list ended by a null: without the null the game reads on into whatever follows (a crash).
    using TCreateMessage = void(const char*, TButtonFunction, uint32_t, uint32_t, uint32_t, ...);
    POINTER_SKYRIMSE(TCreateMessage, s_createMessage, 51420, 51420);
    if (!s_createMessage.Get())
        return false;
    // The same three numbers the game's Debug.MessageBox passes.
    const char* const cpEnd = nullptr;
    if (acButtons.size() > 1)
        s_createMessage.Get()(acText.c_str(), apFunction, 0, 4, 10, acButtons[0].c_str(), acButtons[1].c_str(), cpEnd);
    else
        s_createMessage.Get()(acText.c_str(), apFunction, 0, 4, 10, acButtons[0].c_str(), cpEnd);
    return true;
}

/**
 * The game's list of message boxes, waiting or shown.
 *
 * @param aCount Filled with how many boxes it holds.
 * @return The boxes, the one shown last; null when the list cannot be read.
 */
const uint8_t* const* BoxList(uint32_t& aCount) noexcept
{
    const auto cBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    aCount = *reinterpret_cast<const uint32_t*>(cBase + kBoxListCount);
    auto* const* ppBoxes = *reinterpret_cast<const uint8_t* const* const*>(cBase + kBoxListData);
    if (aCount == 0 || !ppBoxes || !ReadableMemory::IsReadable(ppBoxes, aCount * sizeof(void*)))
        return nullptr;
    return ppBoxes;
}

/**
 * Tell whether a box of the game's list calls a given function with its answer.
 *
 * @param apBox The box (MessageBoxData).
 * @param apFunction The function.
 * @return True when the box's callback wraps that function.
 */
bool BoxCalls(const uint8_t* apBox, const void* apFunction) noexcept
{
    if (!apBox || !ReadableMemory::IsReadable(apBox, kBoxDataSize))
        return false;
    const auto* pWrapper = *reinterpret_cast<const uint8_t* const*>(apBox + kBoxCallback);
    return pWrapper && ReadableMemory::IsReadable(pWrapper, kWrapperSize) && *reinterpret_cast<const void* const*>(pWrapper + kWrappedFunction) == apFunction;
}

/**
 * Tell whether a box calling a given function is still in the game's list, shown or waiting.
 *
 * @param apFunction The box's function.
 * @return True while the game still holds that box.
 */
bool IsInBoxList(const void* apFunction) noexcept
{
    uint32_t count = 0;
    const uint8_t* const* ppBoxes = BoxList(count);
    for (uint32_t i = 0; ppBoxes && i < count; ++i)
        if (BoxCalls(ppBoxes[i], apFunction))
            return true;
    return false;
}

/**
 * Press a button of the box the game shows, through the game's own handler, when that box is the one calling a function.
 * A box of ours that is not the one shown (a game box in front of it) is never pressed: the game's box would get the press.
 *
 * @param apCallback The function of the box to press.
 * @param aButton The button's index, from 0.
 * @return False when that box is not the one shown.
 */
bool PressShownButton(const void* apCallback, const uint32_t aButton) noexcept
{
    IMenu* pMenu = UI::FindOpenMenu(BSFixedString("MessageBoxMenu"));
    if (!pMenu || !apCallback)
        return false;
    uint32_t count = 0;
    const uint8_t* const* ppBoxes = BoxList(count);
    if (!ppBoxes)
        return false;
    if (!BoxCalls(ppBoxes[count - 1], apCallback))
        return false;

    NumberValue button{};
    button.Type = 3;
    button.Number = static_cast<double>(aButton);
    PressArgs args{};
    args.pHandler = pMenu;
    args.pArguments = &button;
    args.ArgumentCount = 1;
    using THandler = void(PressArgs*);
    reinterpret_cast<THandler*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + kButtonPressHandler)(&args);
    return true;
}
#endif

/**
 * Tell whether the game shows a message box now.
 *
 * @return True while MessageBoxMenu is open.
 */
bool IsMessageBoxMenuOpen() noexcept
{
    return UI::FindOpenMenu(BSFixedString("MessageBoxMenu")) != nullptr;
}

/**
 * The callback of our box, while it waits.
 *
 * @param aTicket The box's ticket; 0 for whichever of ours waits.
 * @return The callback; null when that box no longer waits.
 */
const void* CallbackOf(const uint64_t aTicket) noexcept
{
    std::scoped_lock lock(s_lock);
    return s_box.Open && (!aTicket || s_box.Ticket == aTicket) ? s_box.pCallback : nullptr;
}

/**
 * Forget our box when the game closed it without an answer (a loading screen, or the game closing every menu):
 * the message box menu is shut and the game's list no longer holds the box.
 *
 * @param aMenuOpen Whether MessageBoxMenu is open now.
 */
void ForgetUnansweredBox(const bool aMenuOpen) noexcept
{
    const void* pCallback = CallbackOf(0);
    if (!pCallback || aMenuOpen)
        return;
#ifdef SKYRIMVR
    if (IsInBoxList(pCallback))
        return;
#endif
    std::scoped_lock lock(s_lock);
    if (s_box.Open && s_box.pCallback == pCallback && std::chrono::steady_clock::now() - s_box.ShownAt > kGoneUnanswered)
    {
        spdlog::info("ChoiceBox: the box closed without an answer; forgotten");
        s_box.Open = false;
        s_box.OnAnswer = {};
    }
}
} // namespace

namespace ChoiceBox
{
/**
 * Open a box with a text and buttons.
 *
 * @param acText The text above the buttons.
 * @param acButtons The buttons' labels, one or two (the game's message call takes no more).
 * @param aAnswer Called once with the button pressed; never when the box is closed by Close.
 * @return The box's ticket; 0 when no box could open (one of ours is open already, the game's UI is not ready, or this is the flat build).
 */
uint64_t Show(const std::string& acText, const std::vector<std::string>& acButtons, Answer aAnswer) noexcept
{
#ifdef SKYRIMVR
    if (acButtons.empty() || acButtons.size() > 2 || !UI::Get())
        return 0;
    ForgetUnansweredBox(IsMessageBoxMenuOpen());

    uint64_t ticket = 0;
    TButtonFunction pFunction = nullptr;
    {
        std::scoped_lock lock(s_lock);
        if (s_box.Open)
            return 0;
        ticket = ++s_lastTicket;
        const uint32_t cSlot = static_cast<uint32_t>(ticket % kSlotCount);
        s_slotTickets[cSlot] = ticket;
        pFunction = kButtonFunctions[cSlot];
        s_box = OpenBox{true, ticket, std::move(aAnswer), reinterpret_cast<const void*>(pFunction), static_cast<uint32_t>(acButtons.size()), std::chrono::steady_clock::now()};
    }

    if (!CreateGameMessage(acText, acButtons, pFunction))
    {
        spdlog::warn("ChoiceBox: the game's message box call is missing; '{}' not asked", acText);
        uint32_t unused = 0;
        TakeAnswer(ticket, unused);
        return 0;
    }
    spdlog::info("ChoiceBox: asked '{}' with {} buttons", acText, acButtons.size());
    return ticket;
#else
    return 0;
#endif
}

/**
 * Tell whether one of our boxes is open, waiting for its answer.
 *
 * @return True while it waits.
 */
bool IsOpen() noexcept
{
    ForgetUnansweredBox(IsMessageBoxMenuOpen());
    std::scoped_lock lock(s_lock);
    return s_box.Open;
}

/**
 * Tell whether a given box of ours is still open, waiting for its answer.
 *
 * @param aTicket The box's ticket, from Show.
 * @return True while that box waits; false once answered, closed, or lost to a loading screen.
 */
bool IsOpen(const uint64_t aTicket) noexcept
{
    ForgetUnansweredBox(IsMessageBoxMenuOpen());
    std::scoped_lock lock(s_lock);
    return s_box.Open && s_box.Ticket == aTicket;
}

/**
 * Close a box of ours without an answer, as when its question no longer stands; another box is left alone.
 * When it is the box shown, its last button ("no") is pressed through the game, which closes it properly; its answer is not called.
 * A box of ours not shown yet (behind a game box) stays queued, and pressing it later does nothing.
 *
 * @param aTicket The box's ticket, from Show.
 */
void Close(const uint64_t aTicket) noexcept
{
    const void* pCallback = aTicket ? CallbackOf(aTicket) : nullptr;
    uint32_t buttonCount = 0;
    if (!pCallback || !TakeAnswer(aTicket, buttonCount))
        return;
#ifdef SKYRIMVR
    const bool cPressed = PressShownButton(pCallback, buttonCount ? buttonCount - 1 : 0);
    spdlog::info("ChoiceBox: closed without an answer{}", cPressed ? "" : "; it was not the box shown, so it stays until pressed");
#endif
}

/**
 * Press a button of our open box through the game, as the player would: for the test rig.
 * The answer comes through the game's own call to the box's callback.
 *
 * @param aButton The button's index, from 0.
 * @return False when none of ours is the box shown.
 */
bool AnswerForTest(const uint32_t aButton) noexcept
{
#ifdef SKYRIMVR
    const void* pCallback = CallbackOf(0);
    if (!pCallback || !PressShownButton(pCallback, aButton))
        return false;
    spdlog::info("ChoiceBox: button {} pressed by the test rig", aButton);
    return true;
#else
    return false;
#endif
}
} // namespace ChoiceBox
