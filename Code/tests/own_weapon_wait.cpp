// How long this player's own weapon takes to reach the seen hand (client/Games/Skyrim/VR/OwnWeaponWait.h).

#include <catch2/catch.hpp>

#include <Games/Skyrim/VR/OwnWeaponWait.h>

namespace
{
using OwnWeaponWait::Cause;
using OwnWeaponWait::Clock;
using OwnWeaponWait::Hands;
using OwnWeaponWait::Reading;

constexpr uint32_t kSword = 0x12EB7;
constexpr uint32_t kDagger = 0x139B5;

/**
 * Make a reading at a time counted from a fixed start.
 *
 * @param aMs The time, in milliseconds from the start.
 * @param aWeapon The right-hand weapon, 0 for fists.
 * @param aState Where the hands are.
 * @param aInHand Whether the weapon hangs in the seen hand.
 * @param aSwinging Whether a swing is under way.
 * @return The reading.
 */
Reading ReadingAt(const int64_t aMs, const uint32_t aWeapon, const Hands aState, const bool aInHand, const bool aSwinging = false)
{
    Reading reading;
    reading.Weapon = aWeapon;
    reading.State = aState;
    reading.InHand = aInHand;
    reading.Swinging = aSwinging;
    reading.At = Clock::time_point{} + std::chrono::milliseconds(aMs);
    return reading;
}

/**
 * Feed readings every 100 ms with nothing changing, so that no gap ends the wait.
 *
 * @param aWatch The watch.
 * @param aFromMs The first reading's time.
 * @param aToMs The time the readings stop before.
 * @param aWeapon The right-hand weapon.
 * @param aState Where the hands are.
 * @return Whether any of them ended a wait.
 */
bool Idle(OwnWeaponWait::Watch& aWatch, const int64_t aFromMs, const int64_t aToMs, const uint32_t aWeapon, const Hands aState)
{
    bool ended = false;
    for (int64_t ms = aFromMs; ms < aToMs; ms += 100)
        ended = aWatch.Step(ReadingAt(ms, aWeapon, aState, false)).has_value() || ended;
    return ended;
}
} // namespace

TEST_CASE("the game's weapon states map to where the hands are", "[own-weapon-wait]")
{
    REQUIRE(OwnWeaponWait::HandsFromWeaponState(0) == Hands::Away);
    REQUIRE(OwnWeaponWait::HandsFromWeaponState(1) == Hands::Drawing);
    REQUIRE(OwnWeaponWait::HandsFromWeaponState(2) == Hands::Drawing);
    REQUIRE(OwnWeaponWait::HandsFromWeaponState(3) == Hands::Out);
    REQUIRE(OwnWeaponWait::HandsFromWeaponState(4) == Hands::PuttingAway);
    REQUIRE(OwnWeaponWait::HandsFromWeaponState(5) == Hands::PuttingAway);
}

TEST_CASE("a sword equipped with the fists out is timed until it is in the hand", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    REQUIRE_FALSE(watch.Step(ReadingAt(0, 0, Hands::Out, false)));
    REQUIRE_FALSE(watch.Step(ReadingAt(100, kSword, Hands::Out, false)));
    REQUIRE_FALSE(Idle(watch, 200, 3000, kSword, Hands::Out));
    REQUIRE_FALSE(watch.Step(ReadingAt(3000, kSword, Hands::Out, false, true)));
    REQUIRE_FALSE(Idle(watch, 3100, 6600, kSword, Hands::Out));
    const auto cEnded = watch.Step(ReadingAt(6600, kSword, Hands::Out, true));
    REQUIRE(cEnded);
    REQUIRE(cEnded->StartedBy == Cause::Equip);
    REQUIRE(cEnded->Reached);
    REQUIRE(cEnded->Milliseconds == 6500);
    REQUIRE(cEnded->Swings == 1);
    REQUIRE(OwnWeaponWait::WorthALine(*cEnded));
    REQUIRE_FALSE(watch.Step(ReadingAt(6700, kSword, Hands::Out, true)));
}

TEST_CASE("a weapon that never reaches the hand is reported once after the longest wait", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    watch.Step(ReadingAt(0, 0, Hands::Out, false));
    watch.Step(ReadingAt(100, kSword, Hands::Out, false));
    REQUIRE_FALSE(Idle(watch, 200, 10100, kSword, Hands::Out));
    const auto cEnded = watch.Step(ReadingAt(10100, kSword, Hands::Out, false));
    REQUIRE(cEnded);
    REQUIRE_FALSE(cEnded->Reached);
    REQUIRE(OwnWeaponWait::WorthALine(*cEnded));
    REQUIRE_FALSE(Idle(watch, 10200, 12000, kSword, Hands::Out));
}

