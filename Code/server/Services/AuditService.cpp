#include <Services/AuditService.h>

#include <AuditRules.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/RequestAuditReport.h>
#include <Messages/NotifyAuditAsk.h>
#include <Structs/WarState.h>

#include "Game/Player.h"

#include <Setting.h>

#include <limits>
#include <map>

extern Console::Setting<bool> bEnableSyncAudit;

namespace
{
//! How often the reports are compared; games report every 2 s.
constexpr uint64_t cPassEveryMs = 250;
//! A report waits this long at most for the other games' reports of its mark before it is compared with what is in.
constexpr uint64_t cLongestWaitForPartnersMs = 1500;
//! How often the server's own checks (NPCs shown, doubles) run.
constexpr uint64_t cWorldCheckEveryMs = 2000;
//! A watch not compared for this long is forgotten.
constexpr uint64_t cStaleAfterMs = 30000;
//! A game whose last report is older than this no longer reports.
constexpr uint64_t cReportFreshMs = 5000;
//! An event whose moment is further back than this, or further ahead than its window, is not believed.
constexpr uint64_t cOldestEventMs = 30000;
//! A game reports this long before its quests are compared with its party leader's: the stages it missed are relayed first.
constexpr uint64_t cSettleAfterPartyJoinMs = 30000;
//! The most report delays kept for one game in a minute.
constexpr size_t cMostDelays = 1000;

/**
 * Read a record's number, 0 when it has fewer.
 *
 * @param acRecord The record.
 * @param aIndex Which number.
 * @return The number.
 */
int64_t NumberOf(const AuditRecord& acRecord, const size_t aIndex) noexcept
{
    return aIndex < acRecord.Numbers.size() ? acRecord.Numbers[aIndex] : 0;
}

/**
 * Pack two of a record's numbers, a mod and a base, into one GameId.
 *
 * @param acRecord The record.
 * @param aIndex Where the mod is; the base follows it.
 * @return The packed GameId.
 */
uint64_t GameIdOf(const AuditRecord& acRecord, const size_t aIndex) noexcept
{
    return AuditKinds::PackGameId(static_cast<uint32_t>(NumberOf(acRecord, aIndex)), static_cast<uint32_t>(NumberOf(acRecord, aIndex + 1)));
}

/**
 * Tell where a character is for a door: its cell indoors, its world outdoors.
 *
 * @param acCell Its cell component.
 * @return The packed GameId of that place.
 */
uint64_t PlaceOf(const CellIdComponent& acCell) noexcept
{
    return acCell.IsInInteriorCell() ? acCell.Cell.LogFormat() : acCell.WorldSpaceId.LogFormat();
}

/**
 * Find a kind's place in the per-kind counts: an id this build does not know counts as none.
 *
 * @param aKind The kind.
 * @return Its index.
 */
size_t IndexOf(const uint16_t aKind) noexcept
{
    return aKind < AuditKinds::kCount ? aKind : AuditKinds::kNone;
}

/**
 * Copy a record's numbers into the vector the rules take.
 *
 * @param acRecord The record.
 * @return Its numbers.
 */
std::vector<int64_t> NumbersOf(const AuditRecord& acRecord) noexcept
{
    return {acRecord.Numbers.begin(), acRecord.Numbers.end()};
}

/**
 * Tell whether a game has a plugin.
 *
 * @param acPlayer The game.
 * @param aPlugin The server's id of the plugin; the mark of a form made at run time, which comes from none, counts as had.
 * @return True when it has.
 */
bool HasPlugin(const Player& acPlayer, const uint32_t aPlugin) noexcept
{
    const auto& cPlugins = acPlayer.GetModIds();
    return aPlugin == AuditKinds::kMadeAtRunTime || std::find(cPlugins.begin(), cPlugins.end(), aPlugin) != cPlugins.end();
}

/**
 * Turn a distance in game units into whole centimetres.
 *
 * @param aUnits The distance.
 * @return The centimetres.
 */
uint64_t CmOf(const int64_t aUnits) noexcept
{
    return static_cast<uint64_t>(std::llround(static_cast<double>(aUnits) * AuditRules::kCmPerUnit));
}

/**
 * Name the pieces of armour that only one of two records of what an NPC wears has, for the log.
 *
 * @param acCopy The copy's record.
 * @param acOwner Its owner's.
 * @return The words and the pieces' packed GameIds; when none can be told, that they are past those the records name.
 */
std::string NameOtherPieces(const AuditRecord& acCopy, const AuditRecord& acOwner) noexcept
{
    std::string words;
    const auto cAdd = [&words](const char* acpLabel, const std::vector<uint64_t>& acPieces)
    {
        words += acPieces.empty() ? "" : acpLabel;
        for (const uint64_t cPiece : acPieces)
            words += fmt::format(" {:X}", cPiece);
    };
    cAdd("; not there:", AuditRules::PiecesOnlyIn(NumbersOf(acOwner), NumbersOf(acCopy)));
    cAdd("; only there:", AuditRules::PiecesOnlyIn(NumbersOf(acCopy), NumbersOf(acOwner)));
    return words.empty() ? "; the pieces that differ are past those told" : words;
}

/**
 * Name the things one game's list has more of, for the log; the first ones only.
 *
 * @param acThings Each thing's packed GameId and how many more.
 * @return The words.
 */
std::string NameThings(const std::vector<std::pair<uint64_t, int64_t>>& acThings) noexcept
{
    constexpr size_t cMostNamed = 12;
    if (acThings.empty())
        return " nothing";
    std::string words;
    for (size_t i = 0; i < std::min(acThings.size(), cMostNamed); ++i)
        words += fmt::format(" {}x{:X}", acThings[i].second, acThings[i].first);
    if (acThings.size() > cMostNamed)
        words += fmt::format(" and {} more", acThings.size() - cMostNamed);
    return words;
}

/**
 * Tell whether a kind is one this build knows.
 *
 * @param aKind The kind.
 * @return True for a kind between none and the count.
 */
bool IsKnownKind(const uint16_t aKind) noexcept
{
    return aKind != AuditKinds::kNone && aKind < AuditKinds::kCount;
}
} // namespace

/**
 * Take reports, compare on the server's updates, and close a departing player's watches.
 *
 * @param aWorld The server's world.
 * @param aDispatcher Where the server's events come from.
 */
AuditService::AuditService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_reportConnection(aDispatcher.sink<PacketEvent<RequestAuditReport>>().connect<&AuditService::OnAuditReport>(this))
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&AuditService::OnUpdate>(this))
    , m_leaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&AuditService::OnPlayerLeave>(this))
{
}

/**
 * Tell whether the players' games are to be compared (Gameplay:bEnableSyncAudit).
 *
 * @return True when the setting is on.
 */
bool AuditService::IsEnabled() noexcept
{
    return bEnableSyncAudit;
}

/**
 * Read the server's clock, which the book counts in.
 *
 * @return The server's tick in milliseconds.
 */
uint64_t AuditService::NowMs() noexcept
{
    return GameServer::Get()->GetTick();
}

/**
 * Keep a game's states, count how late the report came, and take its events.
 *
 * @param acMessage The report.
 */
void AuditService::OnAuditReport(const PacketEvent<RequestAuditReport>& acMessage) noexcept
{
    // A game reports a moment longer after the setting is turned off, until it is told.
    if (!IsEnabled())
        return;
    const uint32_t cPlayerId = acMessage.pPlayer->GetId();
    const uint64_t cNowMs = NowMs();
    if (!m_firstReportMs.contains(cPlayerId))
    {
        m_firstReportMs[cPlayerId] = cNowMs;
        spdlog::info("Audit: player {} is '{}'", cPlayerId, acMessage.pPlayer->GetUsername().c_str());
    }

    auto& delays = m_clockDelays[cPlayerId];
    if (delays.size() < cMostDelays)
        delays.push_back(static_cast<int64_t>(cNowMs) - static_cast<int64_t>(acMessage.Packet.SampleTick));

    Reports& reports = m_reports[cPlayerId];
    reports.Previous = std::move(reports.Latest);
    Report& report = reports.Latest;
    report = Report{};
    report.SampleTick = acMessage.Packet.SampleTick;
    report.Mark = AuditKinds::MarkOf(acMessage.Packet.SampleTick);
    report.ArrivalTick = cNowMs;
    for (const AuditRecord& acRecord : acMessage.Packet.Records)
    {
        if (acRecord.Tick != 0 || !IsKnownKind(acRecord.Kind) || acRecord.Kind == AuditKinds::kListed)
            continue;
        if (AuditKinds::IsToldAlone(acRecord.Kind))
        {
            TakeToldAlone(cPlayerId, acRecord, cNowMs);
            continue;
        }
        if (acRecord.Kind == AuditKinds::kEventsDropped)
            m_droppedByGames[cPlayerId] += static_cast<uint64_t>(std::max<int64_t>(NumberOf(acRecord, 0), 0));
        report.States[StateKey(acRecord.Kind, acRecord.Subject, acRecord.Detail)] = acRecord;
        report.ReportsNpcs = report.ReportsNpcs || acRecord.Kind == AuditKinds::kNpcCell;
    }
    TakeLists(cPlayerId, acMessage.Packet.Records);
    TakeEvents(cPlayerId, acMessage.Packet.Records, cNowMs);
}

/**
 * Log and count what one game tells of itself alone, which is a problem by itself: a time it stood still, an NPC it never shared.
 *
 * @param aPlayerId The game, by player id.
 * @param acRecord What it told (AuditKinds::IsToldAlone).
 * @param aNowMs Now.
 */
void AuditService::TakeToldAlone(const uint32_t aPlayerId, const AuditRecord& acRecord, const uint64_t aNowMs) noexcept
{
    m_book.NoteEvent(acRecord.Kind, true, 0, false);
    if (!MayWriteLine(acRecord.Kind))
        return;
    const std::string cWhat = acRecord.Kind == AuditKinds::kStoodStill
                                  ? fmt::format("drew no frame for {} ms, and no loading screen was up", NumberOf(acRecord, 0))
                                  : fmt::format("shows an NPC no other game can show: form {:X} there, of base {:X}", acRecord.Subject, GameIdOf(acRecord, 0));
    spdlog::info("Audit: missed kind={} tick={} {}'s game {}", AuditKinds::NameOf(acRecord.Kind), aNowMs, NamePlayer(aPlayerId), cWhat);
}

/**
 * Take a report's events, those whose moment is near now, at most AuditKinds::kMostEventsPerReport.
 *
 * @param aPlayerId The game, by player id.
 * @param acRecords The report's records.
 * @param aNowMs Now.
 */
