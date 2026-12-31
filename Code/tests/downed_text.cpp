#include <catch2/catch.hpp>

#include <Services/DownedText.h>

TEST_CASE("The downed countdown's label goes up to the next 5 seconds", "[downed]")
{
    CHECK(DownedText::CountdownLabel(60) == "You are down: 60 s to be revived");
    CHECK(DownedText::CountdownLabel(56) == "You are down: 60 s to be revived");
    CHECK(DownedText::CountdownLabel(55) == "You are down: 55 s to be revived");
    CHECK(DownedText::CountdownLabel(1) == "You are down: 5 s to be revived");
    CHECK(DownedText::CountdownLabel(0) == "You are down: 0 s to be revived");
}

TEST_CASE("A downed body's direction is said from where the player looks", "[downed]")
{
    CHECK(std::string(DownedText::DirectionWords(10.f, 0.f)) == "ahead");
    // 20 degrees to the right: tan(20) is about 0.36.
    CHECK(std::string(DownedText::DirectionWords(10.f, 3.6f)) == "ahead");
    // 45 degrees either side.
    CHECK(std::string(DownedText::DirectionWords(10.f, 10.f)) == "ahead on your right");
    CHECK(std::string(DownedText::DirectionWords(10.f, -10.f)) == "ahead on your left");
    CHECK(std::string(DownedText::DirectionWords(0.f, -10.f)) == "on your left");
    // 135 degrees to the right.
    CHECK(std::string(DownedText::DirectionWords(-10.f, 10.f)) == "behind you on your right");
    CHECK(std::string(DownedText::DirectionWords(-10.f, 0.f)) == "behind you");
}

TEST_CASE("A downed body's place says how far, which way and which floor", "[downed]")
{
    // 2450 units is 35 m, straight to the left.
    CHECK(DownedText::PlaceWords({0.f, -2450.f, 0.f}) == "35 m on your left");
    CHECK(DownedText::PlaceWords({100.f, 0.f, 0.f}) == "right next to you");
    // A step up is not another floor.
    CHECK(DownedText::PlaceWords({100.f, 0.f, 100.f}) == "right next to you");
    CHECK(DownedText::PlaceWords({2450.f, 0.f, -100.f}) == "35 m ahead");
    // 420 units is 6 m, straight up or down.
    CHECK(DownedText::PlaceWords({0.f, 0.f, 420.f}) == "6 m above you");
    CHECK(DownedText::PlaceWords({0.f, 0.f, -420.f}) == "6 m below you");
    // 280 behind and 210 up are the sides of a triangle whose long side is 350 units, 5 m.
    CHECK(DownedText::PlaceWords({-280.f, 0.f, 210.f}) == "5 m behind you and above you");
}

TEST_CASE("The line for a downed party member says who, where and how long", "[downed]")
{
    CHECK(DownedText::WhereLine("Player 2", DownedText::Offset{0.f, -2450.f, 0.f}, 40) == "Player 2 is down, 35 m on your left, 40 s left");
    CHECK(DownedText::WhereLine("Player 2", std::nullopt, 3) == "Player 2 is down, out of sight, 3 s left");
}