TEST_CASE("an equip with the hands away is not timed, its draw is from its start", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    watch.Step(ReadingAt(0, 0, Hands::Away, false));
    REQUIRE_FALSE(watch.Step(ReadingAt(100, kSword, Hands::Away, false)));
    REQUIRE_FALSE(Idle(watch, 200, 1000, kSword, Hands::Away));
    REQUIRE_FALSE(watch.Step(ReadingAt(1000, kSword, Hands::Drawing, false)));
    REQUIRE_FALSE(watch.Step(ReadingAt(1100, kSword, Hands::Out, false)));
    const auto cEnded = watch.Step(ReadingAt(1200, kSword, Hands::Out, true));
    REQUIRE(cEnded);
    REQUIRE(cEnded->StartedBy == Cause::Draw);
    REQUIRE(cEnded->Milliseconds == 200);
    REQUIRE_FALSE(OwnWeaponWait::WorthALine(*cEnded));
}

TEST_CASE("a quick draw is not worth a line, a slow one is", "[own-weapon-wait]")
{
    const OwnWeaponWait::Outcome cQuick{kSword, Cause::Draw, true, 900, 0, 0};
    const OwnWeaponWait::Outcome cSlow{kSword, Cause::Draw, true, 2400, 0, 0};
    REQUIRE_FALSE(OwnWeaponWait::WorthALine(cQuick));
    REQUIRE(OwnWeaponWait::WorthALine(cSlow));
}

TEST_CASE("a wait staying put away ends without a line, and the next draw starts a new one", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    watch.Step(ReadingAt(0, 0, Hands::Out, false));
    watch.Step(ReadingAt(100, kSword, Hands::Out, false));
    REQUIRE_FALSE(Idle(watch, 200, 13000, kSword, Hands::Away));
    REQUIRE_FALSE(watch.Step(ReadingAt(13000, kSword, Hands::Drawing, false)));
    const auto cEnded = watch.Step(ReadingAt(13100, kSword, Hands::Out, true));
    REQUIRE(cEnded);
    REQUIRE(cEnded->StartedBy == Cause::Draw);
    REQUIRE(cEnded->Milliseconds == 100);
}

TEST_CASE("a wait ends without a line when the weapon changes", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    watch.Step(ReadingAt(0, 0, Hands::Out, false));
    watch.Step(ReadingAt(100, kSword, Hands::Out, false));
    REQUIRE_FALSE(watch.Step(ReadingAt(200, kDagger, Hands::Out, true)));
}

TEST_CASE("a swap to another slow weapon starts its own wait", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    watch.Step(ReadingAt(0, 0, Hands::Out, false));
    watch.Step(ReadingAt(100, kSword, Hands::Out, false));
    REQUIRE_FALSE(watch.Step(ReadingAt(200, kDagger, Hands::Out, false)));
    REQUIRE_FALSE(Idle(watch, 300, 2200, kDagger, Hands::Out));
    const auto cEnded = watch.Step(ReadingAt(2200, kDagger, Hands::Out, true));
    REQUIRE(cEnded);
    REQUIRE(cEnded->Weapon == kDagger);
    REQUIRE(cEnded->Milliseconds == 2000);
}

TEST_CASE("the game's own sheathe and draw after an equip keeps the equip's start and is counted", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    watch.Step(ReadingAt(0, 0, Hands::Out, false));
    watch.Step(ReadingAt(100, kSword, Hands::Out, false));
    REQUIRE_FALSE(watch.Step(ReadingAt(200, kSword, Hands::PuttingAway, false)));
    REQUIRE_FALSE(watch.Step(ReadingAt(300, kSword, Hands::Away, false)));
    REQUIRE_FALSE(watch.Step(ReadingAt(400, kSword, Hands::Drawing, false)));
    const auto cEnded = watch.Step(ReadingAt(500, kSword, Hands::Out, true));
    REQUIRE(cEnded);
    REQUIRE(cEnded->StartedBy == Cause::Equip);
    REQUIRE(cEnded->Milliseconds == 400);
    REQUIRE(cEnded->PutAways == 1);
}

TEST_CASE("time not watched (a menu, a load) ends the wait under way", "[own-weapon-wait]")
{
    OwnWeaponWait::Watch watch;
    watch.Step(ReadingAt(0, 0, Hands::Out, false));
    watch.Step(ReadingAt(100, kSword, Hands::Out, false));
    REQUIRE_FALSE(watch.Step(ReadingAt(25100, kSword, Hands::Out, true)));
    REQUIRE_FALSE(Idle(watch, 25200, 40000, kSword, Hands::Out));
}