void AuditService::TakeEvents(const uint32_t aPlayerId, const TiltedPhoques::Vector<AuditRecord>& acRecords, const uint64_t aNowMs) noexcept
{
    size_t taken = 0;
    for (const AuditRecord& acRecord : acRecords)
    {
        if (acRecord.Tick == 0)
            continue;
        // A moment far from now never comes due, or comes due at once: a broken or hostile report.
        const bool cNearNow = acRecord.Tick + cOldestEventMs >= aNowMs && acRecord.Tick <= aNowMs + AuditEvents::WindowOf(acRecord.Kind);
        if (!IsKnownKind(acRecord.Kind) || !cNearNow || taken >= AuditKinds::kMostEventsPerReport)
        {
            ++m_eventsDropped;
            continue;
        }
        ++taken;
        // A hit is judged by whether the game that decides it saw the pair, not paired sighting by sighting.
        if (acRecord.Kind == AuditKinds::kHit)
        {
            const auto cVictim = static_cast<uint32_t>(acRecord.Subject);
            const auto cHitter = static_cast<uint32_t>(acRecord.Detail);
            if (!m_hits.Add(cVictim, cHitter, aPlayerId, acRecord.Tick, DecidingGameOfHit(cVictim, cHitter)))
                ++m_eventsDropped;
            continue;
        }
        const auto cOutcomeAt = AuditRules::OutcomeIndexOf(acRecord.Kind);
        const int64_t cOutcome = cOutcomeAt ? NumberOf(acRecord, *cOutcomeAt) : 1;
        if (acRecord.Kind == AuditKinds::kImpact && IsCopysOwnShot(acRecord, aPlayerId))
        {
            NoteCopysOwnShot(acRecord, aPlayerId);
            continue;
        }
        // An impact and a body's joint are compared by where they are, so each game's point is kept with its sighting.
        const bool cIsPoint = acRecord.Kind == AuditKinds::kImpact || AuditKinds::IsBodyPoint(acRecord.Kind);
        const std::vector<int64_t> cValues = cIsPoint ? NumbersOf(acRecord) : std::vector<int64_t>{};
        const AuditEvents::Key cKey{acRecord.Kind, acRecord.Subject, acRecord.Detail};
        // An impact without a point: that game could not launch the shot.
        if (acRecord.Kind == AuditKinds::kImpact && cValues.empty())
        {
            if (!m_events.Excuse(cKey, aPlayerId, acRecord.Tick))
                ++m_eventsDropped;
            continue;
        }
        if (!m_events.Add(cKey, aPlayerId, acRecord.Tick, ShouldSee(acRecord.Kind, acRecord.Subject, acRecord.Detail, aPlayerId), cOutcome, cValues))
            ++m_eventsDropped;
    }
}

/**
 * Start or stop comparing, when the setting changed since the last update.
 * Stopping logs what was counted so far and forgets it, so no event seen by one game only is judged when it starts again.
 *
 * @param aNowMs Now.
 */
void AuditService::FollowSetting(const uint64_t aNowMs) noexcept
{
    if (m_isComparing == IsEnabled())
        return;
    m_isComparing = IsEnabled();
    spdlog::info("Audit: {} (Gameplay:bEnableSyncAudit)", m_isComparing ? "on" : "off");
    if (m_isComparing)
    {
        m_minuteEndsMs = 0;
        return;
    }
    LogMinute(aNowMs);
    LogSession(aNowMs);
}

/**
 * Four times a second, while the setting is on: compare the reports whose partners are in, run the server's own checks, count due events, and log the minute when it ends.
 *
 * @param acEvent The server's update.
 */
void AuditService::OnUpdate(const UpdateEvent&) noexcept
{
    const uint64_t cNowMs = NowMs();
    if (cNowMs < m_nextPassMs)
        return;
    m_nextPassMs = cNowMs + cPassEveryMs;
    FollowSetting(cNowMs);
    if (!m_isComparing)
        return;
    if (m_minuteEndsMs == 0)
        m_minuteEndsMs = cNowMs + 60000;

    CompareReadyReports(cNowMs);
    if (cNowMs >= m_nextWorldCheckMs)
    {
        m_nextWorldCheckMs = cNowMs + cWorldCheckEveryMs;
        CheckNpcsShown(cNowMs);
        CheckPlayersShown(cNowMs);
        CheckDoubles(cNowMs);
    }
    TakeDueEvents(cNowMs);
    TakeDueHits(cNowMs);
    LogForgotten(m_book.ForgetNotComparedSince(cNowMs > cStaleAfterMs ? cNowMs - cStaleAfterMs : 0, cNowMs), "no longer compared: unloaded, gone, or no longer reported");

    if (cNowMs >= m_minuteEndsMs)
    {
        m_minuteEndsMs = cNowMs + 60000;
        LogMinute(cNowMs);
    }
}

/**
 * Close a departing player's watches, and end the session when nobody is left.
 *
 * @param acEvent The player who disconnected.
 */
void AuditService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cPlayerId = acEvent.pPlayer->GetId();
    const uint64_t cNowMs = NowMs();
    LogForgotten(m_book.ForgetGame(cPlayerId, cNowMs), "the player left");
    m_events.ForgetGame(cPlayerId);
    m_hits.ForgetGame(cPlayerId);
    m_questions.ForgetGame(cPlayerId);
    m_lists.ForgetGame(cPlayerId);
    m_reports.erase(cPlayerId);
    m_firstReportMs.erase(cPlayerId);

    // A player still joining has no character yet, and a watcher none at all: neither keeps a session going.
    uint32_t left = 0;
    for (const Player* pPlayer : m_world.GetPlayerManager())
        if (pPlayer != acEvent.pPlayer && !pPlayer->IsWatcher() && pPlayer->GetCharacter())
            ++left;
    if (left != 0)
        return;
    LogMinute(cNowMs);
    LogSession(cNowMs);
}

/**
 * Key a state record by its kind, subject and detail.
 *
 * @param aKind The kind.
 * @param aSubject The subject.
 * @param aDetail The detail.
 * @return The key.
 */
uint64_t AuditService::StateKey(const uint16_t aKind, const uint64_t aSubject, const uint64_t aDetail) noexcept
{
    // Subjects are server ids or packed GameIds; the kind in the top bits and the detail mixed in keep records apart, and StateOf checks all three.
    return (static_cast<uint64_t>(aKind) << 56 ^ aSubject) ^ aDetail * 0x9E3779B97F4A7C15ull;
}

/**
 * Find a game's report of one mark, the latest or the one before.
 *
 * @param aPlayerId The game, by player id.
 * @param aMark The mark.
 * @return The report; null when that game has none of that mark.
 */
const AuditService::Report* AuditService::ReportOf(const uint32_t aPlayerId, const uint64_t aMark) const noexcept
{
    const auto cReports = m_reports.find(aPlayerId);
    if (cReports == m_reports.end())
        return nullptr;
    for (const Report* pReport : {&cReports->second.Latest, &cReports->second.Previous})
        if (pReport->SampleTick != 0 && pReport->Mark == aMark)
            return pReport;
    return nullptr;
}

/**
 * Find a state a game reported at one mark.
 *
 * @param aPlayerId The game, by player id.
 * @param aMark The mark.
 * @param aKind The kind.
 * @param aSubject The subject.
 * @param aDetail The detail.
 * @return The record; null when that game did not report it then.
 */
const AuditRecord* AuditService::StateOf(const uint32_t aPlayerId, const uint64_t aMark, const uint16_t aKind, const uint64_t aSubject, const uint64_t aDetail) const noexcept
{
    const Report* pReport = ReportOf(aPlayerId, aMark);
    if (!pReport)
        return nullptr;
    const auto cState = pReport->States.find(StateKey(aKind, aSubject, aDetail));
    const bool cSame = cState != pReport->States.end() && cState->second.Kind == aKind && cState->second.Subject == aSubject && cState->second.Detail == aDetail;
    return cSame ? &cState->second : nullptr;
}

/**
 * Find the games that should see an event: for a probe every game with a character, for an actor's action, projectile or death every game showing that actor,
 * for a hit the one game that decides it.
 *
 * A line is expected in every game showing its speaker, and a stage set in every game of the setter's party.
 *
 * @param aKind The kind.
 * @param aSubject What it is about.
 * @param aDetail Its second key.
 * @param aReporterId The game that reported this sighting, by player id.
 * @return Their player ids.
 */
std::vector<uint32_t> AuditService::ShouldSee(const uint16_t aKind, const uint64_t aSubject, const uint64_t aDetail, const uint32_t aReporterId) const noexcept
{
    switch (aKind)
    {
    case AuditKinds::kProbe:
    {
        std::vector<uint32_t> games;
        for (const Player* pPlayer : m_world.GetPlayerManager())
            if (!pPlayer->IsWatcher() && pPlayer->GetCharacter())
                games.push_back(pPlayer->GetId());
        return games;
    }
    case AuditKinds::kAction:
    case AuditKinds::kProjectile:
    case AuditKinds::kDeath:
    case AuditKinds::kLine: return GamesShowing(static_cast<uint32_t>(aSubject));
    case AuditKinds::kImpact: return GamesTellingImpacts(static_cast<uint32_t>(aSubject));
    case AuditKinds::kActivation: return GamesShowingObject(aSubject);
    case AuditKinds::kQuestStageSet: return PartyOf(aReporterId);
    case AuditKinds::kHit:
    {
        const uint32_t cDecides = DecidingGameOfHit(static_cast<uint32_t>(aSubject), static_cast<uint32_t>(aDetail));
        return cDecides ? std::vector<uint32_t>{cDecides} : std::vector<uint32_t>{};
    }
    default: return {};
    }
}

/**
 * Find the games of a player's party, that player's own included.
 *
 * @param aPlayerId The player.
 * @return Their player ids; only that player when it is in no party.
 */
std::vector<uint32_t> AuditService::PartyOf(const uint32_t aPlayerId) const noexcept
{
    Player* pPlayer = m_world.GetPlayerManager().GetById(aPlayerId);
    const auto* pParty = pPlayer ? m_world.GetPartyService().GetPlayerParty(pPlayer) : nullptr;
    if (!pParty)
        return {aPlayerId};
    std::vector<uint32_t> games;
    for (const Player* pMember : pParty->Members)
        if (pMember)
            games.push_back(pMember->GetId());
    return games;
}

/**
 * Find the games showing an actor: its owner's and every game whose report has it, or for a player's character, every game whose loaded cells take it in.
 *
 * @param aCharacter The actor's server id.
 * @return Their player ids.
 */
std::vector<uint32_t> AuditService::GamesShowing(const uint32_t aCharacter) const noexcept
{
    std::vector<uint32_t> games;
    const auto cEntity = static_cast<entt::entity>(aCharacter);
    if (!m_world.valid(cEntity))
        return games;
    const auto cSteadyNow = std::chrono::steady_clock::now();
    const Player* pOwnPlayer = PlayerOfCharacter(aCharacter);
    const auto* pCell = m_world.try_get<CellIdComponent>(cEntity);
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer->IsWatcher() || !pPlayer->GetCharacter())
            continue;
        // A player's character is in no presence report: its own game shows it, and every game whose cells take it in.
        // An NPC's actions go only to games whose cells take it in, so a copy left waiting at their edge gets none.
        const bool cInRange = pCell && pPlayer->GetCellComponent().IsInRange(*pCell, IsDragon(cEntity));
        const bool cShows = pOwnPlayer ? pPlayer == pOwnPlayer || cInRange
                                       : m_world.GetPresenceService().LoadedAs(cEntity, pPlayer->GetId(), cSteadyNow).has_value() && (IsOwnerOf(cEntity, *pPlayer) || cInRange);
        if (cShows)
            games.push_back(pPlayer->GetId());
    }
    return games;
}

/**
 * Find the game that decides a hit: the victim's own game when an NPC hits a player, the hitter's when a player hits an NPC, otherwise the game that runs the victim.
 *
 * @param aVictim The one hit, by server id.
 * @param aHitter The one who hit, by server id.
 * @return That game's player id; 0 between players, or when it cannot be told.
 */
uint32_t AuditService::DecidingGameOfHit(const uint32_t aVictim, const uint32_t aHitter) const noexcept
{
    const Player* pVictim = PlayerOfCharacter(aVictim);
    const Player* pHitter = PlayerOfCharacter(aHitter);
    // Between players, the victim's game decides an arrow and the hitter's a blade or a spell, which the server cannot tell apart.
    if (pVictim && pHitter)
        return 0;
    if (pVictim)
        return pVictim->GetId();
    if (pHitter)
        return pHitter->GetId();
    return OwnerGameOf(aVictim);
}

/**
 * Find the game that runs a character: its player's for a player's character, its owner's for an NPC.
 *
 * @param aCharacter The character's server id.
 * @return That game's player id; 0 when it has none.
 */
