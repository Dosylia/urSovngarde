#pragma once

#include <AuditKinds.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

/**
 * The sync audit's book: for each kind, subject and game, whether a difference is open, and what each minute and the session came to.
 * Each kind has its own watch, so a long difference of one kind never hides a new difference of another.
 * Plain values in and out, so the unit tests check it without a server (AuditService and DriftService feed it).
 */
namespace AuditLedger
{
/** What one comparison found. */
enum class Verdict : uint8_t
{
    kAgrees,
    kDiffers,
    //! It differs, and that is a decision (a quest one player does not share, a map weather): counted, and the watch left as it was.
    kOnPurpose,
};

/** What one more comparison did to a watch. */
enum class Change : uint8_t
{
    kNone,
    kOpened,
    kClosed,
};

/** How many comparisons in a row open and close a difference of one kind. */
struct Rule
{
    uint8_t ToOpen = 2;
    uint8_t ToClose = 2;
};

/**
 * Find the rule of a kind: two reports open and close by default; weather changes slowly in a game, so it waits longer.
 *
 * @param aKind The kind (AuditKinds::Kind).
 * @return Its rule.
 */
Rule RuleOf(uint16_t aKind) noexcept;

/** What one kind came to over a minute or a session. */
struct Totals
{
    uint64_t Compared{};
    uint64_t Agreed{};
    uint64_t Differed{};
    uint64_t OnPurpose{};
    uint32_t Opened{};
    uint32_t Closed{};
    //! The longest a difference of this kind stayed open, closed or not, in milliseconds.
    uint64_t LongestOpenMs{};
    //! Events seen by every game that should have seen them.
    uint64_t EventsInAll{};
    //! Events some game that should have seen them did not.
    uint64_t EventsMissed{};
    //! Events some game saw and refused: an attack its copy would not play, a projectile it did not launch.
    uint64_t EventsRefused{};
    //! Of the events seen by more than one game: the sum and the largest gap between the first and last sighting.
    uint64_t EventGapSumMs{};
    uint64_t EventGapMostMs{};
    uint64_t EventsTimed{};
    //! Of the events compared by measure (impacts): how many, and the sum and the largest distance from the one that counts, in centimetres.
    uint64_t Measured{};
    uint64_t ApartSumCm{};
    uint64_t ApartMostCm{};
};

/** A difference that was open when its watch was forgotten. */
struct Forgotten
{
    uint16_t Kind{};
    uint64_t Subject{};
    uint32_t Game{};
    uint64_t OpenForMs{};
};

/** The book itself. */
class Book
{
public:
    /**
     * Count one comparison of a kind for a subject in a game, and open or close its difference.
     *
     * @param aKind The kind.
     * @param aSubject What was compared.
     * @param aGame The game compared, by player id.
     * @param aVerdict What the comparison found.
     * @param aNowMs Now, in milliseconds.
     * @return Whether a difference opened or closed with it.
     */
    Change Note(uint16_t aKind, uint64_t aSubject, uint32_t aGame, Verdict aVerdict, uint64_t aNowMs) noexcept;

    /**
     * Tell how long a difference has been open.
     *
     * @param aKind The kind.
     * @param aSubject What was compared.
     * @param aGame The game, by player id.
     * @param aNowMs Now, in milliseconds.
     * @return The milliseconds since it opened, at least 1; 0 when none is open.
     */
    uint64_t OpenForMs(uint16_t aKind, uint64_t aSubject, uint32_t aGame, uint64_t aNowMs) const noexcept;

    /**
     * Count one matched event: seen by every game that should have seen it, or missed by some.
     *
     * @param aKind The kind.
     * @param aMissed Whether a game that should have seen it did not.
     * @param aGapMs Between the first and the last sighting, when more than one game saw it.
     * @param aTimed Whether more than one game saw it, so the gap means something.
     * @param aRefused Whether a game that saw it refused it.
     */
    void NoteEvent(uint16_t aKind, bool aMissed, uint64_t aGapMs, bool aTimed, bool aRefused = false) noexcept;

    /**
     * Count one event compared by measure across the games that saw it, as an impact's point: agreed or differed, and how far apart.
     *
     * @param aKind The kind.
     * @param aAgreed Whether the games agreed.
     * @param aApartCm The farthest a game's measure lay from the one that counts, in centimetres.
     */
    void NoteMeasured(uint16_t aKind, bool aAgreed, uint64_t aApartCm) noexcept;

