#include "AuditLedger.h"

#include <algorithm>

namespace AuditLedger
{
namespace
{
/**
 * Find a kind's place in the totals: an id this build does not know counts as none.
 *
 * @param aKind The kind.
 * @return Its index.
 */
size_t IndexOf(const uint16_t aKind) noexcept
{
    return aKind < AuditKinds::kCount ? aKind : AuditKinds::kNone;
}

/**
 * Count the milliseconds since a moment, 0 when the clock stepped back past it.
 *
 * @param aNowMs Now.
 * @param aSinceMs The moment.
 * @return The milliseconds between.
 */
uint64_t ElapsedMs(const uint64_t aNowMs, const uint64_t aSinceMs) noexcept
{
    return aNowMs > aSinceMs ? aNowMs - aSinceMs : 0;
}

/**
 * Count one comparison into a kind's totals.
 *
 * @param aTotals The totals, updated.
 * @param aVerdict What the comparison found.
 */
void CountVerdict(Totals& aTotals, const Verdict aVerdict) noexcept
{
    ++aTotals.Compared;
    if (aVerdict == Verdict::kAgrees)
        ++aTotals.Agreed;
    else if (aVerdict == Verdict::kDiffers)
        ++aTotals.Differed;
    else
        ++aTotals.OnPurpose;
}
} // namespace

/**
 * Find the rule of a kind: two reports open and close by default; weather changes slowly in a game, so it waits longer.
 *
 * @param aKind The kind (AuditKinds::Kind).
 * @return Its rule.
 */
Rule RuleOf(const uint16_t aKind) noexcept
{
    switch (aKind)
    {
    // A weather change fades in over seconds, and a member's game takes it only when it is told.
    case AuditKinds::kWeather: return Rule{5, 2};
    // A copy is made a moment after its spawn, and a loading screen can hold it longer.
    case AuditKinds::kNpcMissing: return Rule{3, 2};
    // A piece's model loads a moment after it is put on, at its own time in each game.
    case AuditKinds::kNpcDressed:
    case AuditKinds::kNpcWeaponShown:
    case AuditKinds::kPlayerDressed: return Rule{3, 2};
    // A player's copy is made, dressed, armed and laid down a moment after its player.
    case AuditKinds::kPlayerShown:
    case AuditKinds::kPlayerWorn:
    case AuditKinds::kPlayerHeld:
    case AuditKinds::kPlayerGrip:
    case AuditKinds::kPlayerHealth:
    case AuditKinds::kPlayerLook:
    case AuditKinds::kPlayerDown: return Rule{3, 2};
    // A stage's objectives follow it, and each game runs the stage at its own time.
    case AuditKinds::kQuestObjectives: return Rule{5, 2};
    // A copy's scene waits for its owner's lines and actions, and a held stage, so its phase trails by seconds.
    case AuditKinds::kScene: return Rule{4, 2};
    // A member's game takes the leader's war, a door or a container a report or two later: the leader's war is read every 2 s, a cell's objects come after its entry.
    case AuditKinds::kDoorOpen:
    case AuditKinds::kObjectLock:
    case AuditKinds::kContainerContents:
    case AuditKinds::kHoldOwner:
    case AuditKinds::kWarObjective:
    case AuditKinds::kSwitchedOff:
    case AuditKinds::kGroundItems: return Rule{3, 2};
    // A pillar follows the other games 3 s after it differs, turns up to twice, and its gate and lock follow after it.
    case AuditKinds::kPuzzlePiece: return Rule{8, 2};
    default: return Rule{};
    }
}

/**
 * Mix a watch's key into one number.
 *
 * @param acKey The key.
 * @return Its hash.
 */
size_t Book::KeyHash::operator()(const Key& acKey) const noexcept
{
    uint64_t hash = acKey.Subject * 0x9E3779B97F4A7C15ull;
    hash ^= (static_cast<uint64_t>(acKey.Kind) << 48) ^ acKey.Game;
    return static_cast<size_t>(hash ^ (hash >> 31));
}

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
Change Book::Note(const uint16_t aKind, const uint64_t aSubject, const uint32_t aGame, const Verdict aVerdict, const uint64_t aNowMs) noexcept
{
    CountVerdict(m_minute[IndexOf(aKind)], aVerdict);
    CountVerdict(m_session[IndexOf(aKind)], aVerdict);

    const Rule cRule = RuleOf(aKind);
    const Key cKey{aKind, aSubject, aGame};
    if (m_watches.size() >= kMostWatches && !m_watches.contains(cKey))
        return Change::kNone;
    Watch& watch = m_watches[cKey];
    watch.LastComparedMs = aNowMs;
    // A difference on purpose neither opens a difference nor ends one: the watch stays as it was.
    if (aVerdict == Verdict::kOnPurpose)
        return Change::kNone;
    if (aVerdict == Verdict::kDiffers)
    {
        watch.Agreeing = 0;
        if (watch.Differing < cRule.ToOpen)
            ++watch.Differing;
        if (watch.Open || watch.Differing < cRule.ToOpen)
            return Change::kNone;
        watch.Open = true;
        watch.OpenedAtMs = aNowMs;
        ++m_minute[IndexOf(aKind)].Opened;
        ++m_session[IndexOf(aKind)].Opened;
        return Change::kOpened;
    }

    watch.Differing = 0;
    if (watch.Agreeing < cRule.ToClose)
        ++watch.Agreeing;
    if (!watch.Open || watch.Agreeing < cRule.ToClose)
        return Change::kNone;
    watch.Open = false;
    ++m_minute[IndexOf(aKind)].Closed;
    ++m_session[IndexOf(aKind)].Closed;
    CountOpenTime(aKind, ElapsedMs(aNowMs, watch.OpenedAtMs));
    return Change::kClosed;
}

/**
 * Tell how long a difference has been open.
 *
 * @param aKind The kind.
 * @param aSubject What was compared.
 * @param aGame The game, by player id.
 * @param aNowMs Now, in milliseconds.
 * @return The milliseconds since it opened; 0 when none is open.
 */
uint64_t Book::OpenForMs(const uint16_t aKind, const uint64_t aSubject, const uint32_t aGame, const uint64_t aNowMs) const noexcept
{
    const auto cIt = m_watches.find(Key{aKind, aSubject, aGame});
    return cIt != m_watches.end() && cIt->second.Open ? std::max<uint64_t>(ElapsedMs(aNowMs, cIt->second.OpenedAtMs), 1) : 0;
}

/**
 * Count one matched event: seen by every game that should have seen it, or missed by some.
 *
 * @param aKind The kind.
 * @param aMissed Whether a game that should have seen it did not.
 * @param aGapMs Between the first and the last sighting, when more than one game saw it.
 * @param aTimed Whether more than one game saw it, so the gap means something.
 * @param aRefused Whether a game that saw it refused it.
 */
void Book::NoteEvent(const uint16_t aKind, const bool aMissed, const uint64_t aGapMs, const bool aTimed, const bool aRefused) noexcept
{
    for (Totals* pTotals : {&m_minute[IndexOf(aKind)], &m_session[IndexOf(aKind)]})
    {
        if (aRefused)
            ++pTotals->EventsRefused;
        if (aMissed)
            ++pTotals->EventsMissed;
        else
            ++pTotals->EventsInAll;
        if (!aTimed)
            continue;
        ++pTotals->EventsTimed;
        pTotals->EventGapSumMs += aGapMs;
        pTotals->EventGapMostMs = std::max(pTotals->EventGapMostMs, aGapMs);
    }
}

/**
 * Count one event compared by measure across the games that saw it, as an impact's point: agreed or differed, and how far apart.
 *
 * @param aKind The kind.
 * @param aAgreed Whether the games agreed.
 * @param aApartCm The farthest a game's measure lay from the one that counts, in centimetres.
 */
void Book::NoteMeasured(const uint16_t aKind, const bool aAgreed, const uint64_t aApartCm) noexcept
{
    for (Totals* pTotals : {&m_minute[IndexOf(aKind)], &m_session[IndexOf(aKind)]})
    {
        ++pTotals->Compared;
        ++(aAgreed ? pTotals->Agreed : pTotals->Differed);
    }
    NoteApart(aKind, aApartCm);
}

/**
 * Count how far apart two games were in a comparison already counted (Note, NoteMeasured).
 *
 * @param aKind The kind.
 * @param aApartCm The distance, in centimetres.
 */
void Book::NoteApart(const uint16_t aKind, const uint64_t aApartCm) noexcept
{
    for (Totals* pTotals : {&m_minute[IndexOf(aKind)], &m_session[IndexOf(aKind)]})
    {
        ++pTotals->Measured;
        pTotals->ApartSumCm += aApartCm;
        pTotals->ApartMostCm = std::max(pTotals->ApartMostCm, aApartCm);
    }
}

/**
 * Forget the watches a test picks, saying which were open.
 *
 * @param aPick Whether a watch goes.
 * @param aNowMs Now, in milliseconds.
 * @return The differences still open among them.
 */
template <class TPick> std::vector<Forgotten> Book::ForgetWhere(TPick&& aPick, const uint64_t aNowMs) noexcept
{
    std::vector<Forgotten> forgotten;
    for (auto it = m_watches.begin(); it != m_watches.end();)
    {
        if (!aPick(it->first, it->second))
        {
            ++it;
            continue;
        }
        if (it->second.Open)
        {
            const uint64_t cOpenForMs = ElapsedMs(aNowMs, it->second.OpenedAtMs);
            forgotten.push_back(Forgotten{it->first.Kind, it->first.Subject, it->first.Game, cOpenForMs});
            CountOpenTime(it->first.Kind, cOpenForMs);
        }
        it = m_watches.erase(it);
    }
    return forgotten;
}

/**
 * Forget the watches not compared since a moment: the subject unloaded, changed hands or is gone.
 *
 * @param aBeforeMs Watches last compared before this are forgotten.
 * @param aNowMs Now, in milliseconds.
 * @return The differences still open among them.
 */
std::vector<Forgotten> Book::ForgetNotComparedSince(const uint64_t aBeforeMs, const uint64_t aNowMs) noexcept
{
    return ForgetWhere([aBeforeMs](const Key&, const Watch& acWatch) { return acWatch.LastComparedMs < aBeforeMs; }, aNowMs);
}

/**
 * Forget one game's watches, as when its player leaves.
 *
 * @param aGame The game, by player id.
 * @param aNowMs Now, in milliseconds.
 * @return The differences still open among them.
 */
std::vector<Forgotten> Book::ForgetGame(const uint32_t aGame, const uint64_t aNowMs) noexcept
{
    return ForgetWhere([aGame](const Key& acKey, const Watch&) { return acKey.Game == aGame; }, aNowMs);
}

/**
 * Forget one subject's watch of a kind in a game, as when that game takes the character over.
 *
 * @param aKind The kind.
 * @param aSubject The subject.
 * @param aGame The game, by player id.
 * @param aNowMs Now, in milliseconds.
 * @return The difference, when one was open.
 */
std::vector<Forgotten> Book::Forget(const uint16_t aKind, const uint64_t aSubject, const uint32_t aGame, const uint64_t aNowMs) noexcept
{
    const Key cKey{aKind, aSubject, aGame};
    return ForgetWhere([&cKey](const Key& acKey, const Watch&) { return acKey == cKey; }, aNowMs);
}

/**
 * Count the differences open now, by kind.
 *
 * @param aKind The kind.
 * @return How many are open.
 */
uint32_t Book::OpenNow(const uint16_t aKind) const noexcept
{
    uint32_t open = 0;
    for (const auto& [cKey, cWatch] : m_watches)
        if (cKey.Kind == aKind && cWatch.Open)
            ++open;
    return open;
}

/**
 * Read what a kind came to this minute.
 *
 * @param aKind The kind.
 * @return Its totals.
 */
const Totals& Book::Minute(const uint16_t aKind) const noexcept
{
    return m_minute[IndexOf(aKind)];
}

/**
 * Read what a kind came to this session.
 *
 * @param aKind The kind.
 * @return Its totals.
 */
const Totals& Book::Session(const uint16_t aKind) const noexcept
{
    return m_session[IndexOf(aKind)];
}

/**
 * Start a new minute.
 */
void Book::EndMinute() noexcept
{
    m_minute = {};
}

/**
 * Start a new session: every watch and total is dropped.
 */
void Book::EndSession() noexcept
{
    m_watches.clear();
    m_minute = {};
    m_session = {};
}

/**
 * Count a difference's time open into both totals of its kind, once it closes or is forgotten.
 *
 * @param aKind The kind.
 * @param aOpenForMs How long it was open.
 */
void Book::CountOpenTime(const uint16_t aKind, const uint64_t aOpenForMs) noexcept
{
    m_minute[IndexOf(aKind)].LongestOpenMs = std::max(m_minute[IndexOf(aKind)].LongestOpenMs, aOpenForMs);
    m_session[IndexOf(aKind)].LongestOpenMs = std::max(m_session[IndexOf(aKind)].LongestOpenMs, aOpenForMs);
}

/**
 * Write one kind's totals as a line a tool reads: "kind=npc-place compared=120 ...".
 *
 * @param aKind The kind.
 * @param acTotals Its totals.
 * @param aOpenNow How many of its differences are open now.
 * @return The line, without the "Audit:" lead.
 */
std::string FormatTotals(const uint16_t aKind, const Totals& acTotals, const uint32_t aOpenNow) noexcept
{
    std::string line = "kind=";
    line += AuditKinds::NameOf(aKind);
    const auto cAdd = [&line](const char* acpName, const uint64_t aValue)
    {
        line += ' ';
        line += acpName;
        line += '=';
        line += std::to_string(aValue);
    };
    cAdd("compared", acTotals.Compared);
    cAdd("agreed", acTotals.Agreed);
    cAdd("differed", acTotals.Differed);
    cAdd("onpurpose", acTotals.OnPurpose);
    cAdd("opened", acTotals.Opened);
    cAdd("closed", acTotals.Closed);
    cAdd("opennow", aOpenNow);
    cAdd("longestms", acTotals.LongestOpenMs);
    cAdd("events", acTotals.EventsInAll + acTotals.EventsMissed);
    cAdd("missed", acTotals.EventsMissed);
    cAdd("refused", acTotals.EventsRefused);
    cAdd("gapavgms", acTotals.EventsTimed ? acTotals.EventGapSumMs / acTotals.EventsTimed : 0);
    cAdd("gapmostms", acTotals.EventGapMostMs);
    // Only a kind compared by measure has distances.
    if (acTotals.Measured != 0)
    {
        cAdd("apartavgcm", acTotals.ApartSumCm / acTotals.Measured);
        cAdd("apartmostcm", acTotals.ApartMostCm);
    }
    return line;
}
} // namespace AuditLedger