uint32_t AuditService::OwnerGameOf(const uint32_t aCharacter) const noexcept
{
    if (const Player* pPlayer = PlayerOfCharacter(aCharacter))
        return pPlayer->GetId();
    const auto cEntity = static_cast<entt::entity>(aCharacter);
    const auto* pOwner = m_world.valid(cEntity) ? m_world.try_get<OwnerComponent>(cEntity) : nullptr;
    return pOwner && pOwner->GetOwner() ? pOwner->GetOwner()->GetId() : 0;
}

/**
 * Tell whether a character is a dragon, whose range the games load wider.
 *
 * @param aEntity The character.
 * @return True for a dragon.
 */
bool AuditService::IsDragon(const entt::entity aEntity) const noexcept
{
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    return pCharacter && pCharacter->IsDragon();
}

/**
 * Tell whether a game runs a character.
 *
 * @param aEntity The character.
 * @param acPlayer The game.
 * @return True when that game is its owner.
 */
bool AuditService::IsOwnerOf(const entt::entity aEntity, const Player& acPlayer) const noexcept
{
    const auto* pOwner = m_world.try_get<OwnerComponent>(aEntity);
    return pOwner && pOwner->GetOwner() == &acPlayer;
}

/**
 * Find the player whose character an entity is.
 *
 * @param aCharacter The server id.
 * @return The player; null for an NPC.
 */
const Player* AuditService::PlayerOfCharacter(const uint32_t aCharacter) const noexcept
{
    for (const Player* pPlayer : m_world.GetPlayerManager())
        if (const auto cCharacter = pPlayer->GetCharacter(); cCharacter && World::ToInteger(*cCharacter) == aCharacter)
            return pPlayer;
    return nullptr;
}

/**
 * Tell whether a report can be compared: every other reporting game's report of its mark is in, or it has waited long enough.
 *
 * @param aPlayerId The game, by player id.
 * @param acReport Its report.
 * @param aNowMs Now.
 * @return True when it can.
 */
bool AuditService::IsReadyToCompare(const uint32_t aPlayerId, const Report& acReport, const uint64_t aNowMs) const noexcept
{
    if (aNowMs >= acReport.ArrivalTick + cLongestWaitForPartnersMs)
        return true;
    for (const auto& [cOtherId, cOther] : m_reports)
    {
        const bool cStillReporting = aNowMs < cOther.Latest.ArrivalTick + cReportFreshMs;
        if (cOtherId != aPlayerId && cStillReporting && cOther.Latest.Mark < acReport.Mark)
            return false;
    }
    return true;
}

/**
 * Compare each game's report once its partners are in: its hour, its weather against its party leader's, and its NPCs' cells against their owners'.
 *
 * @param aNowMs Now.
 */
void AuditService::CompareReadyReports(const uint64_t aNowMs) noexcept
{
    for (auto it = m_reports.begin(); it != m_reports.end(); ++it)
    {
        const uint32_t cPlayerId = it->first;
        Player* pPlayer = m_world.GetPlayerManager().GetById(cPlayerId);
        // The one before is compared too, when the latest came in before it could be.
        for (Report* pReport : {&it.value().Previous, &it.value().Latest})
        {
            if (pReport->SampleTick == 0 || pReport->Compared || !IsReadyToCompare(cPlayerId, *pReport, aNowMs))
                continue;
            pReport->Compared = true;
            CompareGameTime(cPlayerId, *pReport, aNowMs);
            CompareCopyStates(cPlayerId, *pReport, aNowMs);
            if (!pPlayer)
                continue;
            CompareWeather(pPlayer, *pReport, aNowMs);
            CompareWithLeader(pPlayer, *pReport, aNowMs);
        }
    }
    SendQuestions(aNowMs);
    LogLists(aNowMs);
}

/**
 * Ask each game what the comparisons want to know of it, all in one message.
 *
 * @param aNowMs Now.
 */
void AuditService::SendQuestions(const uint64_t aNowMs) noexcept
{
    for (const AuditAsks::Ask& acAsk : m_questions.TakeDue(aNowMs))
    {
        const Player* pPlayer = m_world.GetPlayerManager().GetById(acAsk.Game);
        if (!pPlayer)
            continue;
        NotifyAuditAsk message{};
        for (const AuditAsks::Question& acQuestion : acAsk.Questions)
            message.Asks.push_back(AuditRecord{acQuestion.Kind, acQuestion.Subject, 0, 0, {}});
        pPlayer->Send(message);
    }
}

/**
 * Have a member's and its leader's game asked for a list in full, as its fingerprints differ.
 *
 * @param acRecord The record whose fingerprint differs.
 * @param aMemberId The member, by player id.
 * @param aLeaderId The leader, by player id.
 * @param aNowMs Now.
 */
void AuditService::AskForList(const AuditRecord& acRecord, const uint32_t aMemberId, const uint32_t aLeaderId, const uint64_t aNowMs) noexcept
{
    if (!m_lists.Start(acRecord.Kind, acRecord.Subject, aMemberId, aLeaderId, aNowMs))
        return;
    // The leader may have answered another member a moment ago; Start above keeps the asking rare.
    for (const uint32_t cGame : {aMemberId, aLeaderId})
        m_questions.WantAnew(cGame, AuditAsks::Question{acRecord.Kind, acRecord.Subject}, aNowMs);
}

/**
 * Take the lists a game was asked for out of its report.
 *
 * @param aPlayerId The game, by player id.
 * @param acRecords The report's records.
 */
void AuditService::TakeLists(const uint32_t aPlayerId, const TiltedPhoques::Vector<AuditRecord>& acRecords) noexcept
{
    struct Sent
    {
        AuditLists::Counts Things{};
        int64_t Size{};
    };
    constexpr int64_t cMostOfOneThing = std::numeric_limits<int32_t>::max();
    std::map<AuditAsks::Question, Sent> lists;
    for (const AuditRecord& acRecord : acRecords)
    {
        if (acRecord.Kind != AuditKinds::kListed)
            continue;
        Sent& sent = lists[AuditAsks::Question{static_cast<uint16_t>(NumberOf(acRecord, 0)), acRecord.Subject}];
        // The record without a thing says that the list is here, as an empty one is an answer too, and how many things the game has in it.
        if (acRecord.Detail == 0)
            sent.Size = NumberOf(acRecord, 1);
        else
            sent.Things[acRecord.Detail] = std::clamp(NumberOf(acRecord, 1), -cMostOfOneThing, cMostOfOneThing);
    }
    for (const auto& [cQuestion, cSent] : lists)
        m_lists.Answer(aPlayerId, cQuestion.Kind, cQuestion.Subject, cSent.Things, cSent.Size > static_cast<int64_t>(cSent.Things.size()));
}

/**
 * Log what the lists both games sent differ in.
 *
 * @param aNowMs Now.
 */
void AuditService::LogLists(const uint64_t aNowMs) noexcept
{
    for (const AuditLists::Pair& acPair : m_lists.TakeAnswered(aNowMs))
    {
        const AuditLists::Difference cDifference = AuditLists::Compare(acPair.MemberHas, acPair.LeaderHas);
        spdlog::info("Audit: listed kind={} {}: more in {}'s game:{}; more in the leader {}'s:{}{}", AuditKinds::NameOf(acPair.Kind), NameSubject(acPair.Kind, acPair.Subject),
                     NamePlayer(acPair.Member), NameThings(cDifference.MoreInMember), NamePlayer(acPair.Leader), NameThings(cDifference.MoreInLeader),
                     acPair.IsCut ? "; one list was too long to send whole, so some of these may be false" : "");
    }
}

/**
 * Judge one game's hour against the server's.
 *
 * @param aPlayerId The game, by player id.
 * @param acReport The report.
 * @param aNowMs Now.
 */
void AuditService::CompareGameTime(const uint32_t aPlayerId, const Report& acReport, const uint64_t aNowMs) noexcept
{
    const auto cTime = acReport.States.find(StateKey(AuditKinds::kGameTime, 0, 0));
    const auto cFirst = m_firstReportMs.find(aPlayerId);
    if (cTime == acReport.States.end() || cTime->second.Kind != AuditKinds::kGameTime)
        return;
    // A joining game reports before the shared clock reaches it.
    if (cFirst == m_firstReportMs.end() || aNowMs < cFirst->second + AuditRules::kSettleAfterJoinMs)
        return;
    const float cServerHour = m_world.GetCalendarService().GetCurrentHour();
    const int64_t cHour = NumberOf(cTime->second, 0);
    const auto cVerdict = AuditRules::JudgeGameTime(cHour, NumberOf(cTime->second, 1) != 0, cServerHour);
    const auto cChange = m_book.Note(AuditKinds::kGameTime, 0, aPlayerId, cVerdict, aNowMs);
    if (cChange != AuditLedger::Change::kNone)
        LogChange(cChange, AuditKinds::kGameTime, 0, aPlayerId, fmt::format("its hour is {:.2f}, the server's {:.2f}", static_cast<float>(cHour) / 1000.f, cServerHour), aNowMs);
}

/**
 * Judge one party member's weather against its leader's at the same mark, under one sky only.
 *
 * @param apPlayer The member.
 * @param acReport The member's report.
 * @param aNowMs Now.
 */
void AuditService::CompareWeather(Player* apPlayer, const Report& acReport, const uint64_t aNowMs) noexcept
{
    const auto* pParty = m_world.GetPartyService().GetPlayerParty(apPlayer);
    const uint32_t cPlayerId = apPlayer->GetId();
    if (!pParty || pParty->LeaderPlayerId == cPlayerId)
        return;
    const auto cMember = acReport.States.find(StateKey(AuditKinds::kWeather, 0, 0));
    const AuditRecord* pLeader = StateOf(pParty->LeaderPlayerId, acReport.Mark, AuditKinds::kWeather, 0);
    const Player* pLeaderPlayer = m_world.GetPlayerManager().GetById(pParty->LeaderPlayerId);
    if (cMember == acReport.States.end() || cMember->second.Kind != AuditKinds::kWeather || !pLeader || !pLeaderPlayer)
        return;
    const AuditRecord& cMemberWeather = cMember->second;

    const auto cSeen = [](const AuditRecord& acRecord)
    { return AuditRules::WeatherSeen{GameIdOf(acRecord, 0), NumberOf(acRecord, 2) != 0, GameIdOf(acRecord, 3), NumberOf(acRecord, 5) != 0}; };
    auto verdict = AuditRules::JudgeWeather(cSeen(cMemberWeather), cSeen(*pLeader));
    if (!verdict)
        return;
    // The leader's weather goes only to members whose loaded cells take the leader in.
    const auto cLeaderCharacter = pLeaderPlayer->GetCharacter();
    const auto* pLeaderCell = cLeaderCharacter ? m_world.try_get<CellIdComponent>(*cLeaderCharacter) : nullptr;
    if (*verdict == AuditLedger::Verdict::kDiffers && pLeaderCell && !pLeaderCell->IsInRange(apPlayer->GetCellComponent(), false))
        verdict = AuditLedger::Verdict::kOnPurpose;
    const auto cChange = m_book.Note(AuditKinds::kWeather, 0, cPlayerId, *verdict, aNowMs);
    if (cChange != AuditLedger::Change::kNone)
        LogChange(cChange, AuditKinds::kWeather, 0, cPlayerId,
                  fmt::format("its weather is {:X}, {}'s {:X}", GameIdOf(cMemberWeather, 0), NamePlayer(pParty->LeaderPlayerId), GameIdOf(*pLeader, 0)), aNowMs);
}

/**
 * Judge each NPC one game shows as a copy against its owner's game at the same mark, for every kind each game reports per NPC.
 *
 * @param aPlayerId The game, by player id.
 * @param acReport The report.
 * @param aNowMs Now.
 */
