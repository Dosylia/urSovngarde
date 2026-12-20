#pragma once

#include <cstdint>
#include <optional>

/**
 * When a copy of a character in one game differs from what its owner's game shows: dead in one and alive in the other, far apart, or at another health.
 * Each game reports every character it has loaded on the same marks of the server's clock, so two reports taken at one mark describe one moment.
 * Plain values in and out, so the unit tests check it without a server (DriftService applies it).
 */
namespace DriftRules
{
/** Two reports taken further apart than this, in milliseconds, are not one moment. */
constexpr uint64_t kSameMomentMs = 500;

/** How far behind its owner a copy plays at most, in milliseconds (the client's playback delay): a moving copy trails by its speed times this. */
constexpr uint64_t kPlaybackLagMs = 250;

/** A still copy further than this from its owner's place, across the ground, in game units (about four metres), is elsewhere. */
constexpr float kPlaceApart = 256.f;

/** A copy's health off its owner's by more than this many points, and by more than kHealthApartShare of it, is another health. */
constexpr float kHealthApartPoints = 10.f;

/** The share of the owner's health a copy's may be off by, with kHealthApartPoints. */
constexpr float kHealthApartShare = 0.1f;

/** An open drift ends only inside this share of the limits, so a value hovering at a limit does not open and end it over and over. */
constexpr float kEndInsideShare = 0.75f;

/** Differences seen this many reports in a row open a drift, and as many agreeing reports end it: one late report is not a drift. */
constexpr uint8_t kReportsToChange = 2;

/** What one game shows of a character at one report. */
struct Sample
{
    bool Dead{};
    float X{};
    float Y{};
    float Z{};
    float Health{};
    //! When the game took the report, on the server's clock in milliseconds; 0 when unknown.
    uint64_t Tick{};
    //! How fast it moved there up to this report, in game units a second, across the ground.
    float Speed{};
};

/** How a copy differs from its owner's character, one bit for each way. */
enum Kind : uint8_t
{
    kLife = 1,
    kPlace = 2,
    kHealth = 4,
};

/** What one comparison found. */
struct Finding
{
    //! The ways it differs (Kind bits); 0 when it agrees.
    uint8_t Kinds{};
    //! How far the copy is from the owner's place across the ground.
    float Distance{};
    //! How far apart the places could be with the owner's speed alone.
    float Allowed{};
};

/**
 * Work out how fast a character moved between two reports of one game.
 *
 * @param acBefore The earlier report.
 * @param acNow The later report.
 * @return Game units a second across the ground; 0 when the reports have no time between them.
 */
float SpeedBetween(const Sample& acBefore, const Sample& acNow) noexcept;

/**
 * Compare a copy with its owner's character, when both reports describe one moment.
 *
 * @param acOwner What the owner's game shows, with its speed.
 * @param acCopy What the other game shows.
 * @param aOpen Whether a drift is open for this copy: it then ends only inside kEndInsideShare of the limits.
 * @return What differs; nothing when the reports are not one moment or a sender gave no time.
 */
std::optional<Finding> Compare(const Sample& acOwner, const Sample& acCopy, bool aOpen) noexcept;

/** A copy's run of agreeing or differing reports, and whether a drift is open. */
struct Streak
{
    //! Differing reports in a row, up to kReportsToChange.
    uint8_t Differing{};
    //! Agreeing reports in a row, up to kReportsToChange.
    uint8_t Agreeing{};
    //! Whether a drift is open.
    bool Open{};
};

/** What one more report did to a streak. */
enum class Change : uint8_t
{
    kNone,
    kOpened,
    kClosed,
};

/**
 * Count one more comparison into a copy's streak.
 *
 * @param aStreak The streak, updated.
 * @param aDiffers Whether this comparison found a difference.
 * @return Whether a drift opened or closed with it.
 */
Change Step(Streak& aStreak, bool aDiffers) noexcept;

/**
 * Name the ways a finding differs, for the log.
 *
 * @param aKinds Kind bits.
 * @return "life", "place", "health" joined by commas; "none" for 0.
 */
const char* DescribeKinds(uint8_t aKinds) noexcept;
} // namespace DriftRules