    /**
     * Count how far apart two games were in a comparison already counted (Note, NoteMeasured).
     *
     * @param aKind The kind.
     * @param aApartCm The distance, in centimetres.
     */
    void NoteApart(uint16_t aKind, uint64_t aApartCm) noexcept;

    /**
     * Forget the watches not compared since a moment: the subject unloaded, changed hands or is gone.
     *
     * @param aBeforeMs Watches last compared before this are forgotten.
     * @param aNowMs Now, in milliseconds.
     * @return The differences still open among them.
     */
    std::vector<Forgotten> ForgetNotComparedSince(uint64_t aBeforeMs, uint64_t aNowMs) noexcept;

    /**
     * Forget one game's watches, as when its player leaves.
     *
     * @param aGame The game, by player id.
     * @param aNowMs Now, in milliseconds.
     * @return The differences still open among them.
     */
    std::vector<Forgotten> ForgetGame(uint32_t aGame, uint64_t aNowMs) noexcept;

    /**
     * Forget one subject's watch of a kind in a game, as when that game takes the character over.
     *
     * @param aKind The kind.
     * @param aSubject The subject.
     * @param aGame The game, by player id.
     * @param aNowMs Now, in milliseconds.
     * @return The difference, when one was open.
     */
    std::vector<Forgotten> Forget(uint16_t aKind, uint64_t aSubject, uint32_t aGame, uint64_t aNowMs) noexcept;

    /**
     * Count the differences open now, by kind.
     *
     * @param aKind The kind.
     * @return How many are open.
     */
    uint32_t OpenNow(uint16_t aKind) const noexcept;

    /**
     * Read what a kind came to this minute.
     *
     * @param aKind The kind.
     * @return Its totals.
     */
    const Totals& Minute(uint16_t aKind) const noexcept;

    /**
     * Read what a kind came to this session.
     *
     * @param aKind The kind.
     * @return Its totals.
     */
    const Totals& Session(uint16_t aKind) const noexcept;

    //! Start a new minute.
    void EndMinute() noexcept;

    //! Start a new session: every watch and total is dropped.
    void EndSession() noexcept;

    //! The most subjects watched at once, in all games: past it a comparison is counted and opens no difference, so a game that invents subjects is cut.
    static constexpr size_t kMostWatches = 50000;

private:
    struct Watch
    {
        uint8_t Differing{};
        uint8_t Agreeing{};
        bool Open{};
        uint64_t OpenedAtMs{};
        uint64_t LastComparedMs{};
    };

    struct Key
    {
        uint16_t Kind{};
        uint64_t Subject{};
        uint32_t Game{};

        /**
         * Tell whether two keys name one watch.
         *
         * @param acRhs The other key.
         * @return True when kind, subject and game are the same.
         */
        bool operator==(const Key& acRhs) const noexcept { return Kind == acRhs.Kind && Subject == acRhs.Subject && Game == acRhs.Game; }
    };

    struct KeyHash
    {
        /**
         * Mix a watch's key into one number.
         *
         * @param acKey The key.
         * @return Its hash.
         */
        size_t operator()(const Key& acKey) const noexcept;
    };

    /**
     * Count a difference's time open into both totals of its kind, once it closes or is forgotten.
     *
     * @param aKind The kind.
     * @param aOpenForMs How long it was open.
     */
    void CountOpenTime(uint16_t aKind, uint64_t aOpenForMs) noexcept;

    /**
     * Forget the watches a test picks, saying which were open.
     *
     * @param aPick Whether a watch goes.
     * @param aNowMs Now, in milliseconds.
     * @return The differences still open among them.
     */
    template <class TPick> std::vector<Forgotten> ForgetWhere(TPick&& aPick, uint64_t aNowMs) noexcept;

    std::unordered_map<Key, Watch, KeyHash> m_watches;
    std::array<Totals, AuditKinds::kCount> m_minute{};
    std::array<Totals, AuditKinds::kCount> m_session{};
};

/**
 * Write one kind's totals as a line a tool reads: "kind=npc-place compared=120 ...".
 *
 * @param aKind The kind.
 * @param acTotals Its totals.
 * @param aOpenNow How many of its differences are open now.
 * @return The line, without the "Audit:" lead.
 */
std::string FormatTotals(uint16_t aKind, const Totals& acTotals, uint32_t aOpenNow) noexcept;
} // namespace AuditLedger