void AuditService::CompareCopyStates(const uint32_t aPlayerId, const Report& acReport, const uint64_t aNowMs) noexcept
{
    for (const auto& [cKey, cRecord] : acReport.States)
    {
        if (!AuditKinds::IsCopyAgainstOwner(cRecord.Kind))
            continue;
        const auto cEntity = static_cast<entt::entity>(cRecord.Subject);
        const auto* pOwner = m_world.valid(cEntity) ? m_world.try_get<OwnerComponent>(cEntity) : nullptr;
        const Player* pOwnerPlayer = pOwner ? pOwner->GetOwner() : nullptr;
        // The owner's own record is the truth, not a copy to judge.
        if (!pOwnerPlayer || pOwnerPlayer->GetId() == aPlayerId)
            continue;
        const AuditRecord* pAtOwner = StateOf(pOwnerPlayer->GetId(), acReport.Mark, cRecord.Kind, cRecord.Subject, cRecord.Detail);
        if (!pAtOwner)
            continue;
        const bool cIsDress = cRecord.Kind == AuditKinds::kNpcDressed || cRecord.Kind == AuditKinds::kPlayerDressed;
        if (cIsDress && !IsDressJudged(aPlayerId, pOwnerPlayer->GetId(), acReport.Mark, cRecord))
            continue;
        if (cRecord.Kind == AuditKinds::kPlayerGrip && !HoldTheSame(aPlayerId, pOwnerPlayer->GetId(), acReport.Mark, cRecord.Subject))
            continue;
        auto verdict = AuditRules::JudgeCopyState(cRecord.Kind, NumbersOf(*pAtOwner), NumbersOf(cRecord));
        if (!verdict)
            continue;
        const Player* pHere = m_world.GetPlayerManager().GetById(aPlayerId);
        const bool cBothHaveIt = !pHere || (HasPluginsOf(*pHere, *pAtOwner) && HasPluginsOf(*pOwnerPlayer, cRecord));
        if (*verdict == AuditLedger::Verdict::kDiffers && !cBothHaveIt)
            verdict = AuditLedger::Verdict::kOnPurpose;
        if (cRecord.Kind == AuditKinds::kNpcBody)
            CountApart(cRecord.Kind, AuditRules::UnitsBetween(NumbersOf(*pAtOwner), NumbersOf(cRecord)).value_or(0));
        // One watch per hand, or the hand that is right would close the difference of the one that is wrong.
        const uint64_t cWatched = cRecord.Kind == AuditKinds::kPlayerGrip ? cRecord.Detail << 32 | cRecord.Subject : cRecord.Subject;
        const auto cChange = m_book.Note(cRecord.Kind, cWatched, aPlayerId, *verdict, aNowMs);
        if (cChange != AuditLedger::Change::kNone)
            LogChange(cChange, cRecord.Kind, cWatched, aPlayerId, DescribeCopyState(cRecord, *pAtOwner, pOwnerPlayer->GetId()), aNowMs);
    }
}

/**
 * Tell whether the clothes a copy of an NPC or a player shows are to be judged against its owner's, at one mark (AuditRules::IsDressJudged).
 *
 * @param aPlayerId The game with the copy, by player id.
 * @param aOwnerId The owner's game.
 * @param aMark The mark.
 * @param acShown What the copy's body shows (AuditKinds::kNpcDressed, AuditKinds::kPlayerDressed).
 * @return True when both games said what it wears, and that leaves the clothes shown to be judged.
 */
bool AuditService::IsDressJudged(const uint32_t aPlayerId, const uint32_t aOwnerId, const uint64_t aMark, const AuditRecord& acShown) const noexcept
{
    const uint16_t cWornKind = acShown.Kind == AuditKinds::kPlayerDressed ? AuditKinds::kPlayerWorn : AuditKinds::kNpcWorn;
    const AuditRecord* pCopy = StateOf(aPlayerId, aMark, cWornKind, acShown.Subject);
    const AuditRecord* pOwner = StateOf(aOwnerId, aMark, cWornKind, acShown.Subject);
    return pCopy && pOwner && AuditRules::IsDressJudged(NumbersOf(*pOwner), NumbersOf(*pCopy), NumbersOf(acShown));
}

/**
 * Tell whether a player's copy holds what its player holds, at one mark: only then does it say anything how the weapons sit in the hands.
 *
 * @param aPlayerId The game with the copy, by player id.
 * @param aOwnerId The player's own game.
 * @param aMark The mark.
 * @param aCharacter The player's server id.
 * @return True when both games said so and agree (AuditKinds::kPlayerHeld).
 */
bool AuditService::HoldTheSame(const uint32_t aPlayerId, const uint32_t aOwnerId, const uint64_t aMark, const uint64_t aCharacter) const noexcept
{
    const AuditRecord* pCopy = StateOf(aPlayerId, aMark, AuditKinds::kPlayerHeld, aCharacter);
    const AuditRecord* pOwner = StateOf(aOwnerId, aMark, AuditKinds::kPlayerHeld, aCharacter);
    return pCopy && pOwner && AuditRules::JudgeCopyState(AuditKinds::kPlayerHeld, NumbersOf(*pOwner), NumbersOf(*pCopy)) == AuditLedger::Verdict::kAgrees;
}

/**
 * Say how a copy differs from its owner's game for one kind, for the line that opens a difference.
 *
 * @param acCopy The copy's record.
 * @param acOwner The owner's record.
 * @param aOwnerId The owner's player id.
 * @return The words.
 */
std::string AuditService::DescribeCopyState(const AuditRecord& acCopy, const AuditRecord& acOwner, const uint32_t aOwnerId) const noexcept
{
    const auto cNumbers = [](const AuditRecord& acRecord)
    {
        std::string text;
        for (const int64_t cNumber : acRecord.Numbers)
            text += (text.empty() ? "" : " ") + std::to_string(cNumber);
        return text;
    };
    const std::string cOwner = NamePlayer(aOwnerId);
    switch (acCopy.Kind)
    {
    case AuditKinds::kNpcCell:
        return fmt::format("cell {:X} in world {:X} there, cell {:X} in world {:X} in its owner {}'s", GameIdOf(acCopy, 0), GameIdOf(acCopy, 2), GameIdOf(acOwner, 0), GameIdOf(acOwner, 2),
                           cOwner);
    case AuditKinds::kNpcLegs: return fmt::format("its feet swing {} there, {} in its owner {}'s", NumberOf(acCopy, 0), NumberOf(acOwner, 0), cOwner);
    case AuditKinds::kNpcPosture: return fmt::format("its pelvis is {} over its feet there, {} in its owner {}'s", NumberOf(acCopy, 0), NumberOf(acOwner, 0), cOwner);
    case AuditKinds::kNpcMount: return fmt::format("on horse {:X} there, {:X} in its owner {}'s (0: none)", NumberOf(acCopy, 0), NumberOf(acOwner, 0), cOwner);
    case AuditKinds::kNpcKnock: return fmt::format("knock state {} there, {} in its owner {}'s (0: up)", NumberOf(acCopy, 0), NumberOf(acOwner, 0), cOwner);
    case AuditKinds::kNpcWorn:
    case AuditKinds::kPlayerWorn:
        return fmt::format("wears {} pieces there, {} in its owner {}'s{}", NumberOf(acCopy, 0), NumberOf(acOwner, 0), cOwner, NameOtherPieces(acCopy, acOwner));
    case AuditKinds::kNpcBody:
        return fmt::format("its dead body lies {} cm from where its owner {} has it: at {} {} {} there, at {} {} {} in its owner's",
                           CmOf(AuditRules::UnitsBetween(NumbersOf(acOwner), NumbersOf(acCopy)).value_or(0)), cOwner,
                           NumberOf(acCopy, 0), NumberOf(acCopy, 1), NumberOf(acCopy, 2), NumberOf(acOwner, 0), NumberOf(acOwner, 1), NumberOf(acOwner, 2));
    case AuditKinds::kNpcDressed:
    case AuditKinds::kPlayerDressed:
        return fmt::format("shows what it wears on slots {:X} there, {:X} in its owner {}'s{} (0: naked)", NumberOf(acCopy, 0), NumberOf(acOwner, 0), cOwner,
                           NumberOf(acCopy, 0) == NumberOf(acOwner, 0) ? ", of other pieces" : "");
    case AuditKinds::kNpcWeaponShown:
        return fmt::format("its body shows weapon {:X} there, {:X} in its owner {}'s (0: none)", GameIdOf(acCopy, 0), GameIdOf(acOwner, 0), cOwner);
    case AuditKinds::kNpcLook:
        return fmt::format("race {:X}, size {} there, race {:X}, size {} in its owner {}'s (size in thousandths)", GameIdOf(acCopy, 0), NumberOf(acCopy, 2), GameIdOf(acOwner, 0),
                           NumberOf(acOwner, 2), cOwner);
    case AuditKinds::kPlayerLook:
        return fmt::format("race {:X}, {} there, race {:X}, {} in {}'s own", GameIdOf(acCopy, 0), NumberOf(acCopy, 2) ? "a woman" : "a man", GameIdOf(acOwner, 0),
                           NumberOf(acOwner, 2) ? "a woman" : "a man", cOwner);
    case AuditKinds::kPlayerGrip:
        return fmt::format("sits {} cm off and turned {} degrees there from how {}'s own hand has it, size {} there, {} in the own (size in thousandths)",
                           CmOf(AuditRules::UnitsBetween(NumbersOf(acOwner), NumbersOf(acCopy)).value_or(0) / AuditKinds::kGripUnitParts),
                           AuditRules::GripDegreesBetween(NumbersOf(acOwner), NumbersOf(acCopy)).value_or(0), cOwner, NumberOf(acCopy, 7), NumberOf(acOwner, 7));
    case AuditKinds::kPlayerHealth:
        return fmt::format("{} of {} health there, {} of {} in {}'s own", NumberOf(acCopy, 0), NumberOf(acCopy, 1), NumberOf(acOwner, 0), NumberOf(acOwner, 1), cOwner);
    case AuditKinds::kPlayerDown: return fmt::format("{} there, {} in {}'s own", NumberOf(acCopy, 0) ? "down" : "up", NumberOf(acOwner, 0) ? "down" : "up", cOwner);
    case AuditKinds::kPlayerHeld:
        return fmt::format("holds {:X} right and {:X} left, {}, its right hand {} there; {:X} right and {:X} left, {} in {}'s own", GameIdOf(acCopy, 0), GameIdOf(acCopy, 2),
                           NumberOf(acCopy, 4) ? "drawn" : "put away", NumberOf(acCopy, 6) ? "showing something" : "showing nothing", GameIdOf(acOwner, 0), GameIdOf(acOwner, 2),
                           NumberOf(acOwner, 4) ? "drawn" : "put away", cOwner);
    case AuditKinds::kNpcHeld:
        return fmt::format("holds {:X} (in hand {}, in a sheath {}, left hand {}) there, {:X} (in hand {}, in a sheath {}, left hand {}) in its owner {}'s", GameIdOf(acCopy, 0),
                           NumberOf(acCopy, 2), NumberOf(acCopy, 3), NumberOf(acCopy, 4), GameIdOf(acOwner, 0), NumberOf(acOwner, 2), NumberOf(acOwner, 3), NumberOf(acOwner, 4), cOwner);
    default: return fmt::format("{} there, {} in its owner {}'s", cNumbers(acCopy), cNumbers(acOwner), cOwner);
    }
}

/**
 * Judge a party member's quest stages, scenes playing, quest items, and the doors, locks, containers and war both games show, against its leader's game at the same mark.
 * While the member's war is ahead of the leader's, its holds stay as they are on purpose.
 *
 * @param apPlayer The member.
 * @param acReport The member's report.
 * @param aNowMs Now.
 */
void AuditService::CompareWithLeader(Player* apPlayer, const Report& acReport, const uint64_t aNowMs) noexcept
{
    const auto* pParty = m_world.GetPartyService().GetPlayerParty(apPlayer);
    const uint32_t cPlayerId = apPlayer->GetId();
    if (!pParty || pParty->LeaderPlayerId == cPlayerId)
        return;
    const uint32_t cLeaderId = pParty->LeaderPlayerId;
    Player* pLeader = m_world.GetPlayerManager().GetById(cLeaderId);
    const Report* pLeaderReport = ReportOf(cLeaderId, acReport.Mark);
    if (!pLeader || !pLeaderReport)
        return;
    // A game that just joined has not had the stages it missed relayed yet.
    for (const uint32_t cGame : {cPlayerId, cLeaderId})
        if (const auto cFirst = m_firstReportMs.find(cGame); cFirst == m_firstReportMs.end() || aNowMs < cFirst->second + cSettleAfterPartyJoinMs)
            return;
    const bool cTogether = AreTogether(*apPlayer, cLeaderId);

    // Every quest record of either game, once: what one has and the other lacks counts too.
    TiltedPhoques::Map<uint64_t, std::pair<const AuditRecord*, const AuditRecord*>> pairs;
    for (const auto& [cKey, cRecord] : acReport.States)
        if (AuditRules::IsAgainstLeader(cRecord.Kind))
            pairs[cKey].first = &cRecord;
    for (const auto& [cKey, cRecord] : pLeaderReport->States)
        if (AuditRules::IsAgainstLeader(cRecord.Kind))
            pairs[cKey].second = &cRecord;
    const bool cMemberWarAhead = IsMemberWarAhead(pairs);

    for (const auto& [cKey, cPair] : pairs)
    {
        const AuditRecord* pMember = cPair.first;
        const AuditRecord* pLeaderRecord = cPair.second;
        const AuditRecord& cAny = pMember ? *pMember : *pLeaderRecord;
        // A scene plays for both only where both are.
        if (cAny.Kind == AuditKinds::kScene && !cTogether)
            continue;
        // A quest item one game does not mark may still be held there: an item handed over carries no mark, so that game is asked how many it holds.
        if (cAny.Kind == AuditKinds::kQuestItem && !pMember)
            pMember = AnswerOrAsk(cPlayerId, acReport, cAny.Subject, aNowMs);
        if (cAny.Kind == AuditKinds::kQuestItem && !pLeaderRecord)
            pLeaderRecord = AnswerOrAsk(cLeaderId, *pLeaderReport, cAny.Subject, aNowMs);
        if (cAny.Kind == AuditKinds::kQuestItem && (!pMember || !pLeaderRecord))
            continue;

        const std::vector<int64_t> cMemberNumbers = pMember ? NumbersOf(*pMember) : std::vector<int64_t>{};
        const std::vector<int64_t> cLeaderNumbers = pLeaderRecord ? NumbersOf(*pLeaderRecord) : std::vector<int64_t>{};
        auto cVerdict = AuditRules::JudgeAgainstLeader(cAny.Kind, pLeaderRecord ? &cLeaderNumbers : nullptr, pMember ? &cMemberNumbers : nullptr);
        if (!cVerdict)
            continue;
        // A member's game ahead in the war leaves its holds as they are, on purpose (QuestService's war following).
        if (cAny.Kind == AuditKinds::kHoldOwner && cMemberWarAhead && *cVerdict == AuditLedger::Verdict::kDiffers)
            cVerdict = AuditLedger::Verdict::kOnPurpose;
        const auto cChange = m_book.Note(cAny.Kind, cAny.Subject, cPlayerId, *cVerdict, aNowMs);
        if (cChange != AuditLedger::Change::kNone)
            LogChange(cChange, cAny.Kind, cAny.Subject, cPlayerId, DescribeAgainstLeader(cAny.Kind, pMember, pLeaderRecord, cLeaderId), aNowMs);
        // As long as it is open: a game that did not answer is asked once more later (AuditLists::Waiting::Start).
        if (*cVerdict == AuditLedger::Verdict::kDiffers && AuditKinds::IsFingerprint(cAny.Kind) && m_book.OpenForMs(cAny.Kind, cAny.Subject, cPlayerId, aNowMs) != 0)
            AskForList(cAny, cPlayerId, cLeaderId, aNowMs);
    }
}

/**
 * Tell whether a member's game is ahead of its leader's in the war: on some objective it has every flag the leader's has, and more.
 *
 * @param acPairs The member's and the leader's records, by key.
 * @return True when it is.
 */
bool AuditService::IsMemberWarAhead(const TiltedPhoques::Map<uint64_t, std::pair<const AuditRecord*, const AuditRecord*>>& acPairs) noexcept
{
    for (const auto& [cKey, cPair] : acPairs)
    {
        const auto& [pMember, pLeader] = cPair;
        if (pMember && pLeader && pMember->Kind == AuditKinds::kWarObjective && AuditRules::IsAheadInWar(NumberOf(*pMember, 0), NumberOf(*pLeader, 0)))
            return true;
    }
    return false;
}

/**
 * Tell whether a party member and its leader are in range of each other, so a scene plays for both.
 *
 * @param acMember The member.
 * @param aLeaderId The leader's player id.
 * @return True when the leader's character is in the member's loaded cells.
 */
bool AuditService::AreTogether(const Player& acMember, const uint32_t aLeaderId) const noexcept
{
    const Player* pLeader = m_world.GetPlayerManager().GetById(aLeaderId);
    const auto cCharacter = pLeader ? pLeader->GetCharacter() : std::nullopt;
    const auto* pCell = cCharacter ? m_world.try_get<CellIdComponent>(*cCharacter) : nullptr;
    return pCell && acMember.GetCellComponent().IsInRange(*pCell, false);
}

/**
 * Find the count a game answered for an item, or have it asked (SendQuestions).
 *
 * @param aPlayerId The game asked, by player id.
 * @param acReport Its report.
 * @param aItem The item, as a packed GameId.
 * @param aNowMs Now.
 * @return Its answer's record; null while none came yet.
 */
const AuditRecord* AuditService::AnswerOrAsk(const uint32_t aPlayerId, const Report& acReport, const uint64_t aItem, const uint64_t aNowMs) noexcept
{
    const auto cAnswer = acReport.States.find(StateKey(AuditKinds::kItemHeld, aItem, 0));
    if (cAnswer != acReport.States.end() && cAnswer->second.Kind == AuditKinds::kItemHeld && cAnswer->second.Subject == aItem)
        return &cAnswer->second;
    m_questions.Want(aPlayerId, AuditAsks::Question{AuditKinds::kItemHeld, aItem}, aNowMs);
    return nullptr;
}

/**
 * Say how a member's quest record differs from its leader's, for the line that opens a difference.
 *
 * @param aKind The kind.
 * @param apMember The member's record; null when it has none.
 * @param apLeader The leader's record; null when it has none.
 * @param aLeaderId The leader's player id.
 * @return The words.
 */
std::string AuditService::DescribeAgainstLeader(const uint16_t aKind, const AuditRecord* apMember, const AuditRecord* apLeader, const uint32_t aLeaderId) const noexcept
{
    const std::string cLeader = NamePlayer(aLeaderId);
    const auto cQuest = [](const AuditRecord* apRecord)
    {
        if (!apRecord)
            return std::string("not running");
        return fmt::format("stage {}{}{}", NumberOf(*apRecord, 0), NumberOf(*apRecord, 1) ? ", completed" : "", NumberOf(*apRecord, 2) ? ", failed" : "");
    };
    switch (aKind)
    {
    case AuditKinds::kQuestStage: return fmt::format("{} there, {} in the leader {}'s", cQuest(apMember), cQuest(apLeader), cLeader);
    case AuditKinds::kScene:
        return fmt::format("{} there, {} in the leader {}'s", apMember ? fmt::format("phase {}", NumberOf(*apMember, 0)) : std::string("not playing"),
                           apLeader ? fmt::format("phase {}", NumberOf(*apLeader, 0)) : std::string("not playing"), cLeader);
    case AuditKinds::kQuestItem:
        return fmt::format("{} got this session there, {} in the leader {}'s (each player may get their own quest items)", apMember ? NumberOf(*apMember, 0) : 0,
                           apLeader ? NumberOf(*apLeader, 0) : 0, cLeader);
    default: break;
    }
    // The world's kinds are compared only where both games have the record.
    if (!apMember || !apLeader)
        return "";
    switch (aKind)
    {
    case AuditKinds::kDoorOpen:
        return fmt::format("{} there, {} in the leader {}'s", NumberOf(*apMember, 0) ? "open" : "shut", NumberOf(*apLeader, 0) ? "open" : "shut", cLeader);
    case AuditKinds::kObjectLock:
    {
        const auto cLock = [](const AuditRecord& acRecord) { return NumberOf(acRecord, 0) ? fmt::format("locked, level {}", NumberOf(acRecord, 1)) : std::string("unlocked"); };
        return fmt::format("{} there, {} in the leader {}'s", cLock(*apMember), cLock(*apLeader), cLeader);
    }
    case AuditKinds::kContainerContents:
        return fmt::format("{} kinds of item there, {} in the leader {}'s{}", NumberOf(*apMember, 0), NumberOf(*apLeader, 0), cLeader,
                           NumberOf(*apMember, 0) == NumberOf(*apLeader, 0) ? ", in other kinds or numbers" : "");
    case AuditKinds::kPuzzlePiece:
        return fmt::format("stands at {} there, at {} in the leader {}'s{}", NumberOf(*apMember, 0), NumberOf(*apLeader, 0), cLeader,
                           NumberOf(*apMember, 1) != 0 || NumberOf(*apLeader, 1) != 0 ? "" : " (a gate the puzzle never moved: the mod leaves it to each game)");
    case AuditKinds::kQuestObjectives:
        return fmt::format("{} objectives shown or done there, {} in the leader {}'s{}", NumberOf(*apMember, 0), NumberOf(*apLeader, 0), cLeader,
                           NumberOf(*apMember, 0) == NumberOf(*apLeader, 0) ? ", others or not as far" : "");
    case AuditKinds::kHoldOwner: return fmt::format("owner {} there, {} in the leader {}'s", NumberOf(*apMember, 0), NumberOf(*apLeader, 0), cLeader);
    case AuditKinds::kWarObjective: return fmt::format("flags {} there, {} in the leader {}'s", NumberOf(*apMember, 0), NumberOf(*apLeader, 0), cLeader);
    case AuditKinds::kSwitchedOff:
    case AuditKinds::kGroundItems:
        return fmt::format("{} there, {} in the leader {}'s{}", NumberOf(*apMember, 0), NumberOf(*apLeader, 0), cLeader,
                           NumberOf(*apMember, 0) == NumberOf(*apLeader, 0) ? ", not the same ones" : "");
    default: return "";
    }
}

/**
 * Judge whether each game shows the NPCs the server gives it, once things settle.
 *
 * @param aNowMs Now.
 */
void AuditService::CheckNpcsShown(const uint64_t aNowMs) noexcept
{
    TiltedPhoques::Map<uint32_t, PlaceSeen> places;
    const auto view = m_world.view<CharacterComponent, OwnerComponent, CellIdComponent>();
    for (const auto cEntity : view)
    {
        const auto& character = view.get<CharacterComponent>(cEntity);
        const auto& owner = view.get<OwnerComponent>(cEntity);
        const auto& cell = view.get<CellIdComponent>(cEntity);
        if (character.IsPlayer() || !owner.GetOwner() || !cell)
            continue;
        const uint64_t cPlaceSince = NotePlace(World::ToInteger(cEntity), cell, aNowMs, places);
        for (const Player* pPlayer : m_world.GetPlayerManager())
            JudgeShown(cEntity, character, owner, cell, cPlaceSince, *pPlayer, aNowMs);
    }
    m_npcPlaces = std::move(places);
}

/**
 * Find a game's latest report, when it is fresh and shows its own player: that game is in the world, in no loading screen.
 *
 * @param acPlayer The game's player.
 * @param aNowMs Now.
 * @return The report; null otherwise, and for a game of a build that does not tell its players.
 */
const AuditService::Report* AuditService::ReportInWorld(const Player& acPlayer, const uint64_t aNowMs) const noexcept
{
    const auto cReports = m_reports.find(acPlayer.GetId());
    if (cReports == m_reports.end() || !acPlayer.GetCharacter() || aNowMs >= cReports->second.Latest.ArrivalTick + cReportFreshMs)
        return nullptr;
    const Report& cLatest = cReports->second.Latest;
    return cLatest.States.contains(StateKey(AuditKinds::kPlayerShown, World::ToInteger(*acPlayer.GetCharacter()), 0)) ? &cLatest : nullptr;
}

/**
 * Judge whether each game shows every other player in its loaded cells, and none outside them.
 *
 * @param aNowMs Now.
 */
void AuditService::CheckPlayersShown(const uint64_t aNowMs) noexcept
{
    const auto cSteadyNow = std::chrono::steady_clock::now();
    const auto cHasSettled = [cSteadyNow](const Player& acPlayer)
    { return cSteadyNow - acPlayer.GetLastCellEnterAt() >= std::chrono::milliseconds(AuditRules::kSettleAfterCellEnterMs); };
    for (const Player* pSeen : m_world.GetPlayerManager())
    {
        // Nobody can see a player whose own game is loading.
        if (pSeen->IsWatcher() || !ReportInWorld(*pSeen, aNowMs) || !cHasSettled(*pSeen))
            continue;
        const auto* pCell = m_world.try_get<CellIdComponent>(*pSeen->GetCharacter());
        if (!pCell)
            continue;
        for (const Player* pViewer : m_world.GetPlayerManager())
        {
            const Report* pReport = pViewer != pSeen && !pViewer->IsWatcher() && cHasSettled(*pViewer) ? ReportInWorld(*pViewer, aNowMs) : nullptr;
            if (pReport)
                JudgePlayerShown(*pSeen, *pCell, *pViewer, *pReport, aNowMs);
        }
    }
}

/**
 * Judge whether one game shows one other player as it should.
 *
 * @param acSeen The player who should be seen.
 * @param acCell Where that player is.
 * @param acViewer The game's player.
 * @param acReport The game's latest report.
 * @param aNowMs Now.
 */
void AuditService::JudgePlayerShown(const Player& acSeen, const CellIdComponent& acCell, const Player& acViewer, const Report& acReport, const uint64_t aNowMs) noexcept
{
    const uint32_t cSeenId = World::ToInteger(*acSeen.GetCharacter());
    AuditRules::ExistenceFacts facts{};
    facts.Expected = acViewer.GetCellComponent().IsInRange(acCell, false);
    facts.Shown = acReport.States.contains(StateKey(AuditKinds::kPlayerShown, cSeenId, 0));
    facts.Outdoors = !acCell.IsInInteriorCell();
    facts.Settled = true;
    const auto cVerdict = AuditRules::JudgeExistence(facts);
    if (!cVerdict)
        return;
    const auto cChange = m_book.Note(AuditKinds::kPlayerShown, cSeenId, acViewer.GetId(), *cVerdict, aNowMs);
    const std::string cWhat = facts.Expected ? fmt::format("{} should be seen there and is not", NamePlayer(acSeen.GetId()))
                                             : fmt::format("{} is still seen there, though no longer in that game's cells", NamePlayer(acSeen.GetId()));
    LogChange(cChange, AuditKinds::kPlayerShown, cSeenId, acViewer.GetId(), cWhat, aNowMs);
}

/**
 * Note where an NPC is, and since when it has been there.
 *
 * @param aCharacter The NPC's server id.
 * @param acCell Its cell component.
 * @param aNowMs Now.
 * @param aPlaces The places seen this check, added to.
 * @return Since when it has been in that place.
 */
uint64_t AuditService::NotePlace(const uint32_t aCharacter, const CellIdComponent& acCell, const uint64_t aNowMs, TiltedPhoques::Map<uint32_t, PlaceSeen>& aPlaces) const noexcept
{
    // A copy follows its NPC through a door a moment later.
    const uint64_t cPlace = PlaceOf(acCell);
    const auto cBefore = m_npcPlaces.find(aCharacter);
    const uint64_t cSince = cBefore != m_npcPlaces.end() && cBefore->second.Place == cPlace ? cBefore->second.Since : aNowMs;
    aPlaces[aCharacter] = PlaceSeen{cPlace, cSince};
    return cSince;
}

/**
 * Judge whether one game shows one NPC as it should.
 *
 * @param aEntity The NPC.
 * @param acCharacter Its character component.
 * @param acOwner Its owner component.
 * @param acCell Its cell component.
 * @param aPlaceSince Since when it has been in its place.
 * @param acPlayer The game.
 * @param aNowMs Now.
 */
void AuditService::JudgeShown(const entt::entity aEntity, const CharacterComponent& acCharacter, const OwnerComponent& acOwner, const CellIdComponent& acCell,
                              const uint64_t aPlaceSince, const Player& acPlayer, const uint64_t aNowMs) noexcept
{
    const Player* pOwner = acOwner.GetOwner();
    const uint32_t cPlayerId = acPlayer.GetId();
    if (&acPlayer == pOwner || acPlayer.IsWatcher() || acOwner.FollowerOfPlayerId == cPlayerId)
        return;

    const auto cSteadyNow = std::chrono::steady_clock::now();
    const PresenceService& presence = m_world.GetPresenceService();
    const auto cReports = m_reports.find(cPlayerId);
    // A game that reports no NPC at all loads none (the rig's bot), or is still loading: it is not judged.
    const bool cReportsNpcs = cReports != m_reports.end() && aNowMs < cReports->second.Latest.ArrivalTick + cReportFreshMs && cReports->second.Latest.ReportsNpcs;

    AuditRules::ExistenceFacts facts{};
    facts.Expected = acPlayer.GetCellComponent().IsInRange(acCell, acCharacter.IsDragon());
    facts.Shown = presence.LoadedAs(aEntity, cPlayerId, cSteadyNow).has_value();
    facts.Outdoors = !acCell.IsInInteriorCell();
    facts.Settled = cReportsNpcs && presence.LoadedAs(aEntity, pOwner->GetId(), cSteadyNow) == ActorPresenceKind::Own && !PresenceService::IsSilent(&acPlayer, cSteadyNow) &&
                    cSteadyNow - acPlayer.GetLastCellEnterAt() >= std::chrono::milliseconds(AuditRules::kSettleAfterCellEnterMs) &&
                    aNowMs >= aPlaceSince + AuditRules::kSettleAfterNpcMovedMs;
    auto verdict = AuditRules::JudgeExistence(facts);
    if (!verdict)
        return;
    // A game without the NPC's plugin cannot show it; the plugin warning already told the players.
    if (*verdict == AuditLedger::Verdict::kDiffers && facts.Expected && !HasPluginOf(acPlayer, acCharacter, aEntity))
        verdict = AuditLedger::Verdict::kOnPurpose;

    const uint32_t cId = World::ToInteger(aEntity);
    const auto cChange = m_book.Note(AuditKinds::kNpcMissing, cId, cPlayerId, *verdict, aNowMs);
    if (cChange == AuditLedger::Change::kNone)
        return;
    const std::string cWhat = facts.Expected
                                  ? fmt::format("it should be shown there and is not; {} runs it in {:X}", NamePlayer(pOwner->GetId()), PlaceOf(acCell))
                                  : fmt::format("it is still shown there, though it is no longer in that game's cells; {} runs it in {:X}", NamePlayer(pOwner->GetId()), PlaceOf(acCell));
    LogChange(cChange, AuditKinds::kNpcMissing, cId, cPlayerId, cWhat, aNowMs);
}

/**
 * Tell whether a game has the plugin an NPC comes from: without it, the game cannot show the NPC, which the plugin warning already says.
 *
 * @param acPlayer The game.
 * @param acCharacter The NPC.
 * @param aEntity The NPC's entity, for its reference.
 * @return True when it has the plugins of the NPC's reference and base.
 */
bool AuditService::HasPluginOf(const Player& acPlayer, const CharacterComponent& acCharacter, const entt::entity aEntity) const noexcept
{
    const auto* pReference = m_world.try_get<FormIdComponent>(aEntity);
    return HasPlugin(acPlayer, acCharacter.BaseId.Id.ModId) && (!pReference || HasPlugin(acPlayer, pReference->Id.ModId));
}

/**
 * Tell whether a game has every plugin another game's record names something of (AuditRules::PluginsNamed).
 *
 * @param acPlayer The game.
 * @param acRecord The other game's record.
 * @return True when it has them.
 */
bool AuditService::HasPluginsOf(const Player& acPlayer, const AuditRecord& acRecord) const noexcept
{
    const std::vector<uint32_t> cPlugins = AuditRules::PluginsNamed(acRecord.Kind, NumbersOf(acRecord));
    return std::all_of(cPlugins.begin(), cPlugins.end(), [&acPlayer](const uint32_t aPlugin) { return HasPlugin(acPlayer, aPlugin); });
}

/**
 * Look for one NPC twice at one spot, run by two games.
 *
 * @param aNowMs Now.
 */
void AuditService::CheckDoubles(const uint64_t aNowMs) noexcept
{
    // References are one entity in every game; only characters a game made can be made twice.
    // A player's summon is that player's own, and two players may summon the same creature.
    std::vector<AuditRules::Body> bodies;
    const auto view = m_world.view<CharacterComponent, OwnerComponent, CellIdComponent, MovementComponent>(entt::exclude<FormIdComponent>);
    for (const auto cEntity : view)
    {
        const auto& character = view.get<CharacterComponent>(cEntity);
        const Player* pOwner = view.get<OwnerComponent>(cEntity).GetOwner();
        const auto& cell = view.get<CellIdComponent>(cEntity);
        const auto& position = view.get<MovementComponent>(cEntity).Position;
        if (character.IsPlayer() || character.IsPlayerSummon() || !pOwner || !cell)
            continue;
        bodies.push_back(AuditRules::Body{World::ToInteger(cEntity), character.BaseId.Id.LogFormat(), PlaceOf(cell), pOwner->GetId(), position.x, position.y, position.z});
    }

    TiltedPhoques::Set<uint64_t> found;
    for (const auto& [cFirst, cSecond] : AuditRules::FindDoubles(bodies))
    {
        const uint64_t cPair = static_cast<uint64_t>(cFirst) << 32 | cSecond;
        found.insert(cPair);
        m_doubles.insert(cPair);
        const auto cChange = m_book.Note(AuditKinds::kNpcDouble, cPair, 0, AuditLedger::Verdict::kDiffers, aNowMs);
        LogChange(cChange, AuditKinds::kNpcDouble, cPair, 0, "the same NPC, made in two games, within a few steps of each other", aNowMs);
    }
    // A pair gone is told agreeing until its watch has closed.
    for (auto it = m_doubles.begin(); it != m_doubles.end();)
    {
        if (found.contains(*it))
        {
            ++it;
            continue;
        }
        const auto cChange = m_book.Note(AuditKinds::kNpcDouble, *it, 0, AuditLedger::Verdict::kAgrees, aNowMs);
        LogChange(cChange, AuditKinds::kNpcDouble, *it, 0, "", aNowMs);
        if (m_book.OpenForMs(AuditKinds::kNpcDouble, *it, 0, aNowMs) == 0)
            it = m_doubles.erase(it);
        else
            ++it;
    }
}

/**
 * Count the events whose window has passed, and log those a game missed.
 *
 * @param aNowMs Now.
 */
void AuditService::TakeDueEvents(const uint64_t aNowMs) noexcept
{
    for (const AuditEvents::Outcome& acOutcome : m_events.TakeDue(aNowMs))
    {
        const uint16_t cKind = acOutcome.What.Kind;
        // A joint only one game drew at a mark says nothing: the other player may be far away, or its copy held still.
        if (AuditKinds::IsBodyPoint(cKind))
        {
            JudgeBodyPoint(acOutcome, aNowMs);
            continue;
        }
        const bool cMissed = !acOutcome.MissedBy.empty();
        // A VR player's copy is posed by its owner's headset and hands, not by its animations, so an action it refuses changes nothing seen.
        const Player* pActingPlayer = cKind == AuditKinds::kAction ? PlayerOfCharacter(static_cast<uint32_t>(acOutcome.What.Subject)) : nullptr;
        const bool cPosedCopy = pActingPlayer && !pActingPlayer->IsFlat();
        const bool cRefused = !cPosedCopy && std::any_of(acOutcome.Outcomes.begin(), acOutcome.Outcomes.end(), [cKind](const int64_t aOutcome) { return AuditRules::IsRefusal(cKind, aOutcome); });
        m_book.NoteEvent(cKind, cMissed, acOutcome.GapMs, acOutcome.SeenBy.size() > 1, cRefused);
        if (cMissed || cRefused)
            LogEventProblem(acOutcome, cRefused);
        if (cKind == AuditKinds::kImpact)
            JudgeImpact(acOutcome);
    }
}

/**
 * Compare where a shot landed in each game that saw it land with where it landed in its shooter's game, count it, and log it when they differ.
 *
 * @param acOutcome The impact, once its window passed.
 */
void AuditService::JudgeImpact(const AuditEvents::Outcome& acOutcome) noexcept
{
    constexpr size_t cHitAt = AuditKinds::kImpactHitAt;
    constexpr size_t cLayerAt = AuditKinds::kImpactLayerAt;
    const auto cShooter = static_cast<uint32_t>(acOutcome.What.Subject);
    const auto cCountingIt = std::find(acOutcome.SeenBy.begin(), acOutcome.SeenBy.end(), OwnerGameOf(cShooter));
    if (cCountingIt == acOutcome.SeenBy.end())
        return;
    const auto cCounting = static_cast<size_t>(cCountingIt - acOutcome.SeenBy.begin());
    const std::optional<AuditRules::ImpactJudgement> cJudgement = AuditRules::JudgeImpacts(acOutcome.Values, cCounting);
    if (!cJudgement)
        return;
    const uint64_t cApartCm = CmOf(cJudgement->FarthestUnits);
    m_book.NoteMeasured(AuditKinds::kImpact, cJudgement->Agrees, cApartCm);
    if (cJudgement->Agrees || !MayWriteLine(AuditKinds::kImpact))
        return;
    const auto cDescribe = [this, &acOutcome](const size_t aIndex)
    {
        const std::vector<int64_t>& acValues = acOutcome.Values[aIndex];
        const int64_t cHit = acValues.size() > cHitAt ? acValues[cHitAt] : 0;
        const int64_t cLayer = acValues.size() > cLayerAt ? acValues[cLayerAt] : 0;
        const std::string cWhat = cHit != 0 ? NameCharacter(static_cast<uint32_t>(cHit)) : std::string("no actor");
        return fmt::format("{} hit {} (layer {}) at {} {} {}", NamePlayer(acOutcome.SeenBy[aIndex]), cWhat, cLayer, acValues[0], acValues[1], acValues[2]);
    };
    std::string others;
    for (size_t i = 0; i < acOutcome.SeenBy.size(); ++i)
        if (i != cCounting && acOutcome.Values[i].size() > cHitAt)
            others += "; " + cDescribe(i);
    spdlog::info("Audit: differs kind=impact tick={} {}: {} cm apart{}; {}{}", acOutcome.FirstTick, NameSubject(AuditKinds::kImpact, cShooter, acOutcome.What.Detail), cApartCm,
                 cJudgement->HitDiffers ? ", another actor hit" : "", cDescribe(cCounting), others);
}

/**
 * Compare where each game drew one joint of a player's copy at a mark with where the player's own game drew it, and log a difference that opens or ends.
 *
 * @param acOutcome The joint at that mark, once its window passed.
 * @param aNowMs Now.
 */
void AuditService::JudgeBodyPoint(const AuditEvents::Outcome& acOutcome, const uint64_t aNowMs) noexcept
{
    const auto cPlayer = static_cast<uint32_t>(acOutcome.What.Subject);
    const auto cOwnIt = std::find(acOutcome.SeenBy.begin(), acOutcome.SeenBy.end(), OwnerGameOf(cPlayer));
    if (cOwnIt == acOutcome.SeenBy.end())
        return;
    const auto cOwn = static_cast<size_t>(cOwnIt - acOutcome.SeenBy.begin());
    const uint16_t cKind = acOutcome.What.Kind;
    // One watch per joint, or a hand that is right would close the difference of the one that is wrong.
    const uint64_t cJointOfPlayer = static_cast<uint64_t>(AuditKinds::JointOfBodyPoint(acOutcome.What.Detail)) << 32 | cPlayer;
    for (size_t i = 0; i < acOutcome.SeenBy.size(); ++i)
    {
        const auto cJudged = i == cOwn ? std::nullopt : AuditRules::JudgeBodyPoint(cKind, acOutcome.Values[cOwn], acOutcome.Values[i]);
        if (!cJudged)
            continue;
        const AuditLedger::Change cChange = m_book.Note(cKind, cJointOfPlayer, acOutcome.SeenBy[i], cJudged->Result, aNowMs);
        if (cJudged->Result != AuditLedger::Verdict::kOnPurpose)
            CountApart(cKind, cJudged->Units);
        LogChange(cChange, cKind, cJointOfPlayer, acOutcome.SeenBy[i], fmt::format("drawn {} cm from where the player's own game has it", CmOf(cJudged->Units)), aNowMs);
    }
}

/**
 * Count how far apart two games had one thing they were already compared on, for the averages.
 * One half a cell away is a teleport or a place gone wrong: it differs, but one such distance would hide all the others in the average.
 *
 * @param aKind The kind.
 * @param aUnits The distance, in game units.
 */
void AuditService::CountApart(const uint16_t aKind, const int64_t aUnits) noexcept
{
    constexpr int64_t cFarthestAveragedUnits = 2048;
    if (aUnits <= cFarthestAveragedUnits)
        m_book.NoteApart(aKind, CmOf(aUnits));
}

/**
 * Find the games that tell where a character's shots land: those showing it that hook impacts, the VR games; none when its own game does not, as then no impact counts.
 *
 * @param aCharacter The shooter's server id.
 * @return Their player ids.
 */
std::vector<uint32_t> AuditService::GamesTellingImpacts(const uint32_t aCharacter) const noexcept
{
    const Player* pOwner = m_world.GetPlayerManager().GetById(OwnerGameOf(aCharacter));
    if (!pOwner || pOwner->IsFlat())
        return {};
    std::vector<uint32_t> games = GamesShowing(aCharacter);
    std::erase_if(games,
                  [this](const uint32_t aGame)
                  {
                      const Player* pPlayer = m_world.GetPlayerManager().GetById(aGame);
                      return !pPlayer || pPlayer->IsFlat();
                  });
    return games;
}

/**
 * Find the games that show an object: those whose latest report gave its lock, as each game reports the doors and containers of its player's cell.
 *
 * @param aObject The object's GameId, packed.
 * @return Their player ids.
 */
std::vector<uint32_t> AuditService::GamesShowingObject(const uint64_t aObject) const noexcept
{
    std::vector<uint32_t> games;
    const uint64_t cKey = StateKey(AuditKinds::kObjectLock, aObject, 0);
    for (const auto& [cPlayerId, cReports] : m_reports)
        if (cReports.Latest.States.contains(cKey))
            games.push_back(cPlayerId);
    return games;
}

/**
 * Tell whether an impact is of a shot a copy launched itself, in a game that does not run its shooter: no shot of its owner, so nothing to match.
 *
 * @param acRecord The impact.
 * @param aPlayerId The game that reported it, by player id.
 * @return True for a copy's own shot.
 */
bool AuditService::IsCopysOwnShot(const AuditRecord& acRecord, const uint32_t aPlayerId) const noexcept
{
    return NumberOf(acRecord, AuditKinds::kImpactOwnLaunchAt) == 1 && OwnerGameOf(static_cast<uint32_t>(acRecord.Subject)) != aPlayerId;
}

/**
 * Count a shot a copy launched itself as missed by its owner's game, and log it: the other games see a projectile its owner never fired.
 *
 * @param acRecord The impact.
 * @param aPlayerId The game that reported it, by player id.
 */
void AuditService::NoteCopysOwnShot(const AuditRecord& acRecord, const uint32_t aPlayerId) noexcept
{
    // Its owner's game never saw this shot: missed there.
    m_book.NoteEvent(AuditKinds::kImpact, true, 0, false);
    if (!MayWriteLine(AuditKinds::kImpact))
        return;
    spdlog::info("Audit: differs kind=impact tick={} {}: its copy in {} fired a shot of its own, which its game never fired", acRecord.Tick,
                 NameSubject(AuditKinds::kImpact, acRecord.Subject, acRecord.Detail), NamePlayer(aPlayerId));
}

/**
 * Count the hits whose deciding game had time to report, and log those it never saw.
 *
 * @param aNowMs Now.
 */
void AuditService::TakeDueHits(const uint64_t aNowMs) noexcept
{
    for (const AuditHits::Outcome& acHit : m_hits.TakeDue(aNowMs))
    {
        m_book.NoteEvent(AuditKinds::kHit, !acHit.Decided, 0, false);
        if (acHit.Decided || !MayWriteLine(AuditKinds::kHit))
            continue;
        spdlog::info("Audit: missed kind=hit tick={} {}: seen by {}, not by {}, the game that decides it", acHit.Tick, NameSubject(AuditKinds::kHit, acHit.Victim, acHit.Hitter),
                     NamePlayer(acHit.SeenBy), NamePlayer(acHit.DecidedBy));
    }
}

/**
 * Log a fight event a game missed or refused, in plain words; a projectile that does not exist in the other game is named once a session.
 *
 * @param acOutcome The event, once its window passed.
 * @param aRefused Whether a game refused it.
 */
void AuditService::LogEventProblem(const AuditEvents::Outcome& acOutcome, const bool aRefused) noexcept
{
    const uint16_t cKind = acOutcome.What.Kind;
    std::vector<uint32_t> refusedBy;
    std::vector<uint32_t> lackedBy;
    for (size_t i = 0; i < acOutcome.SeenBy.size() && i < acOutcome.Outcomes.size(); ++i)
    {
        if (acOutcome.Outcomes[i] == AuditKinds::kEventNoSuchFormHere)
            lackedBy.push_back(acOutcome.SeenBy[i]);
        else if (AuditRules::IsRefusal(cKind, acOutcome.Outcomes[i]))
            refusedBy.push_back(acOutcome.SeenBy[i]);
    }
    // One a mod shoots many times a minute would use up the lines of every other refusal.
    const bool cOnlyLacked = !lackedBy.empty() && refusedBy.empty() && acOutcome.MissedBy.empty();
    if ((cOnlyLacked && m_lackedForms.contains(acOutcome.What.Detail)) || !MayWriteLine(cKind))
        return;
    if (cOnlyLacked)
        m_lackedForms.insert(acOutcome.What.Detail);
    std::string refusals;
    if (aRefused && !refusedBy.empty())
        refusals += fmt::format("; refused by {}", NameGames(refusedBy));
    if (aRefused && !lackedBy.empty())
        refusals += fmt::format("; it does not exist in the game of {}", NameGames(lackedBy));
    const std::string cMisses = acOutcome.MissedBy.empty() ? std::string() : fmt::format(", not by {}", NameGames(acOutcome.MissedBy));
    spdlog::info("Audit: {} kind={} tick={} {} detail {:X}: seen by {}{}{}", aRefused ? "refused" : "missed", AuditKinds::NameOf(cKind), acOutcome.FirstTick,
                 NameSubject(cKind, acOutcome.What.Subject, acOutcome.What.Detail), acOutcome.What.Detail, NameGames(acOutcome.SeenBy), cMisses, refusals);
}

/**
 * Name the games of a list for the log.
 *
 * @param acGames The games, by player id.
 * @return Their names, joined by commas.
 */
std::string AuditService::NameGames(const std::vector<uint32_t>& acGames) const noexcept
{
    std::string names;
    for (const uint32_t cGame : acGames)
        names += (names.empty() ? "" : ", ") + NamePlayer(cGame);
    return names;
}

/**
 * Tell whether one more line of a kind may be written this minute; one that may not is counted.
 *
 * @param aKind The kind.
 * @return True when it may.
 */
bool AuditService::MayWriteLine(const uint16_t aKind) noexcept
{
    const size_t cIndex = IndexOf(aKind);
    if (m_linesThisMinute[cIndex] < kMostLines)
    {
        ++m_linesThisMinute[cIndex];
        return true;
    }
    ++m_linesHeldBack[cIndex];
    return false;
}

/**
 * Log a difference that opened or ended, in plain words; at most kMostLines of a kind a minute, the rest counted.
 *
 * @param aChange What happened to it.
 * @param aKind The kind.
 * @param aSubject What it is about.
 * @param aPlayerId The game, by player id; 0 for the server as a whole.
 * @param acWhat What differs, in words, for an opening.
 * @param aNowMs Now.
 */
void AuditService::LogChange(const AuditLedger::Change aChange, const uint16_t aKind, const uint64_t aSubject, const uint32_t aPlayerId, const std::string& acWhat,
                             const uint64_t aNowMs) noexcept
{
    if (aChange == AuditLedger::Change::kNone || !MayWriteLine(aKind))
        return;
    const std::string cWhere = aPlayerId == 0 ? std::string() : fmt::format(" in {}'s game", NamePlayer(aPlayerId));
    if (aChange == AuditLedger::Change::kOpened)
        spdlog::info("Audit: differs kind={} tick={} {}{}: {}", AuditKinds::NameOf(aKind), aNowMs, NameSubject(aKind, aSubject), cWhere, acWhat);
    else
        spdlog::info("Audit: agrees again kind={} tick={} {}{}", AuditKinds::NameOf(aKind), aNowMs, NameSubject(aKind, aSubject), cWhere);
}

/**
 * Log the differences still open as their watches are forgotten; at most kMostLines of a kind a minute, the rest counted.
 *
 * @param acForgotten Those differences.
 * @param acpWhy Why they are forgotten, in words.
 */
void AuditService::LogForgotten(const std::vector<AuditLedger::Forgotten>& acForgotten, const char* acpWhy) noexcept
{
    for (const AuditLedger::Forgotten& acGone : acForgotten)
    {
        if (!MayWriteLine(acGone.Kind))
            continue;
        const std::string cWhere = acGone.Game == 0 ? std::string() : fmt::format(" in {}'s game", NamePlayer(acGone.Game));
        spdlog::info("Audit: still differed kind={} {}{} after {} s; {}", AuditKinds::NameOf(acGone.Kind), NameSubject(acGone.Kind, acGone.Subject), cWhere,
                     acGone.OpenForMs / 1000, acpWhy);
    }
}

/**
 * Name what a record or watch is about, for the log: a character for NPC kinds, the game for the rest.
 *
 * @param aKind The kind.
 * @param aSubject The subject.
 * @param aDetail The detail, for a kind whose second actor is in it (a hit's hitter).
 * @return Its name.
 */
std::string AuditService::NameSubject(const uint16_t aKind, const uint64_t aSubject, const uint64_t aDetail) const noexcept
{
    switch (aKind)
    {
    case AuditKinds::kHit: return NameCharacter(static_cast<uint32_t>(aDetail)) + " on " + NameCharacter(static_cast<uint32_t>(aSubject));
    case AuditKinds::kAction:
    case AuditKinds::kProjectile:
    case AuditKinds::kImpact:
    case AuditKinds::kDeath:
    case AuditKinds::kNpcLife:
    case AuditKinds::kNpcPlace:
    case AuditKinds::kNpcHealth:
    case AuditKinds::kNpcMissing:
    case AuditKinds::kNpcCell:
    case AuditKinds::kNpcLegs:
    case AuditKinds::kNpcPosture:
    case AuditKinds::kNpcMount:
    case AuditKinds::kNpcKnock:
    case AuditKinds::kNpcWorn:
    case AuditKinds::kNpcDressed:
    case AuditKinds::kNpcBody:
    case AuditKinds::kNpcWeaponShown:
    case AuditKinds::kNpcLook:
    case AuditKinds::kPlayerShown:
    case AuditKinds::kPlayerWorn:
    case AuditKinds::kPlayerDressed:
    case AuditKinds::kPlayerHeld:
    case AuditKinds::kPlayerLook:
    case AuditKinds::kPlayerDown:
    case AuditKinds::kPlayerHealth:
    case AuditKinds::kNpcHeld: return NameCharacter(static_cast<uint32_t>(aSubject));
    case AuditKinds::kPlayerGrip: return fmt::format("weapon in the {} hand of {}", aSubject >> 32 ? "right" : "left", NameCharacter(static_cast<uint32_t>(aSubject)));
    case AuditKinds::kNpcDouble: return NameCharacter(static_cast<uint32_t>(aSubject >> 32)) + " and " + NameCharacter(static_cast<uint32_t>(aSubject));
    case AuditKinds::kProbe: return fmt::format("probe {:X}", aSubject);
    case AuditKinds::kLine: return NameCharacter(static_cast<uint32_t>(aSubject)) + "'s line";
    case AuditKinds::kQuestStage:
    case AuditKinds::kQuestStageSet: return fmt::format("quest {:X}", aSubject);
    case AuditKinds::kQuestObjectives: return fmt::format("quest {:X}", aSubject);
    case AuditKinds::kScene: return fmt::format("scene {:X}", aSubject);
    case AuditKinds::kQuestItem: return fmt::format("quest item {:X}", aSubject);
    case AuditKinds::kDoorOpen: return fmt::format("door {:X}", aSubject);
    case AuditKinds::kObjectLock: return fmt::format("lock of {:X}", aSubject);
    case AuditKinds::kPuzzlePiece: return fmt::format("puzzle piece {:X}", aSubject);
    case AuditKinds::kContainerContents: return fmt::format("container {:X}", aSubject);
    case AuditKinds::kActivation: return fmt::format("{:X} used by {}", aSubject, NameCharacter(static_cast<uint32_t>(aDetail)));
    case AuditKinds::kHoldOwner: return aSubject < WarState::kHolds.size() ? fmt::format("hold {:X}", WarState::kHolds[aSubject]) : fmt::format("hold {}", aSubject);
    case AuditKinds::kWarObjective: return fmt::format("war objective {}", aSubject);
    case AuditKinds::kSwitchedOff: return fmt::format("references switched off in cell {:X}", aSubject);
    case AuditKinds::kGroundItems: return fmt::format("items on the ground in cell {:X}", aSubject);
    case AuditKinds::kBodyNeck:
    case AuditKinds::kBodyHands:
    case AuditKinds::kBodyHips:
    case AuditKinds::kBodyFeet:
    {
        constexpr std::array<const char*, 6> cJoints{"neck", "left hand", "right hand", "hips", "left foot", "right foot"};
        const auto cJoint = static_cast<size_t>(aSubject >> 32);
        return fmt::format("{} of {}", cJoint < cJoints.size() ? cJoints[cJoint] : "joint", NameCharacter(static_cast<uint32_t>(aSubject)));
    }
    default: return "the game";
    }
}

/**
 * Log each kind's minute, each game's clock and what was held back, then start a new minute.
 *
 * @param aNowMs Now.
 */
void AuditService::LogMinute(const uint64_t aNowMs) noexcept
{
    for (uint16_t kind = 1; kind < AuditKinds::kCount; ++kind)
    {
        const AuditLedger::Totals& cTotals = m_book.Minute(kind);
        const uint32_t cOpen = m_book.OpenNow(kind);
        if (cTotals.Compared != 0 || cTotals.EventsInAll + cTotals.EventsMissed != 0 || cOpen != 0 || m_linesHeldBack[kind] != 0)
            spdlog::info("Audit: minute tick={} {} heldback={}", aNowMs, AuditLedger::FormatTotals(kind, cTotals, cOpen), m_linesHeldBack[kind]);
    }
    for (auto it = m_clockDelays.begin(); it != m_clockDelays.end(); ++it)
    {
        const AuditRules::ClockStats cStats = AuditRules::StatsOf(it.value());
        if (cStats.Count != 0)
            spdlog::info("Audit: minute tick={} kind=clock player={} reports={} leastms={} medianms={} mostms={}", aNowMs, it->first, cStats.Count, cStats.LeastMs, cStats.MedianMs,
                         cStats.MostMs);
    }
    if (m_eventsDropped != 0)
        spdlog::info("Audit: minute tick={} kind=dropped-events player=0 count={}", aNowMs, m_eventsDropped);
    for (const auto& [cPlayerId, cCount] : m_droppedByGames)
        spdlog::info("Audit: minute tick={} kind=dropped-events player={} count={}", aNowMs, cPlayerId, cCount);
    m_droppedByGames.clear();
    m_clockDelays.clear();
    m_linesThisMinute = {};
    m_linesHeldBack = {};
    m_eventsDropped = 0;
    m_book.EndMinute();
}

/**
 * Log each kind's session, every kind even with nothing compared, then start a new session.
 *
 * @param aNowMs Now.
 */
void AuditService::LogSession(const uint64_t aNowMs) noexcept
{
    bool anyCompared = false;
    for (uint16_t kind = 1; kind < AuditKinds::kCount; ++kind)
        anyCompared = anyCompared || m_book.Session(kind).Compared != 0 || m_book.Session(kind).EventsInAll + m_book.Session(kind).EventsMissed != 0;
    // Every kind, so a kind with nothing compared says so instead of passing for one that agreed.
    if (anyCompared)
        for (uint16_t kind = 1; kind < AuditKinds::kCount; ++kind)
            spdlog::info("Audit: session tick={} {}", aNowMs, AuditLedger::FormatTotals(kind, m_book.Session(kind), m_book.OpenNow(kind)));
    m_book.EndSession();
    m_events.Clear();
    m_hits.Clear();
    m_questions.Clear();
    m_lists.Clear();
    m_reports.clear();
    m_npcPlaces.clear();
    m_doubles.clear();
    m_lackedForms.clear();
    m_firstReportMs.clear();
}

/**
 * Name a player for the log.
 *
 * @param aPlayerId The player's id.
 * @return "player 3 'name'", or "player 3" when they have left.
 */
std::string AuditService::NamePlayer(const uint32_t aPlayerId) const noexcept
{
    if (const Player* pPlayer = m_world.GetPlayerManager().GetById(aPlayerId))
        return fmt::format("player {} '{}'", aPlayerId, pPlayer->GetUsername().c_str());
    return fmt::format("player {}", aPlayerId);
}

/**
 * Name a character for the log, by its server id and its form.
 *
 * @param aCharacter The character's server id.
 * @return "actor 1A (form 1000A2C8E)", or "actor 1A" when it is gone.
 */
std::string AuditService::NameCharacter(const uint32_t aCharacter) const noexcept
{
    const auto cEntity = static_cast<entt::entity>(aCharacter);
    if (m_world.valid(cEntity))
    {
        if (const auto* pFormId = m_world.try_get<FormIdComponent>(cEntity))
            return fmt::format("actor {:X} (form {:X})", aCharacter, pFormId->Id.LogFormat());
    }
    return fmt::format("actor {:X}", aCharacter);
}
