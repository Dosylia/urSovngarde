#include "Bot.h"
#include "AuditPlant.h"
#include "BotParse.h"
#include <filesystem>
#include "../common/BuildVersion.h"
#include "HostWhereabouts.h"
#include "RecordingChunks.h"
#include "VoteAlong.h"

#include <steam/isteamnetworkingutils.h>

#include <Messages/AssignCharacterRequest.h>
#include <Messages/DrawWeaponRequest.h>
#include <Messages/AuthenticationRequest.h>
#include <Messages/AuthenticationResponse.h>
#include <Messages/ClientReferencesMoveRequest.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/NotifyActionEvents.h>
#include <Messages/EnterExteriorCellRequest.h>
#include <Messages/EnterInteriorCellRequest.h>
#include <Messages/NotifyPlayerCellChanged.h>
#include <Messages/Message.h>
#include <Messages/NotifyActorValueChanges.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/NotifyOwnershipTransfer.h>
#include <Messages/NotifyDroppedItem.h>
#include <Messages/NotifyDroppedItemRemoved.h>
#include <Messages/NotifyDroppedItemMove.h>
#include <Messages/ClashRequest.h>
#include <Messages/ArrowNockedRequest.h>
#include <Messages/NotifyArrowNocked.h>
#include <Messages/VoiceDataRequest.h>
#include <Messages/VoiceStateRequest.h>
#include <Messages/NotifyVoiceData.h>
#include <Messages/NotifyPlayerWhereabouts.h>
#include <Messages/RequestTimeSkip.h>
#include <Messages/RequestOwnershipClaim.h>
#include <Messages/RequestActorPresence.h>
#include <Messages/RequestAuditReport.h>
#include "../common/AuditKinds.h"
#include <Messages/RequestFollowerState.h>
#include <Messages/RequestPlayerHealthUpdate.h>
#include <Messages/MountRequest.h>
#include <Messages/NotifyClash.h>
#include <Messages/NotifyWorldObjectMove.h>
#include <Messages/ActivateRequest.h>
#include <Messages/NotifyActivate.h>
#include <Messages/NotifyLockChange.h>
#include <Structs/DoorState.h>
#include <Messages/RequestReferenceEnable.h>
#include <Messages/NotifyReferenceEnable.h>
#include <Messages/RequestWorldObjectMove.h>
#include <Messages/RequestDroppedItemMove.h>
#include <Messages/RequestDroppedItemAdd.h>
#include <Messages/RequestDroppedItemRemove.h>
#include <Messages/NotifyPartyInfo.h>
#include <Messages/NotifyPartyJoined.h>
#include <Messages/PartyLeaveRequest.h>
#include <Messages/PartyChangeLeaderRequest.h>
#include <Messages/RequestWeatherChange.h>
#include <Messages/NotifyPlayerJoined.h>
#include <Messages/NotifyPlayerLeft.h>
#include <Messages/NotifyRemoveCharacter.h>
#include <Messages/DialogueRequest.h>
#include <Messages/RequestSetWaypoint.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/PlayerRespawnRequest.h>
#include <Messages/PlayerDownedRequest.h>
#include <Messages/ReviveRequest.h>
#include <Messages/CurseGiftRequest.h>
#include <Messages/CursesToGiveRequest.h>
#include <Messages/NotifyCurseGift.h>
#include <Messages/NotifyCursesToGive.h>
#include <Messages/AddTargetRequest.h>
#include <Messages/ProjectileLaunchRequest.h>
#include <Messages/SpellCastRequest.h>
#include <Messages/InterruptCastRequest.h>
#include <Messages/NotifyAddTarget.h>
#include <Messages/SafePointRequest.h>
#include <Messages/NotifyDownedState.h>
#include <Messages/RequestQuestUpdate.h>
#include <Messages/RequestWarState.h>
#include <Messages/NotifyQuestUpdate.h>
#include <Messages/RequestSceneActionDone.h>
#include <Messages/NotifySceneActionDone.h>
#include <Messages/RequestActorValueChanges.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RequestHealthChangeBroadcast.h>
#include <Messages/RequestEquipmentChanges.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/RequestFactionsChanges.h>
#include <Messages/NotifyEquipmentChanges.h>
#include <Messages/RequestOwnershipTransfer.h>
#include <Messages/RequestRespawn.h>
#include <Messages/ServerMessageFactory.h>
#include <Messages/ServerReferencesMoveRequest.h>
#include <Messages/ShiftGridCellRequest.h>
#include <Messages/RequestNpcPlugins.h>
#include <Messages/NotifyNpcPluginsDiffer.h>
#include <Messages/StringCacheUpdate.h>
#include <StringCache.h>
#include <Structs/GridCellCoords.h>

#include <Packet.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/ViewBuffer.hpp>

#include <spdlog/spdlog.h>
#include <Messages/TradeInviteRequest.h>
#include <Messages/TradeAnswerRequest.h>
#include <Messages/TradeOfferRequest.h>
#include <Messages/TradeConfirmRequest.h>
#include <Messages/TradeCancelRequest.h>
#include <Messages/TradeHandOverReport.h>
#include <Messages/TradeResumeRequest.h>
#include <base/VectorFormat.h>

#include <algorithm>
#include <ctime>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <random>
#include <regex>
#include <thread>

using namespace std::chrono_literals;

namespace
{
// Actor value ids (ActorValueInfo on the client).
constexpr uint32_t kHealth = 24;
// "no id", for a name a script used that does not resolve to anybody yet. Zero cannot serve: it is a real server
// id, and the bot that connects first to a fresh server is given exactly that one. Using zero as the sentinel made
// every self-directed action of that bot silently do nothing -- a hit that was never sent, health never recorded --
// while its script reported success for having asked.
constexpr uint32_t kNoId = 0xFFFFFFFFu;
constexpr uint32_t kMagicka = 25;
constexpr uint32_t kStamina = 26;

// Skyrim.esm forms.
constexpr uint32_t kTamriel = 0x3C;
constexpr uint32_t kSlotRight = 0x13F42;
constexpr uint32_t kSlotLeft = 0x13F43;
constexpr uint32_t kSlotBoth = 0x13F45;
// Magic effects the scripts' brews are made of: every game has them, so every game can make the brew again.
constexpr uint32_t kRestoreHealth = 0x3EB15;
constexpr uint32_t kFortifyHealth = 0x3EAF3;
constexpr uint32_t kDamageHealth = 0x3EB42;

constexpr auto kMovementPeriod = 50ms; // 20 Hz, like the client's full snapshots
constexpr float kPi = 3.14159265f;

// Movement goes unreliably, as the game's client sends it.
// STBOT_RELIABLE_MOVEMENT=1 sends it reliably, as before playback session B, for a test's run on the old behaviour.
bool MovementUnreliable() noexcept
{
    static const bool s_reliable = []
    {
        const char* pValue = std::getenv("STBOT_RELIABLE_MOVEMENT");
        return pValue && pValue[0] == '1';
    }();
    return !s_reliable;
}

// Each movement goes out at once, as the game's client sends the last movement message of its frame (no Nagle delay).
TiltedPhoques::EPacketFlags MovementFlags() noexcept
{
    return MovementUnreliable() ? TiltedPhoques::kUnreliableNoNagle : TiltedPhoques::kReliable;
}

const char* ReasonName(TiltedPhoques::Client::EDisconnectReason aReason) noexcept
{
    switch (aReason)
    {
    case TiltedPhoques::Client::kTimeout: return "timeout";
    case TiltedPhoques::Client::kLocalProblem: return "local problem";
    case TiltedPhoques::Client::kKicked: return "kicked";
    case TiltedPhoques::Client::kCannotResolve: return "cannot resolve";
    case TiltedPhoques::Client::kAborted: return "closed by us";
    case TiltedPhoques::Client::kNormal: return "normal";
    }
    return "?";
}

Vector3_NetQuantize ToNet(const glm::vec3& acValue) noexcept
{
    Vector3_NetQuantize result;
    result.x = acValue.x;
    result.y = acValue.y;
    result.z = acValue.z;
    return result;
}

Rotator2_NetQuantize ToNet(const glm::vec2& acValue) noexcept
{
    Rotator2_NetQuantize result;
    result.x = acValue.x;
    result.y = acValue.y;
    return result;
}

glm::vec3 FromNet(const Vector3_NetQuantize& acValue) noexcept
{
    return glm::vec3(acValue.x, acValue.y, acValue.z);
}

float Seconds(std::chrono::steady_clock::duration aDuration) noexcept
{
    return std::chrono::duration<float>(aDuration).count();
}

std::string Join(const std::vector<std::string>& acArgs)
{
    std::string result;
    for (const auto& arg : acArgs)
    {
        if (!result.empty())
            result += ' ';
        result += arg;
    }
    return result;
}

using BotParse::ParseFloat;
using BotParse::ParseHex;


/**
 * Read the arguments of the script line "loot": which way the stacks go, then each stack as <base>:<count>[:tempered].
 *
 * @param acArgs The line's words after "loot".
 * @param aSkyrimModId The id the server gave Skyrim.esm, which every base form id here belongs to.
 * @param aMove Receives which way the stacks go.
 * @param aItems Receives the stacks, each count positive.
 * @return False when a word cannot be read, a count is not positive or no stack is named.
 */
bool ParseLootMove(const std::vector<std::string>& acArgs, const uint32_t aSkyrimModId, LootMove& aMove, std::vector<Inventory::Entry>& aItems) noexcept
{
    if (acArgs.size() < 2)
        return false;
    if (acArgs[0] == "take")
        aMove = LootMove::Take;
    else if (acArgs[0] == "give")
        aMove = LootMove::Give;
    else if (acArgs[0] == "put")
        aMove = LootMove::Put;
    else
        return false;

    for (size_t i = 1; i < acArgs.size(); ++i)
    {
        uint32_t baseId = 0;
        int32_t count = 0;
        std::string mark;
        if (!BotParse::ParseStack(acArgs[i], baseId, count, mark))
            return false;
        const bool cTempered = mark == "tempered";
        if (!mark.empty() && !cTempered)
            return false;

        Inventory::Entry item{};
        item.BaseId = GameId(aSkyrimModId, baseId);
        item.Count = count;
        if (cTempered)
            item.ExtraHealth = BotParse::kFineTemper;
        aItems.push_back(item);
    }
    return true;
}

/**
 * Describe a brew's effects for the log: the magic effect, magnitude and duration of each.
 *
 * @param acEffects The brew's effects.
 * @return For example "3EB15 25.0 for 0 s, 3EAF3 30.0 for 60 s".
 */
std::string DescribeEffects(const Vector<Inventory::EffectItem>& acEffects)
{
    std::string text;
    for (const Inventory::EffectItem& effect : acEffects)
    {
        if (!text.empty())
            text += ", ";
        text += fmt::format("{:X} {:.1f} for {} s", effect.EffectId.BaseId, effect.Magnitude, effect.Duration);
    }
    return text;
}

/**
 * Describe what of an item was brewed in a player's game, for the log.
 *
 * @param acItem The item.
 * @return For example ", a brewed potion: 3EB15 25.0 for 0 s"; empty for an item without a brew.
 */
std::string DescribeBrews(const Inventory::Entry& acItem)
{
    std::string text;
    if (!acItem.BrewedPotion.IsEmpty())
        text += fmt::format(", a brewed {}: {}", acItem.BrewedPotion.IsPoison ? "poison" : "potion", DescribeEffects(acItem.BrewedPotion.Effects));
    if (!acItem.BrewedPoison.IsEmpty())
        text += fmt::format(", poisoned with a brewed poison, {} uses: {}", acItem.ExtraPoisonCount, DescribeEffects(acItem.BrewedPoison.Effects));
    return text;
}

/**
 * Make one effect of a brew the scripts drop.
 *
 * @param aSkyrimModId The server's id of Skyrim.esm.
 * @param aMagicEffect The magic effect, a Skyrim.esm form.
 * @param aMagnitude Its magnitude.
 * @param aDuration Its duration in seconds; 0 for an effect that acts at once.
 * @return The effect.
 */
Inventory::EffectItem MakeScriptEffect(const uint32_t aSkyrimModId, const uint32_t aMagicEffect, const float aMagnitude, const int32_t aDuration) noexcept
{
    Inventory::EffectItem effect{};
    effect.EffectId = GameId(aSkyrimModId, aMagicEffect);
    effect.Magnitude = aMagnitude;
    effect.Duration = aDuration;
    return effect;
}
} // namespace

std::atomic<bool> Bot::s_stopRequested{false};

/**
 * Ask every bot in this process to end its run as soon as it can, saving what it was recording (Ctrl+C, the console closing).
 */
void Bot::RequestStop() noexcept
{
    s_stopRequested = true;
}

Bot::Bot(BotOptions aOptions, std::vector<Command> aScript) noexcept
    : m_options(std::move(aOptions))
    , m_script(std::move(aScript))
{
    m_start = m_options.Start;
    // "party lead" anywhere in the script counts from the start: the party is formed as this bot connects, before
    // the script's first line runs, and a bot made leader otherwise leaves at once (follower pair, 2026-10-07).
    for (const Command& command : m_script)
        if (command.Name == "party" && !command.Args.empty() && command.Args[0] == "lead")
            m_keepLeadership = true;
}

/**
 * Pump the network and the script until the script says stop, the run limit passes or a stop is asked for; save what is being recorded.
 *
 * @return The verdict: 0 when every check passed, 1 when one failed, 2 when none ran.
 */
int Bot::Run() noexcept
{
    m_lastTick = Clock::now();
    m_connectAt = m_lastTick;

    // Its own reference point: m_lastTick moves every iteration, so measuring against that compares ten
    // milliseconds to the deadline and never trips.
    const auto runStart = Clock::now();

    bool ranOutOfTime = false;
    while (m_phase != Phase::Stopped && !s_stopRequested)
    {
        Update(); // network: OnConnected, OnConsume and OnDisconnected fire from here
        Tick();

        if (m_options.MaxRuntime > 0.f && Seconds(Clock::now() - runStart) > m_options.MaxRuntime)
        {
            ranOutOfTime = true;
            spdlog::error("[script] out of time after {:.0f}s in phase {}; the script did not finish", m_options.MaxRuntime, static_cast<int>(m_phase));
            m_failures.push_back(fmt::format("run did not finish within {:.0f}s", m_options.MaxRuntime));
            break;
        }

        std::this_thread::sleep_for(10ms);
    }
    (void)ranOutOfTime;

    // However the run ended, what the session recorder holds is kept: a session that stops early loses nothing.
    if (m_sessionRecorder.IsRecording())
        SaveRecordingPiece();

    // The exit code is the verdict, so a run can be checked by a script instead of read by a person.
    //
    // A run that never reached the world is a failure even with nothing to report: on 2026-09-25 a version
    // mismatch refused the bot at the door, no check ever ran, and the suite reported a clean pass four times in
    // a row. Silence is not success.
    if (m_checksPassed == 0 && m_failures.empty())
    {
        spdlog::error("[script] the script ran no checks; the bot never got far enough to test anything");
        return 2;
    }

    if (!m_failures.empty())
    {
        spdlog::error("[script] {} of {} checks failed", m_failures.size(), m_failures.size() + m_checksPassed);
        for (const auto& failure : m_failures)
            spdlog::error("  {}", failure);
        return 1;
    }

    if (m_checksPassed)
        spdlog::info("[script] all {} checks passed", m_checksPassed);

    return 0;
}

template <class T> bool Bot::SendMsg(const T& acMessage, TiltedPhoques::EPacketFlags aFlags) noexcept
{
    if (!IsConnected())
        return false;

    TiltedPhoques::Buffer buffer(1 << 16);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    writer.WriteBits(0, 8); // the packet layer uses the first byte

    acMessage.Serialize(writer);
    TiltedPhoques::PacketView packet(reinterpret_cast<char*>(buffer.GetWriteData()), static_cast<uint32_t>(writer.Size()));

    Client::Send(&packet, aFlags);
    return true;
}

// The trade lines live in BotTrade.cpp, which sends these through the template above.
template bool Bot::SendMsg<TradeInviteRequest>(const TradeInviteRequest&, TiltedPhoques::EPacketFlags) noexcept;
template bool Bot::SendMsg<TradeAnswerRequest>(const TradeAnswerRequest&, TiltedPhoques::EPacketFlags) noexcept;
template bool Bot::SendMsg<TradeOfferRequest>(const TradeOfferRequest&, TiltedPhoques::EPacketFlags) noexcept;
template bool Bot::SendMsg<TradeConfirmRequest>(const TradeConfirmRequest&, TiltedPhoques::EPacketFlags) noexcept;
template bool Bot::SendMsg<TradeCancelRequest>(const TradeCancelRequest&, TiltedPhoques::EPacketFlags) noexcept;
template bool Bot::SendMsg<TradeHandOverReport>(const TradeHandOverReport&, TiltedPhoques::EPacketFlags) noexcept;
template bool Bot::SendMsg<TradeResumeRequest>(const TradeResumeRequest&, TiltedPhoques::EPacketFlags) noexcept;

void Bot::UpdateSpeech(Clock::time_point aNow) noexcept
{
    const auto cElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(aNow - m_speechStart).count();
    while (m_speechNext < m_speech.size() && m_speech[m_speechNext].AtMs <= cElapsedMs)
    {
        VoiceDataRequest request{};
        request.Sequence = m_voiceSequence++;
        request.Data.assign(m_speech[m_speechNext].Bytes.begin(), m_speech[m_speechNext].Bytes.end());
        SendMsg(request, TiltedPhoques::kUnreliable);
        if (++m_speechNext == m_speech.size())
            spdlog::info("[script] speak: all {} pieces sent", m_speech.size());
    }
}

void Bot::OnConsume(const void* apData, uint32_t aSize)
{
    ServerMessageFactory factory;
    TiltedPhoques::ViewBuffer buf(reinterpret_cast<uint8_t*>(const_cast<void*>(apData)), aSize);
    TiltedPhoques::Buffer::Reader reader(&buf);

    auto pMessage = factory.Extract(reader);
    if (!pMessage)
    {
        spdlog::warn("Could not parse a {} byte packet from the server", aSize);
        return;
    }

    HandleMessage(*pMessage);
}

void Bot::OnConnected()
{
    spdlog::info("Connected to {}; authenticating as '{}', version {}", m_options.Server, m_options.Name, BuildVersion::Commit());
    StringCache::Get().Clear();
    SendAuthentication();
    m_phase = Phase::Authenticating;
    m_phaseStart = Clock::now();
}

/**
 * Forget what the lost connection said, keep what was being recorded, and connect again unless the script disconnected on purpose.
 *
 * @param aReason Why the connection ended.
 */
void Bot::OnDisconnected(EDisconnectReason aReason)
{
    spdlog::warn("Disconnected ({})", ReasonName(aReason));
    // What was recorded until now is kept at once: the connection may not come back before the run ends.
    if (m_sessionRecorder.IsRecording())
        SaveRecordingPiece();
    // The host is looked for again after a reconnect, wherever their whereabouts put them then.
    m_scoutedPlace.reset();
    m_scoutCell = GameId{};
    m_serverId = 0;
    m_ownershipEpoch = 0;
    m_hasCharacter = false;
    m_gridReported = false;
    // Everything known about the world came from a connection that no longer exists. Keeping it means a check after
    // a reconnect can be satisfied by a value the server never resent, which is the opposite of what these tests are
    // for: after reconnecting, anything the bot knows must have arrived again.
    m_actors.clear();
    m_players.clear();
    m_downStates.clear();
    m_respawnPoints.clear();
    m_lastRefusal = "none";
    m_addTargets.clear();
    m_names.clear();
    m_drops.clear();
    m_dropPlaces.clear();
    m_leftParty = false;

    if (m_phase == Phase::Stopped || m_phase == Phase::Detached)
        return;

    // Like the client: try again in a few seconds, and carry on with the script once back in the world.
    m_phase = Phase::Idle;
    m_connectAt = Clock::now() + 5s;
    spdlog::info("Reconnecting in 5 s");
}

// A bad connection for what this bot sends, from environment variables, so a test can see how the other side copes.
// STBOT_FAKE_LAG_MS delays every packet, STBOT_FAKE_LOSS_PCT drops that share, STBOT_FAKE_REORDER_PCT delays that share 40 ms more.
void Bot::ApplyFakeNetwork() noexcept
{
    static bool s_applied = false;
    if (s_applied)
        return;
    s_applied = true;
    if (!MovementUnreliable())
        spdlog::info("Movement sent reliably (STBOT_RELIABLE_MOVEMENT), as before playback session B");

    const auto number = [](const char* acpName) -> float
    {
        const char* pValue = std::getenv(acpName);
        return pValue ? static_cast<float>(std::atof(pValue)) : 0.f;
    };
    const float cLag = number("STBOT_FAKE_LAG_MS");
    const float cLoss = number("STBOT_FAKE_LOSS_PCT");
    const float cReorder = number("STBOT_FAKE_REORDER_PCT");
    if (cLag <= 0.f && cLoss <= 0.f && cReorder <= 0.f)
        return;

    ISteamNetworkingUtils* pUtils = SteamNetworkingUtils();
    pUtils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketLag_Send, static_cast<int32>(cLag));
    pUtils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLoss_Send, cLoss);
    pUtils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketReorder_Send, cReorder);
    pUtils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketReorder_Time, 40);
    spdlog::info("Fake network on what this bot sends: {:.0f} ms lag, {:.1f}% lost, {:.1f}% 40 ms late", cLag, cLoss, cReorder);
}

/**
 * Send an audit report a test plants: an hour this bot's game shows, or a test event it saw now; or keep a state to report at every mark.
 *
 * @param acArgs "time <hour>", "probe <hex subject>", or "keep ..." (KeepAuditState).
 * @return True: the script goes on whatever happened.
 */
bool Bot::RunAuditCommand(const std::vector<std::string>& acArgs) noexcept
{
    if (!acArgs.empty() && acArgs[0] == "keep")
    {
        KeepAuditState({acArgs.begin() + 1, acArgs.end()});
        return true;
    }
    RequestAuditReport report{};
    report.SampleTick = GetClock().GetCurrentTick();
    // Without the server's clock a probe would read as a state, and a state as of no moment.
    if (report.SampleTick == 0)
    {
        spdlog::error("[script] audit: this bot has no server clock yet");
        return true;
    }
    float hour = 0.f;
    uint32_t subject = 0;
    if (acArgs.size() >= 2 && acArgs[0] == "time" && ParseFloat(acArgs[1], hour))
        report.Records.push_back(AuditRecord{AuditKinds::kGameTime, 0, 0, 0, {static_cast<int64_t>(std::lround(hour * 1000.f)), 0}});
    else if (acArgs.size() >= 2 && acArgs[0] == "probe" && ParseHex(acArgs[1], subject))
        report.Records.push_back(AuditRecord{AuditKinds::kProbe, subject, 0, report.SampleTick, {}});
    else
    {
        spdlog::error("[script] audit needs 'time <hour>', 'probe <hex subject>' or 'keep <kind> me|other|npc <number ...>'");
        return true;
    }
    SendMsg(report);
    spdlog::info("[script] audit {} sent at tick {}", acArgs[0], report.SampleTick);
    return true;
}

/**
 * Keep a state to report at every mark of the server's clock, as a game does, in place of the one kept of the same kind, subject and detail.
 *
 * @param acArgs "none" to keep nothing more, or "<kind> me|other|npc[/<detail>] <number ...>": a number, "form:<hex>" for a Skyrim form's mod and base, or "pieces:<hex>,..." for worn pieces.
 */
void Bot::KeepAuditState(const std::vector<std::string>& acArgs) noexcept
{
    if (!acArgs.empty() && acArgs[0] == "none")
    {
        m_auditStates.clear();
        spdlog::info("[script] audit: no state kept any more");
        return;
    }
    uint16_t kind = acArgs.size() >= 2 ? AuditKinds::kNone + 1 : AuditKinds::kCount;
    while (kind < AuditKinds::kCount && acArgs[0] != AuditKinds::NameOf(kind))
        ++kind;
    // "me/1": the record's second key, as the hand of a weapon (AuditKinds::kPlayerGrip), goes after the one it is of.
    const std::string cOfWhom = acArgs.size() >= 2 ? acArgs[1].substr(0, acArgs[1].find('/')) : "";
    const uint64_t cDetail = acArgs.size() >= 2 && cOfWhom.size() < acArgs[1].size() ? std::strtoull(acArgs[1].c_str() + cOfWhom.size() + 1, nullptr, 10) : 0;
    uint32_t subject = cOfWhom == "me" ? m_serverId : 0;
    for (const auto& actor : m_actors)
    {
        const bool cIsOwnNpc = actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId;
        const bool cIsOther = actor.IsPlayer && actor.ServerId != m_serverId;
        if ((cOfWhom == "npc" && cIsOwnNpc) || (cOfWhom == "other" && cIsOther))
            subject = actor.ServerId;
    }
    AuditRecord record{kind, subject, cDetail, 0, {}};
    const bool cIsRead = kind < AuditKinds::kCount && subject != 0 && AuditPlant::ReadNumbers({acArgs.begin() + std::min<size_t>(acArgs.size(), 2), acArgs.end()}, m_skyrimModId, record.Numbers);
    if (!cIsRead)
    {
        spdlog::error("[script] audit keep: a kind this build does not know, nobody to tell it of, or a number it cannot read");
        return;
    }
    std::erase_if(m_auditStates, [&record](const AuditRecord& acKept) { return acKept.Kind == record.Kind && acKept.Subject == record.Subject && acKept.Detail == record.Detail; });
    m_auditStates.push_back(std::move(record));
    spdlog::info("[script] audit: {} of {:X} is reported at every mark from now on", acArgs[0], subject);
}

/**
 * Report the states kept (KeepAuditState), once at each new mark of the server's clock.
 */
void Bot::ReportAuditStates() noexcept
{
    const uint64_t cTick = GetClock().GetCurrentTick();
    const uint64_t cMark = AuditKinds::MarkOf(cTick);
    if (cTick == 0 || m_auditStates.empty() || cMark == m_lastAuditMark)
        return;
    m_lastAuditMark = cMark;
    RequestAuditReport report{};
    report.SampleTick = cTick;
    report.Records.assign(m_auditStates.begin(), m_auditStates.end());
    SendMsg(report);
}

// The NPCs this bot runs, as a game reports what it has loaded, with whom they fight ("npc fights").
void Bot::SendPresence() noexcept
{
    m_lastPresence = Clock::now();
    RequestActorPresence request{};
    for (const auto& actor : m_actors)
        if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
            request.Actors.push_back({actor.ServerId, ActorPresenceKind::Own, actor.Dead, actor.Dead ? 0u : m_npcFightTarget.value_or(0)});
    if (!request.Actors.empty())
        SendMsg(request);
}

/**
 * One step of the bot: a recording piece when due, then what its phase does (connect, look for the host, move, run the script).
 */
void Bot::Tick() noexcept
{
    const auto now = Clock::now();
    const float dt = Seconds(now - m_lastTick);
    m_lastTick = now;

    SaveRecordingPieceWhenDue();

    switch (m_phase)
    {
    case Phase::Idle:
        if (now >= m_connectAt)
        {
            ApplyFakeNetwork();
            spdlog::info("Connecting to {}", m_options.Server);
            if (Connect(m_options.Server))
            {
                m_phase = Phase::Connecting;
                m_phaseStart = now;
            }
            else
            {
                spdlog::error("Connect() refused '{}'; retrying in 5 s", m_options.Server);
                m_connectAt = now + 5s;
            }
        }
        break;
    case Phase::Connecting:
        if (now - m_phaseStart > 15s)
        {
            spdlog::error("No connection after 15 s (is the server up, is the address right?)");
            Close();
            m_phase = Phase::Idle;
            m_connectAt = now + 5s;
        }
        break;
    case Phase::Authenticating:
        if (now - m_phaseStart > 10s)
        {
            spdlog::error("No answer to the authentication after 10 s");
            Close();
            m_phase = Phase::Idle;
            m_connectAt = now + 5s;
        }
        break;
    case Phase::Scouting:
        if (Host() && m_options.Unseen)
            GoInUnseen();
        else if (Host())
            Assign();
        else if (m_options.Standalone && Seconds(now - m_connectAt) >= m_options.HostTimeout)
        {
            UseEmptyBody();
            Assign();
        }
        else if (now - m_phaseStart > 5s)
        {
            spdlog::info("No player character seen around ({:.0f}, {:.0f}) yet; is the host in game there? Asking again", m_start ? m_start->x : 0.f, m_start ? m_start->y : 0.f);
            Scout();
        }
        break;
    case Phase::Assigning:
        if (now - m_phaseStart > 5s)
        {
            spdlog::warn("No answer to the character assignment after 5 s; asking again");
            Assign();
        }
        break;
    case Phase::InWorld:
        // A real client tells the server every time it crosses into a new grid square, and the server decides who
        // is in range of whom from that. The bot said it once, on arriving, and then never again -- so a bot that
        // walked ten cells was still, as far as the server was concerned, standing where it started. Nothing that
        // depends on range could be tested at all, which is most of what happens when players separate.
        {
            const auto grid = GridCellCoords::CalculateGridCellCoords(m_position.x, m_position.y);
            // Indoors there are no grid squares: announcing one would tell the server the bot is outdoors.
            if (!IsIndoors() && (!m_gridReported || grid.X != m_reportedGridX || grid.Y != m_reportedGridY))
            {
                if (m_gridReported)
                    spdlog::info("Grid change: ({}, {}) -> ({}, {})", m_reportedGridX, m_reportedGridY, grid.X, grid.Y);
                m_reportedGridX = grid.X;
                m_reportedGridY = grid.Y;
                m_gridReported = true;
                if (m_standaloneCell)
                    m_cell = GameId{};  // recomputed for the new square by SendCellEntry
                SendCellEntry();
            }
        }
        if (!m_replaying && !m_quiet && now - m_lastMovement >= kMovementPeriod)
            SendMovement();
        if (m_speechNext < m_speech.size())
            UpdateSpeech(now);
        if (m_npcFightTarget && now - m_lastPresence >= 2s)
            SendPresence();
        ReportAuditStates();
        if (m_healthRestorePending && now >= m_healthRestoreAt)
        {
            m_healthRestorePending = false;
            SendHealth(m_maxHealth);
        }
        RunScript();
        break;
    case Phase::Detached:
        RunScript();
        break;
    case Phase::Stopped:
        break;
    }

    (void)dt;
}

void Bot::SendAuthentication() noexcept
{
    AuthenticationRequest request{};
    request.DiscordId = 0;
    request.SKSEActive = false;
    request.MO2Active = false;
    request.Token = m_options.Password.c_str();
    request.Version = BuildVersion::Commit();
    request.Protocol = BUILD_PROTOCOL;
    request.Username = m_options.Name.c_str();
    request.Level = 1;
    request.IsFlat = m_options.Flat;
    // An unseen bot only watches: the server keeps it out of parties, sleep votes and NPC ownership.
    request.IsWatcher = m_options.Unseen;

    Mods::Entry skyrim{};
    skyrim.Filename = "Skyrim.esm";
    skyrim.Id = 0;
    skyrim.IsLite = false;
    request.UserMods.ModList.push_back(skyrim);
    // A worldspace in another plugin ("--plugin Dragonborn.esm"): a real client lists every plugin it has, and the
    // server only knows a plugin someone listed.
    if (m_options.WorldSpacePlugin != "Skyrim.esm")
    {
        Mods::Entry plugin{};
        plugin.Filename = m_options.WorldSpacePlugin.c_str();
        plugin.Id = 1;
        plugin.IsLite = false;
        request.UserMods.ModList.push_back(plugin);
    }

    SendMsg(request);
}

/**
 * Ask the server for the players around where the host is thought to be: a grid shift outdoors, or the host's interior.
 */
void Bot::Scout() noexcept
{
    if (!m_start)
        m_start = GuessStart();
    if (!m_start)
    {
        spdlog::warn("No idea where the host is: pass --x and --y, or --hostlog with the host's tp_client.log. Trying the world origin");
        m_start = glm::vec2(0.f, 0.f);
    }

    // Indoors there is no grid to shift to: entering the host's interior is what makes the server send its players.
    if (m_worldSpace == GameId{} && m_scoutCell != GameId{})
    {
        EnterInteriorCellRequest enter{};
        enter.CellId = m_scoutCell;
        SendMsg(enter);
        spdlog::info("Looking for a player character in interior cell {:X}:{:X}", m_scoutCell.ModId, m_scoutCell.BaseId);
        m_phase = Phase::Scouting;
        m_phaseStart = Clock::now();
        return;
    }

    const auto grid = GridCellCoords::CalculateGridCellCoords(m_start->x, m_start->y);

    ShiftGridCellRequest request{};
    request.WorldSpaceId = m_worldSpace;
    request.PlayerCell = GameId{};
    request.CenterCoords = grid;
    SendMsg(request);

    spdlog::info("Looking for a player character around ({:.0f}, {:.0f}), grid ({}, {})", m_start->x, m_start->y, grid.X, grid.Y);
    m_phase = Phase::Scouting;
    m_phaseStart = Clock::now();
}

/**
 * Look for the host where the server's whereabouts put them, instead of at the guessed start: a town's own worldspace or an interior.
 *
 * @param acHost The host's whereabouts entry.
 */
void Bot::ScoutWhereThePlayerIs(const NotifyPlayerWhereabouts::Entry& acHost) noexcept
{
    if (m_scoutedPlace && HostWhereabouts::IsSamePlace(*m_scoutedPlace, acHost))
        return;
    m_scoutedPlace = acHost;

    m_worldSpace = acHost.WorldSpaceId;
    m_scoutCell = acHost.WorldSpaceId == GameId{} ? acHost.CellId : GameId{};
    m_start = glm::vec2(acHost.Position.x, acHost.Position.y);
    spdlog::info("Whereabouts put player {} in '{}' (worldspace {:X}:{:X}, cell {:X}:{:X}); looking there", acHost.PlayerId, acHost.Place.c_str(), acHost.WorldSpaceId.ModId,
                 acHost.WorldSpaceId.BaseId, acHost.CellId.ModId, acHost.CellId.BaseId);
    Scout();
}

/**
 * Keep an unseen bot where the host is, by their whereabouts: look for them there while scouting, and follow them there once in.
 * A load door takes the host out of the bot's range, so their own moves from the new cell never reach it; the whereabouts still do.
 *
 * @param acHost The host's whereabouts entry.
 */
void Bot::WatchWhereThePlayerIs(const NotifyPlayerWhereabouts::Entry& acHost) noexcept
{
    if (m_phase == Phase::Scouting && !Host())
    {
        ScoutWhereThePlayerIs(acHost);
        return;
    }
    if (m_phase != Phase::InWorld || !HostWhereabouts::IsElsewhere(acHost, m_cell, m_worldSpace))
        return;
    spdlog::info("Whereabouts put player {} in '{}' (cell {:X}:{:X}), away from this bot; following", acHost.PlayerId, acHost.Place.c_str(), acHost.CellId.ModId,
                 acHost.CellId.BaseId);
    EnterCellAt(acHost.CellId, acHost.WorldSpaceId, glm::vec3(acHost.Position.x, acHost.Position.y, acHost.Position.z));
}

/**
 * Enter the world without a character, in the host's cell, for a bot that only watches (`unseen`).
 */
void Bot::GoInUnseen() noexcept
{
    const KnownPlayer* pHost = Host();
    m_phase = Phase::InWorld;
    m_phaseStart = Clock::now();
    spdlog::info("Watching unseen, with no character: no game draws this bot; following player {} '{}'", pHost->PlayerId, pHost->Name);
    FollowHostIntoCell(pHost->CellId, pHost->WorldSpaceId);
}

/**
 * Take part in the shared time skip vote as `votealong` says: confirm when last, end the rest after an agreed skip.
 *
 * @param acNotice Where the vote stands, as the server just sent it.
 */
void Bot::AnswerTimeSkip(const NotifyTimeSkip& acNotice) noexcept
{
    if (!m_options.VoteAlong)
        return;
    const auto cAnswer = VoteAlong::Answer(acNotice, m_options.Name);
    if (!cAnswer)
        return;
    SendMsg(*cAnswer);
    if (cAnswer->SkipStep == RequestTimeSkip::Step::kConfirm)
        spdlog::info("Time skip: the last one missing; confirmed {:.2f} h", cAnswer->Hours);
    else
        spdlog::info("Time skip: agreed; told the server this bot is awake");
}

/**
 * Save what the session recorder holds as one piece named by when it started, then go on recording the same way.
 */
void Bot::SaveRecordingPiece() noexcept
{
    const bool cPlayersOnly = m_sessionRecorder.PlayersOnly();
    m_sessionRecorder.Stop();

    const std::string cName = RecordingChunks::ChunkName(RecordingChunks::ToLocalTime(m_pieceStartedAt));

    std::error_code error;
    std::filesystem::create_directories("captures", error);
    const size_t cWritten = m_sessionRecorder.Entries() > 0 ? m_sessionRecorder.Save("captures/" + cName) : 0;
    spdlog::info("[script] recording piece saved: {} characters, {} entries, {} files written as captures/{}-<id>.cap", m_sessionRecorder.Characters(),
                 m_sessionRecorder.Entries(), cWritten, cName);

    m_sessionRecorder.Start(Clock::now(), cPlayersOnly);
    m_pieceStart = Clock::now();
    m_pieceStartedAt = std::chrono::system_clock::now();
}

/**
 * Save a recording piece once `recordsession start ... every <seconds>` has run that long.
 */
void Bot::SaveRecordingPieceWhenDue() noexcept
{
    if (m_pieceEvery > 0.f && m_sessionRecorder.IsRecording() && Seconds(Clock::now() - m_pieceStart) >= m_pieceEvery)
        SaveRecordingPiece();
}

void Bot::UseEmptyBody() noexcept
{
    if (m_hasBody)
        return;

    m_appearance = TiltedPhoques::String{};
    m_changeFlags = 0;
    m_faceTints = Tints{};
    m_inventory = Inventory{};
    m_cell = GameId{};
    m_position = glm::vec3(m_start ? m_start->x : 0.f, m_start ? m_start->y : 0.f, 0.f);
    m_yaw = 0.f;
    m_hasBody = true;

    spdlog::info("No host found in {:.0f}s; going in standalone with an empty body at ({:.0f}, {:.0f}). Nothing will render this bot; it is here to exercise the protocol.", m_options.HostTimeout,
                 m_position.x, m_position.y);
}

void Bot::Assign() noexcept
{
    const KnownPlayer* pHost = Host();
    if (!pHost && !m_hasBody)
    {
        m_phase = Phase::Scouting;
        return;
    }

    if (pHost && !m_hasBody)
    {
        // Cloned from the host: the receiving game builds this body from data it has already accepted once.
        m_appearance = pHost->AppearanceBuffer;
        m_changeFlags = pHost->ChangeFlags;
        m_faceTints = pHost->FaceTints;
        m_inventory = Inventory{};
        for (const auto& entry : pHost->InventoryContent.Entries)
            if (entry.BaseId.ModId == m_skyrimModId)
                m_inventory.Entries.push_back(entry);

        m_position = pHost->Position + glm::vec3(m_options.Spacing, 0.f, 0.f);
        m_yaw = pHost->Rotation.y;
        m_cell = pHost->CellId;
        m_hasBody = true;

        spdlog::info("Body cloned from player {} '{}': {} bytes of appearance, {} face tints, {} of {} inventory entries kept (Skyrim.esm only)", pHost->PlayerId, pHost->Name, m_appearance.size(),
                     m_faceTints.Entries.size(), m_inventory.Entries.size(), pHost->InventoryContent.Entries.size());
    }

    std::random_device device;
    m_cookie = device();

    AssignCharacterRequest request{};
    request.Cookie = m_cookie;
    request.ReferenceId = GameId(0, 0x14); // "the player": the server keys a player character on exactly this id
    request.FormId = GameId{};
    request.CellId = m_cell;
    request.WorldSpaceId = m_worldSpace;
    request.Position = ToNet(m_position);
    request.Rotation = ToNet(glm::vec2(0.f, m_yaw));
    request.ChangeFlags = m_changeFlags;
    request.AppearanceBuffer = m_appearance;
    request.FaceTints = m_faceTints;
    request.CurrentActorData.InitialInventory = m_inventory;
    request.CurrentActorData.InitialActorValues.ActorValuesList[kHealth] = m_health;
    request.CurrentActorData.InitialActorValues.ActorValuesList[kMagicka] = 100.f;
    request.CurrentActorData.InitialActorValues.ActorValuesList[kStamina] = 100.f;
    request.CurrentActorData.InitialActorValues.ActorMaxValuesList[kHealth] = m_maxHealth;
    request.CurrentActorData.InitialActorValues.ActorMaxValuesList[kMagicka] = 100.f;
    request.CurrentActorData.InitialActorValues.ActorMaxValuesList[kStamina] = 100.f;
    request.CurrentActorData.IsDead = false;
    request.CurrentActorData.IsWeaponDrawn = false;
    SendMsg(request);

    if (pHost)
        spdlog::info("Asked for a character at ({:.0f}), {:.0f} units from player {}", m_position, m_options.Spacing, pHost->PlayerId);
    else
        spdlog::info("Asked for a character at ({:.0f}), standalone", m_position);
    m_phase = Phase::Assigning;
    m_phaseStart = Clock::now();
}

/**
 * Whether the bot stands in an interior: it has a real cell and no worldspace.
 * A bot outdoors without a worldspace stands in a stand-in cell made for its grid square.
 */
bool Bot::IsIndoors() const noexcept
{
    return m_worldSpace == GameId{} && m_cell != GameId{} && !m_standaloneCell;
}

void Bot::SendCellEntry() noexcept
{
    if (IsIndoors())
    {
        EnterInteriorCellRequest interior{};
        interior.CellId = m_cell;
        SendMsg(interior);
        spdlog::info("Cell entry sent: interior cell {:X}:{:X}", m_cell.ModId, m_cell.BaseId);
        return;
    }

    const auto grid = GridCellCoords::CalculateGridCellCoords(m_position.x, m_position.y);

    // A standalone bot has no real cell, and an empty one is indistinguishable from "no cell at all": the server's
    // CellIdComponent is truthy only when its Cell is set, and HandleExteriorCellEnter raises the cell-change
    // event -- the one that re-sends a character to everyone still in range of it -- only for a player that
    // already had a cell. So a bot with an empty cell could walk the length of Solstheim and the server would
    // never tell anybody. A synthetic id per grid square fixes that; nothing reads it except interior comparisons,
    // and a bot standing in a worldspace is never in an interior.
    if (m_cell == GameId{})
    {
        m_standaloneCell = true;
        m_cell = GameId{0, 0x100000u | ((static_cast<uint32_t>(grid.X) & 0xFFFu) << 12) | (static_cast<uint32_t>(grid.Y) & 0xFFFu)};
    }

    EnterExteriorCellRequest enter{};
    enter.WorldSpaceId = m_worldSpace;
    enter.CellId = m_cell;
    enter.CurrentCoords = grid;

    // Close to the game's walk: its centre trails the player and moves once the player is two cells from it; here by one cell.
    // The game sends that shift before the cell entry. Further than two is a teleport, after which it loads around the player.
    if (m_gridShiftLags)
    {
        GridCellCoords centre = m_lagCentre.value_or(grid);
        const auto follow = [](int32_t& aCentre, const int32_t aStanding)
        {
            const int32_t cAway = aStanding - aCentre;
            if (std::abs(cAway) > 2)
                aCentre = aStanding;
            else if (std::abs(cAway) == 2)
                aCentre += cAway / 2;
        };
        follow(centre.X, grid.X);
        follow(centre.Y, grid.Y);

        const bool cShift = !m_lagCentre || *m_lagCentre != centre;
        if (cShift)
        {
            ShiftGridCellRequest shift{};
            shift.WorldSpaceId = m_worldSpace;
            shift.PlayerCell = m_cell;
            shift.CenterCoords = centre;
            SendMsg(shift);
        }
        m_lagCentre = centre;
        SendMsg(enter);
        spdlog::info("Cell entry sent: grid ({}, {}), centre ({}, {}){}", grid.X, grid.Y, centre.X, centre.Y, cShift ? ", shifted" : ", not shifted");
        return;
    }

    SendMsg(enter);

    // A real client sends these two on different triggers: the exterior-enter when the grid square it stands in
    // changes, the grid shift when the *centre* of the loaded block moves. Walking into the next cell along
    // sends the first alone, which is a case this bot could not produce while it always sent both.
    if (m_sendGridShift)
    {
        ShiftGridCellRequest shift{};
        shift.WorldSpaceId = m_worldSpace;
        shift.PlayerCell = m_cell;
        shift.CenterCoords = grid;
        SendMsg(shift);
    }

    spdlog::info("Cell entry sent: grid ({}, {}){}", grid.X, grid.Y, m_sendGridShift ? "" : " (exterior enter only, no grid shift)");
}

// Follow the host through a load door.
//
// A headless bot cannot walk through a door: there is no door, only coordinates.
// When the host goes into an interior, a bot left in the exterior cell is rightly no longer sent to the host.
// That would leave the copy that vanishes at a cell change untestable without a second real player.
//
// It does not need a door.
// The server already broadcasts NotifyPlayerCellChanged to everyone else, so the bot learns where the host went.
// It then announces the same cell and puts itself at the host's coordinates.
// That is a teleport, which is exactly what a load door is from the network's point of view.
/**
 * Follow the host into the cell it went into, once this movement of the host's is from that cell.
 *
 * @param acPlayer The player whose movement just arrived; only the host's counts.
 */
void Bot::FollowHostOnceThere(const KnownPlayer& acPlayer) noexcept
{
    const KnownPlayer* pHost = Host();
    if (!m_hostCellToFollow || pHost != &acPlayer || acPlayer.MovedInCell != m_hostCellToFollow->first)
        return;
    const auto [cCell, cWorldSpace] = *m_hostCellToFollow;
    m_hostCellToFollow.reset();
    FollowHostIntoCell(cCell, cWorldSpace);
}

/**
 * Move into the cell the host just entered, so a load door does not leave the bot outside.
 * A bot near a host who only crossed an outdoor cell border stays where it stands, and goes on with its walk.
 *
 * @param acCell The cell the host entered.
 * @param acWorldSpace Its worldspace, empty for an interior.
 */
void Bot::FollowHostIntoCell(const GameId& acCell, const GameId& acWorldSpace) noexcept
{
    // An unseen bot has no character, but must still follow: the server relays only what is in range of its cell.
    if (!m_hasCharacter && !m_options.Unseen)
        return;

    const KnownPlayer* pHost = Host();
    if (!pHost)
        return;

    if (HostWhereabouts::IsStillBeside(acWorldSpace, m_worldSpace, glm::distance(pHost->Position, m_position)))
    {
        const glm::vec3 cWalkTarget = m_walkTarget;
        EnterCellAt(acCell, acWorldSpace, m_position);
        m_walkTarget = cWalkTarget;
        return;
    }

    // Beside the host rather than inside them, and at their height: an interior has no terrain to stand on and
    // the exterior z the bot was carrying would put it through the floor or in the sky.
    EnterCellAt(acCell, acWorldSpace, pHost->Position + glm::vec3(m_options.Spacing, 0.f, 0.f));
}

/**
 * Tell the server this bot is now in a cell at a position, as a load door would: the cell entry, the grid outdoors, and the move.
 *
 * @param acCell The cell.
 * @param acWorldSpace Its worldspace, empty for an interior.
 * @param acPosition Where in it the bot stands.
 */
void Bot::EnterCellAt(const GameId& acCell, const GameId& acWorldSpace, const glm::vec3& acPosition) noexcept
{
    m_cell = acCell;
    m_worldSpace = acWorldSpace;
    m_standaloneCell = false;
    m_lagCentre.reset();
    m_position = acPosition;
    // Whatever it was walking towards is in the cell it just left.
    m_walkTarget = m_position;

    if (acWorldSpace == GameId{})
    {
        EnterInteriorCellRequest enter{};
        enter.CellId = acCell;
        SendMsg(enter);
        spdlog::info("Host went into interior cell {:X}:{:X}; following to ({:.0f})", acCell.ModId, acCell.BaseId, m_position);
    }
    else
    {
        const auto grid = GridCellCoords::CalculateGridCellCoords(m_position.x, m_position.y);

        EnterExteriorCellRequest enter{};
        enter.WorldSpaceId = acWorldSpace;
        enter.CellId = acCell;
        enter.CurrentCoords = grid;
        SendMsg(enter);

        ShiftGridCellRequest shift{};
        shift.WorldSpaceId = acWorldSpace;
        shift.PlayerCell = acCell;
        shift.CenterCoords = grid;
        SendMsg(shift);
        if (m_gridShiftLags)
            m_lagCentre = grid;

        spdlog::info("Host went out into worldspace {:X}:{:X} cell {:X}; following to grid ({}, {})", acWorldSpace.ModId, acWorldSpace.BaseId, acCell.BaseId, grid.X, grid.Y);
    }

    // The move has to go out too, or the server keeps the old position and the copy the host sees stays where
    // the bot used to be -- outdoors, while she is inside.
    SendMovement();
}

void Bot::SendMovement() noexcept
{
    // Whether there is a character, not whether its id is non-zero: entity 0 is a real id, the first character a fresh
    // server makes. Testing the id kept that bot from ever sending a movement, so the server never learnt which cell
    // its character stood in -- the dropmove pair of 2026-09-30 walked into a room with it and was never given it.
    if (!m_hasCharacter)
        return;

    ClientReferencesMoveRequest message{};
    message.Tick = GetClock().GetCurrentTick();

    auto& update = message.Updates[m_serverId];
    auto& movement = update.UpdatedMovement;
    movement.Position = ToNet(m_position);
    movement.Rotation = ToNet(glm::vec2(0.f, m_yaw));
    movement.CellId = m_cell;
    movement.WorldSpaceId = m_worldSpace;
    movement.Direction = 0.f;
    if (m_holdPose && m_lastReplayedPose.HasData)
    {
        update.UpdatedVRPose = m_lastReplayedPose;
        DropUnequippedWeapons(update.UpdatedVRPose);
    }
    if (m_castAiming)
    {
        VRPose& pose = update.UpdatedVRPose;
        pose.HasData = true;
        pose.NoBones = pose.NoBones || !m_holdPose;
        pose.HasSpellAim = true;
        pose.SpellAim[0] = m_castAim[0];
        pose.SpellAim[1] = m_castAim[1];
    }

    // Unreliable, as the game's client sends movement: the next one, 50 ms later, makes good a lost one.
    SendMsg(message, MovementFlags());
    m_lastMovement = Clock::now();
}

/**
 * Tell the server this character's weapon is drawn or sheathed (DrawWeaponRequest).
 *
 * @param aDrawn True when drawn.
 */
void Bot::SendWeaponDrawn(const bool aDrawn) noexcept
{
    DrawWeaponRequest request{};
    request.Id = m_serverId;
    request.IsWeaponDrawn = aDrawn;
    SendMsg(request);
}

/**
 * Draw when a replayed pose starts holding a weapon and sheathe when it stops, as the player it was recorded from did.
 * A script that said `draw` decides itself. Only a draw this made is sheathed again.
 *
 * @param acPose The pose just replayed.
 */
void Bot::MatchDrawToPose(const VRPose& acPose) noexcept
{
    if (m_drawSetByScript || !m_hasCharacter || !acPose.HasWeapons)
        return;
    // A left-handed player's weapon hand is the left one; a torch in the other hand draws nothing.
    const bool cHolding = acPose.WeaponHeld[acPose.LeftHanded ? 0 : 1];
    if (cHolding == m_drewForPose)
        return;
    m_drewForPose = cHolding;
    SendWeaponDrawn(cHolding);
    spdlog::info("[script] weapon {} with the replayed pose", cHolding ? "drawn" : "sheathed");
}

/**
 * Cut a replayed pose's claim of what the hands hold to the one-handed items this bot has equipped.
 * The recording holds what its player held, and the other games build the copy from what this bot equips.
 *
 * @param aPose The pose about to be sent.
 */
void Bot::DropUnequippedWeapons(VRPose& aPose) const noexcept
{
    // A left-handed player's right slot is in the left hand.
    const size_t cRightSlotHand = aPose.LeftHanded ? 0 : 1;
    if (!m_rightSlotHoldsItem)
        aPose.WeaponHeld[cRightSlotHand] = false;
    if (!m_leftSlotHoldsItem)
        aPose.WeaponHeld[1 - cRightSlotHand] = false;
}

/**
 * Take a replayed pose as the one `holdpose` sends, keeping the fields that come only now and then.
 *
 * @param acPose The pose just replayed.
 */
void Bot::KeepReplayedPose(const VRPose& acPose) noexcept
{
    // Fingers, scale and weapons come only on change or now and then, and the receiver keeps the last of each.
    // The held pose keeps them the same way, so it carries each one even when the last update that had it was lost.
    VRPose kept = acPose;
    if (!kept.HasFingers && m_lastReplayedPose.HasFingers)
    {
        kept.HasFingers = true;
        kept.Fingers = m_lastReplayedPose.Fingers;
    }
    if (!kept.HasScale && m_lastReplayedPose.HasScale)
    {
        kept.HasScale = true;
        kept.RootScale = m_lastReplayedPose.RootScale;
    }
    if (!kept.HasWeapons && m_lastReplayedPose.HasWeapons)
        kept.CopyWeaponsFrom(m_lastReplayedPose);
    m_lastReplayedPose = kept;
}

void Bot::SendHealth(const float aHealth) noexcept
{
    if (!m_hasCharacter)
        return;

    // The server relays a health change to everyone except whoever sent it, so nothing would ever teach this bot
    // its own health. Recording it here is what makes "expect health me <= 100" mean anything.
    {
        KnownActor& self = Actor(m_serverId);
        self.Health = aHealth;
        self.HealthKnown = true;
        self.IsPlayer = true;
        self.LastChange = Clock::now();
    }

    RequestActorValueChanges request{};
    request.Id = m_serverId;
    request.OwnershipEpoch = m_ownershipEpoch;
    request.Values[kHealth] = aHealth;
    SendMsg(request);

    spdlog::info("Health {:.0f} -> {:.0f} sent", m_health, aHealth);
    m_health = aHealth;
}

void Bot::SendDeath(const bool aDead) noexcept
{
    if (!m_hasCharacter)
        return;

    Actor(m_serverId).Dead = aDead;

    RequestDeathStateChange request{};
    request.Id = m_serverId;
    request.OwnershipEpoch = m_ownershipEpoch;
    request.IsDead = aDead;
    SendMsg(request);

    spdlog::info("Death state {} sent", aDead ? "dead" : "alive");
}

void Bot::SendNpcLife(KnownActor& aNpc, const bool aDead, const float aHealth) noexcept
{
    RequestDeathStateChange death{};
    death.Id = aNpc.ServerId;
    death.OwnershipEpoch = aNpc.OwnershipEpoch;
    death.IsDead = aDead;

    RequestActorValueChanges values{};
    values.Id = aNpc.ServerId;
    values.OwnershipEpoch = aNpc.OwnershipEpoch;
    values.Values[kHealth] = aHealth;

    // Dying, the health reaches zero first; coming back, the death state goes first.
    if (aDead)
    {
        SendMsg(values);
        SendMsg(death);
    }
    else
    {
        SendMsg(death);
        SendMsg(values);
    }

    aNpc.Dead = aDead;
    aNpc.Health = aHealth;
    aNpc.HealthKnown = true;
    aNpc.LastChange = Clock::now();
    spdlog::info("[script] NPC {:X} is now {} at health {:.0f} (epoch {})", aNpc.ServerId, aDead ? "dead" : "alive", aHealth, aNpc.OwnershipEpoch);
}

void Bot::SendHit(const uint32_t aTargetId, const float aDelta, const uint64_t aTick) noexcept
{
    if (!m_hasCharacter || aTargetId == kNoId)
        return;

    // This is the PvP path, and it is not the same message as a health change of our own: no ownership is claimed
    // and none is checked, because the whole point is that somebody else's character is being hurt. Damage is a
    // negative delta -- Actor::DamageActor raises HealthChangeEvent(formId, -realDamage) -- and the server adds it.
    RequestHealthChangeBroadcast request{};
    request.Id = aTargetId;
    request.DeltaHealth = aDelta;
    const uint64_t cNow = GetClock().GetCurrentTick();
    request.Tick = aTick ? aTick : cNow;
    SendMsg(request);

    spdlog::info("Hit {:X} for {:.1f}, at tick {} ({} ms ago)", aTargetId, aDelta, request.Tick, static_cast<int64_t>(cNow) - static_cast<int64_t>(request.Tick));
}

/**
 * Equip or unequip as this bot's character, and keep what a replayed pose may claim the hands hold.
 *
 * @param aBaseId The item or spell, a form id of the base game's.
 * @param aSlot The equip slot: right, left or both; 0 for none, as for arrows.
 * @param aUnequip True to take it off.
 * @param aSpell True for a spell.
 * @param aBow True for a bow, which the left hand holds.
 */
void Bot::SendEquip(const uint32_t aBaseId, const uint32_t aSlot, const bool aUnequip, const bool aSpell, const bool aBow) noexcept
{
    if (!m_hasCharacter) // entity 0 is a real id; see SendMovement
        return;

    // A bow or a two-handed item takes both slots, and hangs where a recorded one-handed pose does not say, so it claims nothing.
    // "bow" says it is a bow, which the left slot holds.
    const bool cHoldsItem = !aUnequip && !aSpell && aSlot != kSlotBoth;
    if (aSlot == kSlotRight || aSlot == kSlotBoth)
        m_rightSlotHoldsItem = cHoldsItem;
    if (aSlot == kSlotLeft || aSlot == kSlotBoth)
        m_leftSlotHoldsItem = cHoldsItem || (aBow && !aUnequip);

    if (!aSpell)
    {
        Inventory::Entry* pEntry = nullptr;
        for (auto& entry : m_inventory.Entries)
            if (entry.BaseId == Skyrim(aBaseId))
                pEntry = &entry;
        if (!pEntry && !aUnequip)
        {
            Inventory::Entry entry{};
            entry.BaseId = Skyrim(aBaseId);
            entry.Count = 1;
            m_inventory.Entries.push_back(entry);
            pEntry = &m_inventory.Entries.back();
        }
        if (pEntry)
        {
            pEntry->ExtraWorn = !aUnequip && aSlot != kSlotLeft;
            pEntry->ExtraWornLeft = !aUnequip && aSlot == kSlotLeft;
        }
    }

    RequestEquipmentChanges request{};
    request.ServerId = m_serverId;
    // Same trap as the health changes: the server checks the epoch on this message too and drops it silently when
    // it does not match, so every equipment change this bot ever sent was discarded before anyone could see it.
    request.OwnershipEpoch = m_ownershipEpoch;
    request.ItemId = Skyrim(aBaseId);
    request.EquipSlotId = Skyrim(aSlot);
    request.Count = 1;
    request.Unequip = aUnequip;
    request.IsSpell = aSpell;
    request.IsShout = false;
    request.IsAmmo = false;
    request.CurrentInventory = m_inventory;
    SendMsg(request);

    spdlog::info("{} {:X} in slot {:X}{} sent", aUnequip ? "Unequip" : "Equip", aBaseId, aSlot, aSpell ? " (spell)" : "");
}

/**
 * Send the item changes of one stack moved between this bot and another game's NPC, the NPC's change first.
 *
 * @param aMove Which way the stack goes: taken from the NPC, given to it, or only put in it.
 * @param acNpc The NPC, with the ownership epoch its owner's game holds it at.
 * @param acItem The stack, its count positive.
 */
void Bot::SendLootChanges(const LootMove aMove, const KnownActor& acNpc, const Inventory::Entry& acItem) noexcept
{
    // The server takes a non-owner's change to an NPC near it, as looting, and forwards it to the owner's game.
    RequestInventoryChanges npcChange{};
    npcChange.ServerId = acNpc.ServerId;
    npcChange.OwnershipEpoch = acNpc.OwnershipEpoch;
    npcChange.Item = acItem;
    npcChange.Item.Count = aMove == LootMove::Take ? -acItem.Count : acItem.Count;
    npcChange.UpdateClients = true;
    SendMsg(npcChange);

    if (aMove == LootMove::Put)
        return;

    RequestInventoryChanges botChange{};
    botChange.ServerId = m_serverId;
    botChange.OwnershipEpoch = m_ownershipEpoch;
    botChange.Item = acItem;
    botChange.Item.Count = aMove == LootMove::Take ? acItem.Count : -acItem.Count;
    botChange.UpdateClients = true;
    SendMsg(botChange);
}

/**
 * Take in one message from the server: what it says of players, actors, the world and the vote.
 *
 * @param acMessage The decoded message.
 */
void Bot::HandleMessage(const ServerMessage& acMessage) noexcept
{
    const auto opcode = acMessage.GetOpcode();

    if (opcode == AuthenticationResponse::Opcode)
    {
        const auto& message = static_cast<const AuthenticationResponse&>(acMessage);
        using RT = AuthenticationResponse::ResponseType;
        if (message.Type != RT::kAccepted)
        {
            const char* why = message.Type == RT::kWrongVersion         ? "wrong version"
                              : message.Type == RT::kModsMismatch       ? "mods mismatch"
                              : message.Type == RT::kClientModsDisallowed ? "client mods disallowed"
                              : message.Type == RT::kWrongPassword      ? "wrong password"
                              : message.Type == RT::kServerFull         ? "server full"
                                                                        : "?";
            spdlog::error("Refused: {}. Server version '{}', ours '{}' (protocol {})", why, message.Version.c_str(), BuildVersion::Commit(), BUILD_PROTOCOL);
            m_phase = Phase::Stopped;
            Close();
            return;
        }

        m_playerId = message.PlayerId;
        m_serverVersion = message.Version.c_str();
        bool skyrimFound = false;
        for (const auto& mod : message.UserMods.ModList)
        {
            if (mod.Filename == "Skyrim.esm")
            {
                m_skyrimModId = mod.Id;
                skyrimFound = true;
            }
        }
        if (!skyrimFound)
            spdlog::warn("The server did not echo Skyrim.esm in the mod list; using mod id 0");
        if (m_options.WorldSpaceFormId.has_value())
        {
            // The low 24 bits are the form id inside its plugin; the top byte is this machine's load order index,
            // which means nothing to the server, so the plugin is looked up by name instead.
            const uint32_t baseId = *m_options.WorldSpaceFormId & 0x00FFFFFF;
            uint32_t modId = m_skyrimModId;
            bool pluginFound = false;
            for (const auto& mod : message.UserMods.ModList)
            {
                if (mod.Filename == m_options.WorldSpacePlugin.c_str())
                {
                    modId = mod.Id;
                    pluginFound = true;
                }
            }
            if (!pluginFound)
                spdlog::warn("The server does not have '{}' loaded; looking in Skyrim.esm instead", m_options.WorldSpacePlugin);
            m_worldSpace = GameId(modId, baseId);
            spdlog::info("Looking in worldspace {:X} of '{}' (server mod {})", baseId, m_options.WorldSpacePlugin, modId);
        }
        else
            m_worldSpace = Skyrim(kTamriel);

        spdlog::info("Accepted as player {} on server {} (Skyrim.esm is mod {}; PvP {}, death system {})", m_playerId, m_serverVersion, m_skyrimModId, message.Settings.PvpEnabled ? "on" : "off",
                     message.Settings.DeathSystemEnabled ? "on" : "off");
        Scout();
        return;
    }

    if (opcode == StringCacheUpdate::Opcode)
    {
        StringCache::Get().Deserialize(static_cast<const StringCacheUpdate&>(acMessage));
        return;
    }

    if (opcode == CharacterSpawnRequest::Opcode)
    {
        const auto& message = static_cast<const CharacterSpawnRequest&>(acMessage);
        if (message.IsPlayer && message.PlayerId == m_playerId)
            return; // our own character never comes back to us

        // An NPC: kept as a copy with the health and death state the server built it from, which is all a test of an
        // NPC needs -- the revive pair asks whether one brought back to life arrives alive and at its health. Nothing
        // else about it is followed; NPCs are otherwise the host's business.
        if (!message.IsPlayer)
        {
            const auto health = message.InitialActorValues.ActorValuesList.find(kHealth);
            KnownActor& actor = Actor(message.ServerId);
            actor.IsPlayer = false;
            actor.Base = message.BaseId;
            actor.Ref = message.FormId;
            actor.OwnershipEpoch = message.OwnershipEpoch; // what a claim on it must name ("claim")
            actor.Health = health != message.InitialActorValues.ActorValuesList.end() ? health->second : 0.f;
            actor.HealthKnown = health != message.InitialActorValues.ActorValuesList.end();
            actor.Dead = message.IsDead;
            actor.LastChange = Clock::now();
            spdlog::info("NPC copy {:X} ({:X}), health {:.0f}{}", message.ServerId, message.FormId.BaseId, actor.Health, message.IsDead ? ", dead" : "");
            Record(Collect::Spawn, fmt::format("npc spawn {:X} health {:.1f}{}", message.ServerId, actor.Health, message.IsDead ? " dead" : ""));
            return;
        }

        KnownPlayer* pPlayer = FindPlayerCharacter(message.ServerId);
        if (!pPlayer)
        {
            m_players.emplace_back();
            pPlayer = &m_players.back();
        }
        ++pPlayer->Spawns;
        pPlayer->ServerId = message.ServerId;
        pPlayer->PlayerId = message.PlayerId;
        pPlayer->Position = FromNet(message.Position);
        pPlayer->Rotation = glm::vec2(message.Rotation.x, message.Rotation.y);
        pPlayer->CellId = message.CellId;
        pPlayer->WorldSpaceId = m_worldSpace;
        pPlayer->AppearanceBuffer = message.AppearanceBuffer;
        pPlayer->ChangeFlags = message.ChangeFlags;
        pPlayer->FaceTints = message.FaceTints;
        pPlayer->InventoryContent = message.InventoryContent;
        const auto health = message.InitialActorValues.ActorValuesList.find(kHealth);
        pPlayer->Health = health != message.InitialActorValues.ActorValuesList.end() ? health->second : 0.f;
        for (const auto& [id, name] : m_names)
            if (id == message.PlayerId)
                pPlayer->Name = name;

        // A spawn carries the health and death state the server holds for that character, and it is the only place
        // a bot joining late ever learns them. Recording it here is what lets a test ask whether a character was
        // rebuilt correctly -- the respawn bug of 2026-09-25 was a spawn arriving at the health the player died on,
        // and no check could see it while spawns only ever touched the player list.
        {
            KnownActor& actor = Actor(message.ServerId);
            actor.IsPlayer = true;
            actor.Health = pPlayer->Health;
            actor.HealthKnown = health != message.InitialActorValues.ActorValuesList.end();
            actor.Dead = message.IsDead;
            actor.Name = pPlayer->Name;
            actor.LastChange = Clock::now();
        }

        spdlog::info("Player character {:X} of player {} '{}' at ({:.0f}), health {:.0f}{}", message.ServerId, message.PlayerId, pPlayer->Name, pPlayer->Position, pPlayer->Health, message.IsDead ? ", dead" : "");
        Record(Collect::Spawn, fmt::format("spawn {:X} health {:.1f}{}", message.ServerId, pPlayer->Health, message.IsDead ? " dead" : ""));
        return;
    }

    if (opcode == NotifyPlayerCellChanged::Opcode)
    {
        const auto& message = static_cast<const NotifyPlayerCellChanged&>(acMessage);
        for (auto& player : m_players)
        {
            if (player.PlayerId != message.PlayerId)
                continue;
            player.CellId = message.CellId;
            player.WorldSpaceId = message.WorldSpaceId;
            break;
        }

        const KnownPlayer* pHost = Host();
        if (pHost && pHost->PlayerId == message.PlayerId && !m_options.Standalone && m_followHostCell)
            m_hostCellToFollow = std::make_pair(message.CellId, message.WorldSpaceId);
        return;
    }

    if (opcode == AssignCharacterResponse::Opcode)
    {
        const auto& message = static_cast<const AssignCharacterResponse&>(acMessage);

        // An NPC this bot registered, rather than its own character. Recorded as an ordinary actor it owns, so
        // the ownership-churn pair has something that is not a player to hand back and forth: a player character
        // cannot be claimed at all (CharacterService::CanClaimOwnership refuses IsPlayer and IsMount).
        if (const auto pending = m_npcCookies.find(message.Cookie); pending != m_npcCookies.end())
        {
            KnownActor& npc = Actor(message.ServerId);
            npc.IsPlayer = false;
            npc.OwnedByUs = message.Owner;
            npc.OwnershipEpoch = message.OwnershipEpoch;
            npc.Ref = pending->second; // so that "claim ref:<hex>" finds this bot's own NPC too
            // Registered dead: it is dead here too, or `report` would call it alive while every game has it dead.
            if (m_npcDeadCookies.erase(message.Cookie))
            {
                npc.Dead = true;
                npc.Health = 0.f;
            }
            m_lastNpcId = message.ServerId;
            m_npcCookies.erase(pending);
            npc.LastChange = Clock::now();
            spdlog::info("NPC registered as actor {:X} (owner {}) at epoch {}", message.ServerId, message.Owner ? "yes" : "no", message.OwnershipEpoch);
            Record(Collect::Ownership, fmt::format("npc {:X} owner {} epoch {}", message.ServerId, message.Owner ? 1 : 0, message.OwnershipEpoch));
            return;
        }

        if (message.Cookie != m_cookie)
            return;

        m_serverId = message.ServerId;
        m_ownershipEpoch = message.OwnershipEpoch;
        m_hasCharacter = true;
        m_drewForPose = false;
        m_phase = Phase::InWorld;
        m_lastMovement = {};

        // Record our own character the moment we have one. Nothing else will: the server tells everyone about a
        // character except the player it belongs to, so without this the bot knows about every actor in range
        // apart from itself, and a check like "known me" reads as though it never spawned.
        {
            KnownActor& self = Actor(m_serverId);
            self.IsPlayer = true;
            self.OwnedByUs = message.Owner;
            self.Health = m_health;
            self.HealthKnown = true;
            self.Name = m_options.Name;
            self.LastChange = Clock::now();
        }
        spdlog::info("In the world: our character is {:X} (owner {}), player id {}", m_serverId, message.Owner ? "yes" : "no", message.PlayerId);
        SendCellEntry();
        return;
    }

    if (opcode == ServerReferencesMoveRequest::Opcode)
    {
        const auto& message = static_cast<const ServerReferencesMoveRequest&>(acMessage);
        for (const auto& entry : message.Updates)
        {
            if (m_capturing && entry.first == m_captureId)
                m_capture.push_back({static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_captureStart).count()), true, entry.second, {}});
            m_sessionRecorder.OnUpdate(entry.first, entry.second, FindPlayerCharacter(entry.first) != nullptr, Clock::now());

            if (KnownActor* pActor = FindActor(entry.first))
            {
                pActor->Position = FromNet(entry.second.UpdatedMovement.Position);
                pActor->PositionKnown = true;
                if (entry.second.UpdatedVRPose.HasData)
                    pActor->BonesAt = Clock::now();
            }

            if (KnownPlayer* pPlayer = FindPlayerCharacter(entry.first))
            {
                pPlayer->Position = FromNet(entry.second.UpdatedMovement.Position);
                pPlayer->Rotation = glm::vec2(entry.second.UpdatedMovement.Rotation.x, entry.second.UpdatedMovement.Rotation.y);
                // What a real client sends while it holds a spell, at most once a second.
                if (const VRPose& pose = entry.second.UpdatedVRPose; pose.HasSpellAim)
                {
                    static Clock::time_point s_nextSaid{};
                    if (const auto cNow = Clock::now(); cNow >= s_nextSaid)
                    {
                        s_nextSaid = cNow + std::chrono::seconds(1);
                        const glm::vec3 cWay = m_position - pPlayer->Position;
                        spdlog::info("Spell aim of the player at {:X}: heading {:.1f} degrees, pitch {:.1f}; this bot is at heading {:.1f}", entry.first,
                                     glm::degrees(pose.SpellAim[0]), glm::degrees(pose.SpellAim[1]), glm::degrees(std::atan2(cWay.x, cWay.y)));
                    }
                }
                pPlayer->MovedInCell = entry.second.UpdatedMovement.CellId;
                pPlayer->MovedInWorldSpace = entry.second.UpdatedMovement.WorldSpaceId;
                FollowHostOnceThere(*pPlayer);
            }
        }
        return;
    }

    // Actions travel on their own, reliably, while movement may be lost; captured, they are an entry of their own, at the time they came.
    if (opcode == NotifyActionEvents::Opcode)
    {
        const auto& message = static_cast<const NotifyActionEvents&>(acMessage);
        for (const auto& [cServerId, cActions] : message.Actions)
            m_sessionRecorder.OnActions(cServerId, cActions, FindPlayerCharacter(cServerId) != nullptr, Clock::now());
        if (m_capturing)
            if (const auto it = message.Actions.find(m_captureId); it != message.Actions.end() && !it->second.empty())
                m_capture.push_back({static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_captureStart).count()), false, {}, it->second});
        return;
    }

    if (opcode == NotifyActorValueChanges::Opcode)
    {
        // Health reaches other clients two ways: as a delta (NotifyHealthChangeBroadcast, what a hit sends) and
        // as a snapshot (this, what the owner's value tick sends). The bot only ever read the first, so a
        // two-sided test watched a player take damage and die and concluded nothing had crossed at all -- the
        // messages were arriving and being dropped on the floor. Nothing was wrong with the relay.
        const auto& message = static_cast<const NotifyActorValueChanges&>(acMessage);
        for (const auto& [key, value] : message.Values)
        {
            if (key != 24) // health
                continue;
            KnownActor* pActor = FindActor(message.Id);
            if (!pActor)
                continue; // a value for a character the server never gave us
            KnownActor& actor = *pActor;
            actor.Health = value;
            actor.HealthKnown = true;
            actor.Dead = value <= 0.f;
            actor.LastChange = Clock::now();
            Record(Collect::Health, fmt::format("health {:X} snapshot {:.1f}", message.Id, value));
        }
        return;
    }

    if (opcode == NotifyHealthChangeBroadcast::Opcode)
    {
        const auto& message = static_cast<const NotifyHealthChangeBroadcast&>(acMessage);
        KnownActor& actor = Actor(message.Id);
        actor.Health += message.DeltaHealth;
        actor.HealthKnown = true;
        actor.LastChange = Clock::now();
        Record(Collect::Health, fmt::format("health {:X} delta {:+.1f} -> {:.1f} (from player {})", message.Id, message.DeltaHealth, actor.Health, message.AttackerPlayerId));
        // What this bot, as the owner, would have to apply.
        if (actor.OwnedByUs || message.Id == m_serverId)
            spdlog::info("Health change of our {:X} by player {}: {:+.1f}", message.Id, message.AttackerPlayerId, message.DeltaHealth);
        return;
    }

    if (opcode == NotifyDeathStateChange::Opcode)
    {
        const auto& message = static_cast<const NotifyDeathStateChange&>(acMessage);
        KnownActor* pActor = FindActor(message.Id);
        if (!pActor)
            return; // a death for somebody we were never given; the game's clients ignore these too
        if (m_missNextDeath && message.IsDead)
        {
            m_missNextDeath = false;
            m_droppedDeathOf = message.Id;
            spdlog::info("[script] death of {:X} dropped (missdeath): its copy here stands", message.Id);
            return;
        }
        // A copy falls only on its owner's death word, whatever health values said meanwhile: this is the line a script checks.
        if (message.IsDead && m_droppedDeathOf == message.Id)
        {
            m_droppedDeathOf.reset();
            spdlog::info("[script] death of {:X} came again after the dropped one: its copy here falls", message.Id);
        }
        KnownActor& actor = *pActor;
        actor.Dead = message.IsDead;
        actor.LastChange = Clock::now();
        Record(Collect::Death, fmt::format("death {:X} dead={}", message.Id, message.IsDead));
        if (m_capturing && message.Id == m_captureId && message.IsDead)
        {
            const auto cAtMs = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_captureStart).count());
            m_capture.push_back({cAtMs, false, {}, {}, true});
            spdlog::info("Captured the death of {:X}, {} ms into the recording", message.Id, cAtMs);
        }
        return;
    }

    // Equipment travels as its own message and **in range only**, which is why a character that drew a sword
    // while this client was away comes back holding the wrong thing. The bot could send equipment changes and
    // never hear one, so nothing could be asserted about whether they arrive at all.
    if (opcode == NotifyEquipmentChanges::Opcode)
    {
        const auto& message = static_cast<const NotifyEquipmentChanges&>(acMessage);
        KnownActor* pActor = FindActor(message.ServerId);
        if (!pActor)
            return; // equipment for a character the server never gave us
        KnownActor& actor = *pActor;
        const uint32_t baseId = message.ItemId.BaseId;

        auto& equipped = actor.Equipped;
        const auto it = std::find(equipped.begin(), equipped.end(), baseId);
        if (message.Unequip)
        {
            if (it != equipped.end())
                equipped.erase(it);
        }
        else if (it == equipped.end())
            equipped.push_back(baseId);

        actor.LastChange = Clock::now();
        Record(Collect::Equipment, fmt::format("{} {:X} on {:X}", message.Unequip ? "unequipped" : "equipped", baseId, message.ServerId));
        return;
    }

    if (opcode == NotifyRemoveCharacter::Opcode)
    {
        const auto& message = static_cast<const NotifyRemoveCharacter&>(acMessage);
        for (auto it = m_players.begin(); it != m_players.end();)
        {
            if (it->ServerId == message.ServerId)
            {
                spdlog::info("Server removed player character {:X} of player {} '{}' from our view", it->ServerId, it->PlayerId, it->Name);
                it = m_players.erase(it);
            }
            else
                ++it;
        }

        // The character copy goes as well. Leaving it behind meant the bot could never notice a copy that was
        // *not* removed, which is the whole point of watching somebody join and leave over and over: a removal
        // that misses one leaves a body nobody owns standing in the world.
        for (auto actorIt = m_actors.begin(); actorIt != m_actors.end();)
            actorIt = actorIt->ServerId == message.ServerId ? m_actors.erase(actorIt) : actorIt + 1;

        Record(Collect::Spawn, fmt::format("removed {:X}", message.ServerId));
        return;
    }

    if (opcode == NotifyDroppedItem::Opcode)
    {
        const auto& message = static_cast<const NotifyDroppedItem&>(acMessage);
        const bool cNew = m_drops.emplace(message.Id, message.Item).second;
        const glm::vec3 cPlace(message.Position);
        m_dropFirstPlaces.emplace(message.Id, cPlace);
        if (!cNew && glm::distance(m_dropPlaces[message.Id], cPlace) > 20.f)
            spdlog::info("Dropped item {} was sent again, lying {:.0f} units from where this bot last knew it", message.Id,
                         glm::distance(m_dropPlaces[message.Id], cPlace));
        m_dropPlaces[message.Id] = cPlace;
        const bool cOwn = cNew && m_pendingDropBase != GameId{} && message.Item.BaseId == m_pendingDropBase;
        if (cOwn)
        {
            m_ownDrop = message.Id;
            m_pendingDropBase = GameId{};
            spdlog::info("Dropped item {} is this bot's own drop", message.Id);
        }
        if (cNew)
        {
            // A brew is described only when another game made it, so a check of that line reads what that game sent.
            spdlog::info("Dropped item {} is {:X}:{:X} x{} in cell {:X} at ({:.0f}){}", message.Id, message.Item.BaseId.ModId, message.Item.BaseId.BaseId,
                         message.Item.Count, message.CellId.BaseId, message.Position, cOwn ? std::string() : DescribeBrews(message.Item));
            Record(Collect::Spawn, fmt::format("drop {} {:X}", message.Id, message.Item.BaseId.BaseId));
        }
        return;
    }

    if (opcode == NotifyPlayerWhereabouts::Opcode)
    {
        const auto& message = static_cast<const NotifyPlayerWhereabouts&>(acMessage);
        for (const auto& entry : message.Players)
        {
            if (entry.PlayerId == m_playerId)
                continue;
            if (m_whereabouts++ == 0)
                spdlog::info("Whereabouts: player {} at ({:.0f}) in cell {:X}, place '{}'", entry.PlayerId, entry.Position,
                             entry.CellId.BaseId, entry.Place.c_str());
            break;
        }
        if (const auto* pHost = HostWhereabouts::FindHost(message, m_playerId); pHost && m_options.Unseen)
            WatchWhereThePlayerIs(*pHost);
        return;
    }

    if (HandleTradeMessage(acMessage))
        return;

    if (opcode == NotifyTimeSkip::Opcode)
    {
        const auto& cNotice = static_cast<const NotifyTimeSkip&>(acMessage);
        if (cNotice.SkipEvent == NotifyTimeSkip::Event::kAgreed)
        {
            ++m_timeSkipsAgreed;
            spdlog::info("Time skip: everyone agreed, {:.2f} h", cNotice.Hours);
        }
        AnswerTimeSkip(cNotice);
        return;
    }

    if (opcode == NotifyVoiceData::Opcode)
    {
        const auto& message = static_cast<const NotifyVoiceData&>(acMessage);
        ++m_voicesHeard;
        if (m_voicesHeardFrom[message.PlayerId]++ == 0)
            spdlog::info("Voice: hearing player {} (piece {}, {} bytes)", message.PlayerId, message.Sequence, message.Data.size());
        return;
    }

    if (opcode == NotifyClash::Opcode)
    {
        const auto& message = static_cast<const NotifyClash&>(acMessage);
        ++m_clashes;
        m_lastClashTick = message.Tick;
        if (!m_firstClashTick)
            m_firstClashTick = message.Tick;
        const glm::vec3 cPoint(message.Point);
        const int64_t cAgo = static_cast<int64_t>(GetClock().GetCurrentTick()) - static_cast<int64_t>(message.Tick);
        spdlog::info("Clash from {}: its {} met the {} weapon of {} at ({:.0f}), {:.0f} units a second, {} ms ago", message.FromId,
                     message.OwnSide == 0 ? "left hand" : message.OwnSide == 1 ? "right hand" : "hand", message.OtherSide ? "right" : "left", message.OtherId, cPoint, message.Speed, cAgo);
        Record(Collect::Movement, fmt::format("clash from {} on {}", message.FromId, message.OtherId));
        return;
    }

    if (opcode == NotifyDroppedItemMove::Opcode)
    {
        const auto& message = static_cast<const NotifyDroppedItemMove&>(acMessage);
        ++m_dropMoves;
        const glm::vec3 cPlace(message.Position);
        m_dropPlaces[message.Id] = cPlace;
        spdlog::info("Dropped item {} moved to ({:.0f}){}", message.Id, cPlace, message.AtRest ? ", at rest" : "");
        Record(Collect::Spawn, fmt::format("drop {} moved{}", message.Id, message.AtRest ? " rest" : ""));
        return;
    }

    if (opcode == NotifyReferenceEnable::Opcode)
    {
        const auto& message = static_cast<const NotifyReferenceEnable&>(acMessage);
        for (const auto& change : message.Changes)
        {
            m_refEnabled[change.Id.BaseId] = change.Enabled;
            spdlog::info("Reference {:X}:{:X} switched {} by the party leader, relayed here", change.Id.ModId, change.Id.BaseId, change.Enabled ? "on" : "off");
        }
        return;
    }

    if (opcode == NotifyActivate::Opcode)
    {
        const auto& message = static_cast<const NotifyActivate&>(acMessage);
        ++m_activations;
        spdlog::info("Activation of {:X}:{:X} relayed here, by server id {:X}, from state {}", message.Id.ModId, message.Id.BaseId, message.ActivatorId,
                     message.PreActivationOpenState);
        if (const uint8_t cAfter = DoorState::AfterActivation(message.PreActivationOpenState); cAfter && message.Id.ModId == m_skyrimModId)
            m_doorStates[message.Id.BaseId] = cAfter;
        if (message.ActivatorId == m_serverId)
        {
            ++m_activationsBack;
            spdlog::warn("Activation of {:X}:{:X} came back in this bot's own name", message.Id.ModId, message.Id.BaseId);
        }
        return;
    }

    if (opcode == NotifyLockChange::Opcode)
    {
        const auto& message = static_cast<const NotifyLockChange&>(acMessage);
        if (message.Id.ModId == m_skyrimModId)
            m_locks[message.Id.BaseId] = message.IsLocked;
        spdlog::info("Lock of {:X}:{:X} {} in another game, relayed here", message.Id.ModId, message.Id.BaseId, message.IsLocked ? "locked" : "unlocked");
        return;
    }

    if (opcode == NotifyWorldObjectMove::Opcode)
    {
        const auto& message = static_cast<const NotifyWorldObjectMove&>(acMessage);
        ++m_objectMoves;
        if (message.ObjectId.ModId == m_skyrimModId)
            ++m_objectMovesOf[message.ObjectId.BaseId];
        const glm::vec3 cPlace(message.Position);
        spdlog::info("World object {:X}:{:X} moved to ({:.0f}){}", message.ObjectId.ModId, message.ObjectId.BaseId, cPlace,
                     message.Taken ? ", taken" : message.AtRest ? ", at rest" : "");
        return;
    }

    if (opcode == NotifyArrowNocked::Opcode)
    {
        // What a game said of its player's arrow: on the string, in a hand (and where it sits there), or gone.
        const auto& message = static_cast<const NotifyArrowNocked&>(acMessage);
        spdlog::info("Arrow of {}: {}{}", message.ServerId, message.Nocked ? "on the string" : message.InHand ? "in the hand" : "gone",
                     message.InHand ? fmt::format(" ({} hand, its head at ({:.0f}), {:.0f} units from the hand bone)", message.HandSide ? "right" : "left",
                                                  message.HandOffset, glm::length(message.HandOffset))
                                    : std::string());
        return;
    }

    if (opcode == NotifyDroppedItemRemoved::Opcode)
    {
        const auto& message = static_cast<const NotifyDroppedItemRemoved&>(acMessage);
        if (m_drops.erase(message.Id))
        {
            ++m_dropRemovals;
            spdlog::info("Dropped item {} was picked up by somebody", message.Id);
            Record(Collect::Spawn, fmt::format("drop {} removed", message.Id));
        }
        return;
    }

    if (opcode == NotifyNpcPluginsDiffer::Opcode)
    {
        const auto& message = static_cast<const NotifyNpcPluginsDiffer&>(acMessage);
        spdlog::info("NPC plugins differ from player '{}': {} only there, {} only here", message.Username.c_str(), message.OnlyThere.size(), message.OnlyHere.size());
        return;
    }

    if (opcode == NotifyOwnershipTransfer::Opcode)
    {
        const auto& message = static_cast<const NotifyOwnershipTransfer&>(acMessage);

        // This message is not addressed to the new owner; it is broadcast to everyone in range, and to the
        // previous owner directly. OwnerPlayerId is what says whose it now is.
        //
        // Reading it as "ours" regardless was worth a whole afternoon: with two bots keeping what they were
        // given, both of them recorded the same actor at the same epoch in the same millisecond, and the pair
        // test passed because each side only ever checked its own count. The server was doing the right thing
        // throughout.
        const bool cOursNow = message.OwnerPlayerId == m_playerId;
        // What the server knew of its health, which the new owner's game takes on.
        const auto& cValues = message.CurrentActorData.InitialActorValues;
        if (const auto cHealth = cValues.ActorValuesList.find(24); cHealth != cValues.ActorValuesList.end())
        {
            const auto cMax = cValues.ActorMaxValuesList.find(24);
            const float cMaxHealth = cMax != cValues.ActorMaxValuesList.end() ? cMax->second : 0.f;
            spdlog::info("Actor {:X} goes to player {} with health {:.0f} of {:.0f} ({})", message.ServerId, message.OwnerPlayerId, cHealth->second, cMaxHealth,
                         cHealth->second < cMaxHealth - 1.f ? "damaged" : "full");
        }
        if (message.CombatTarget)
        {
            const bool cOtherPlayer = std::any_of(m_players.begin(), m_players.end(), [&message, this](const KnownPlayer& acPlayer)
                                                  { return acPlayer.ServerId == message.CombatTarget && acPlayer.ServerId != m_serverId; });
            spdlog::info("Actor {:X} goes to player {} fighting server character {:X}{}", message.ServerId, message.OwnerPlayerId, message.CombatTarget,
                         message.CombatTarget == m_serverId ? " (this bot)" : cOtherPlayer ? " (the other player)" : "");
        }

        if (m_acceptOwnership)
        {
            KnownActor& actor = Actor(message.ServerId);
            actor.OwnedByUs = cOursNow;
            actor.OwnershipEpoch = message.OwnershipEpoch;
            actor.LastChange = Clock::now();
            spdlog::info("Actor {:X} is now player {}'s at epoch {}{}", message.ServerId, message.OwnerPlayerId, message.OwnershipEpoch,
                         cOursNow ? " -- that is us, keeping it" : " -- not us");
            Record(Collect::Ownership, fmt::format("{} {:X} epoch {}", cOursNow ? "owned" : "owner-is", message.ServerId, message.OwnershipEpoch));
            return;
        }

        // Nothing to hand back when it was never handed to us. But one of ours taken by somebody else -- a player's game
        // claiming the body of this bot's NPC while dragging it (2026-10-06) -- is not ours any more.
        if (!cOursNow)
        {
            for (auto& actor : m_actors)
                if (actor.ServerId == message.ServerId && actor.OwnedByUs)
                {
                    actor.OwnedByUs = false;
                    actor.OwnershipEpoch = message.OwnershipEpoch;
                    actor.LastChange = Clock::now();
                    spdlog::info("Actor {:X} is now player {}'s at epoch {} -- taken from us", message.ServerId, message.OwnerPlayerId, message.OwnershipEpoch);
                    Record(Collect::Ownership, fmt::format("owner-is {:X} epoch {}", message.ServerId, message.OwnershipEpoch));
                }
            return;
        }

        spdlog::info("Server handed us actor {:X}; handing it back (a bot never owns anything)", message.ServerId);
        RequestOwnershipTransfer request{};
        request.ServerId = message.ServerId;
        // The epoch the server just gave us, echoed back. Without it the server rejects the hand-back --
        // OnOwnershipTransferRequest requires the epoch to match -- and this bot went on owning every actor it had
        // just announced it was refusing. Third message in this family to be caught the same way (2026-09-26).
        request.OwnershipEpoch = message.OwnershipEpoch;
        SendMsg(request);
        return;
    }

    // The server puts the first player in a party as its leader, and a leader's game claims every actor. If the bot
    // was first, it leaves so the party dissolves and the host founds the next one; as a plain member it stays.
    if (opcode == NotifyPartyJoined::Opcode || opcode == NotifyPartyInfo::Opcode)
    {
        const bool leader = opcode == NotifyPartyJoined::Opcode ? static_cast<const NotifyPartyJoined&>(acMessage).IsLeader : static_cast<const NotifyPartyInfo&>(acMessage).IsLeader;
        const uint32_t leaderId = opcode == NotifyPartyJoined::Opcode ? static_cast<const NotifyPartyJoined&>(acMessage).LeaderPlayerId : static_cast<const NotifyPartyInfo&>(acMessage).LeaderPlayerId;
        m_partyMembers.clear();
        for (const uint32_t cMember : opcode == NotifyPartyJoined::Opcode ? static_cast<const NotifyPartyJoined&>(acMessage).PlayerIds : static_cast<const NotifyPartyInfo&>(acMessage).PlayerIds)
            m_partyMembers.push_back(cMember);
        m_partyLeaderId = leaderId;
        if (leader && m_keepLeadership)
            spdlog::info("Leading the party (party lead): the host's game is a member");
        else if (leader && !m_leftParty)
        {
            spdlog::info("The server made us party leader (we joined first); leaving the party so the host leads");
            m_leftParty = true;
            SendMsg(PartyLeaveRequest{});
        }
        else if (!leader)
            spdlog::info("In the party of player {} as a member", leaderId);
        return;
    }

    if (opcode == NotifyPlayerJoined::Opcode)
    {
        const auto& message = static_cast<const NotifyPlayerJoined&>(acMessage);
        m_names.emplace_back(message.PlayerId, std::string(message.Username.c_str()));
        for (auto& player : m_players)
            if (player.PlayerId == message.PlayerId)
                player.Name = message.Username.c_str();
        spdlog::info("Player {} '{}' joined (level {})", message.PlayerId, message.Username.c_str(), message.Level);
        return;
    }

    if (opcode == NotifyPlayerLeft::Opcode)
    {
        const auto& message = static_cast<const NotifyPlayerLeft&>(acMessage);
        spdlog::info("Player {} '{}' left", message.PlayerId, message.Username.c_str());
        for (auto it = m_players.begin(); it != m_players.end();)
            it = it->PlayerId == message.PlayerId ? m_players.erase(it) : std::next(it);
        return;
    }

    // An item another player's character took or gave, as the server passes it on: what `invchanges` asserts.
    if (opcode == NotifyInventoryChanges::Opcode)
    {
        const auto& message = static_cast<const NotifyInventoryChanges&>(acMessage);
        ++m_inventoryChanges[message.Item.BaseId.BaseId];
        spdlog::info("Inventory change of server character {:X}: item {:X}:{:X}, count {}, quest item {}{}", message.ServerId, message.Item.BaseId.ModId,
                     message.Item.BaseId.BaseId, message.Item.Count, message.Item.IsQuestItem, DescribeBrews(message.Item));
        return;
    }

    // A quest update the server relayed from another party member: what `questupdates` counts.
    if (opcode == NotifyQuestUpdate::Opcode)
    {
        const auto& message = static_cast<const NotifyQuestUpdate&>(acMessage);
        ++m_questUpdates[message.Id.BaseId];
        spdlog::info("Quest update relayed to this bot: quest {:X}:{:X}, stage {}, status {}", message.Id.ModId, message.Id.BaseId, message.Stage, message.Status);
        return;
    }

    // A scene's package another party member's game says is complete, as the server passes it on.
    if (opcode == NotifySceneActionDone::Opcode)
    {
        const auto& message = static_cast<const NotifySceneActionDone&>(acMessage);
        spdlog::info("Scene package relayed to this bot: scene {:X}:{:X}, action {}", message.SceneId.ModId, message.SceneId.BaseId, message.ActionIndex);
        return;
    }

    // The server's word on a curse ask: an ask for this bot's curse, or the answer to its own.
    if (opcode == NotifyCurseGift::Opcode)
    {
        const auto& message = static_cast<const NotifyCurseGift&>(acMessage);
        spdlog::info("CurseGift: player {} sent '{}' about {}", message.PlayerId, DescribeCurseGiftStep(message.Step), CurseGiftName(message.Kind));
        return;
    }

    // Which curses another player can pass on, as their game said.
    if (opcode == NotifyCursesToGive::Opcode)
    {
        const auto& message = static_cast<const NotifyCursesToGive&>(acMessage);
        spdlog::info("CurseGift: player {} can pass on: {}", message.PlayerId, DescribeCurseGiftSet(message.Curses));
        return;
    }

    // A player's downed state, as the server tells the party: what `downstate`, `respawnpoint` and `refused` assert.
    if (opcode == NotifyDownedState::Opcode)
    {
        const auto& message = static_cast<const NotifyDownedState&>(acMessage);
        if (message.Change == NotifyDownedState::kReviveRefused)
        {
            static constexpr std::array<const char*, 8> cRefusals{"none", "self", "notdown", "late", "reviverdown", "party", "place", "toofar"};
            const auto cRefusal = static_cast<size_t>(message.Refusal);
            m_lastRefusal = cRefusal < cRefusals.size() ? cRefusals[cRefusal] : "unknown";
            spdlog::info("Our revive of player {} was refused: {}", message.PlayerId, m_lastRefusal);
            return;
        }
        // To this bot only, while down: a hand is on it, or came off. Counted, but the downed state stays.
        if (message.Change == NotifyDownedState::kReviveHeld || message.Change == NotifyDownedState::kReviveLetGo)
        {
            const char* pHold = message.Change == NotifyDownedState::kReviveHeld ? "held" : "letgo";
            ++m_downCounts[message.PlayerId][pHold];
            spdlog::info("Player {} is {} by player {}", message.PlayerId, pHold, message.ReviverId);
            return;
        }
        static constexpr std::array<const char*, 8> cNames{"down", "revived", "respawned", "fallen", "died", "up", "refused", "left"};
        const char* pName = message.Change < cNames.size() ? cNames[message.Change] : "unknown";
        m_downStates[message.PlayerId] = pName;
        ++m_downCounts[message.PlayerId][pName];
        if (message.Change == NotifyDownedState::kDied || message.Change == NotifyDownedState::kPartyFallen || message.Change == NotifyDownedState::kRespawned)
            m_respawnPoints[message.PlayerId] = message.HasRespawnPoint ? std::optional<glm::vec3>(message.RespawnPosition) : std::nullopt;
        spdlog::info("Player {} is {} (revived by {}, {} s left, respawn point {})", message.PlayerId, pName, message.ReviverId, message.SecondsLeft,
                     message.HasRespawnPoint ? fmt::format("({:.0f})", message.RespawnPosition) : "none");
        return;
    }

    // A magic effect another game applied: what `addtarget` asserts.
    if (opcode == NotifyAddTarget::Opcode)
    {
        const auto& message = static_cast<const NotifyAddTarget&>(acMessage);
        m_addTargets[message.SpellId.BaseId][message.EffectId.BaseId].push_back(message.CasterPerkFactor);
        spdlog::info("Effect {:X} of spell {:X} applied to {:X} by {:X}, magnitude {:.2f}, caster's perks {:.2f}", message.EffectId.BaseId, message.SpellId.BaseId, message.TargetId,
                     message.CasterId, message.Magnitude, message.CasterPerkFactor);
        return;
    }

    if (opcode == NotifyRespawn::Opcode)
    {
        const auto& message = static_cast<const NotifyRespawn&>(acMessage);
        spdlog::info("Character {:X} respawned; asking for its fresh spawn like a client would", message.ActorId);
        RequestRespawn request{};
        request.ActorId = message.ActorId;
        SendMsg(request);
        return;
    }

    if (opcode == NotifyActorValueChanges::Opcode)
    {
        const auto& message = static_cast<const NotifyActorValueChanges&>(acMessage);
        if (KnownPlayer* pPlayer = FindPlayerCharacter(message.Id))
        {
            const auto health = message.Values.find(kHealth);
            if (health != message.Values.end() && std::abs(health->second - pPlayer->Health) >= 1.f)
            {
                spdlog::info("Player {} '{}' health {:.0f} -> {:.0f}", pPlayer->PlayerId, pPlayer->Name, pPlayer->Health, health->second);
                pPlayer->Health = health->second;
            }
        }
        return;
    }
}

bool Bot::RunScript() noexcept
{
    // A take-out report the script holds goes out once its hold has passed, whatever line the script is on.
    StepTrade();

    // "reportevery <seconds>": a report whatever the script is doing, for a play session that compares it with the game.
    if (m_reportEvery > 0.f && Clock::now() >= m_nextReport)
    {
        m_nextReport = Clock::now() + std::chrono::milliseconds(static_cast<int>(m_reportEvery * 1000.f));
        StepCommand(Command{"report", {}, 0}, false);
    }

    if (m_pc >= m_script.size())
    {
        if (m_phase != Phase::Stopped)
        {
            spdlog::info("Script finished; disconnecting");
            m_phase = Phase::Stopped;
            Close();
        }
        return false;
    }

    if (m_script[m_pc].Name == "listen" && !ReadListenFile())
        return false;
    if (m_pc >= m_script.size())
        return false;

    const Command& command = m_script[m_pc];

    // Only a few commands make sense without a body.
    const bool detachedOk = command.Name == "wait" || command.Name == "reconnect" || command.Name == "log" || command.Name == "stop";
    if (m_phase != Phase::InWorld && !detachedOk)
        return false;

    if (command.Name == "loop")
    {
        m_pc = 0;
        m_commandFresh = true;
        return true;
    }

    if (m_commandFresh)
        m_commandStart = Clock::now();

    const bool done = StepCommand(command, m_commandFresh);
    m_commandFresh = false;
    if (done)
    {
        ++m_pc;
        m_commandFresh = true;
    }
    return done;
}

// "listen <file>": runs the commands written to that file as they come, so a play session can steer this player.
// The line "end" stops listening, and the script goes on after the listen line.
// True when there is a command to run now.
bool Bot::ReadListenFile() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_listenNext)
        return false;
    m_listenNext = cNow + std::chrono::milliseconds(100);

    std::ifstream file(m_script[m_pc].Args.empty() ? std::string() : m_script[m_pc].Args[0], std::ios::binary);
    if (!file)
        return false;
    file.seekg(static_cast<std::streamoff>(m_listenOffset));

    std::vector<Command> commands;
    bool ended = false;
    std::string line;
    while (std::getline(file, line))
    {
        // A line still being written waits for the next look.
        if (file.eof())
            break;
        m_listenOffset += line.size() + 1;
        std::istringstream stream(line);
        Command command;
        if (!(stream >> command.Name))
            continue;
        if (command.Name == "end")
        {
            ended = true;
            break;
        }
        std::string token;
        while (stream >> token)
            command.Args.push_back(token);
        commands.push_back(std::move(command));
    }

    if (ended)
        m_script.erase(m_script.begin() + static_cast<std::ptrdiff_t>(m_pc));
    if (!commands.empty())
        m_script.insert(m_script.begin() + static_cast<std::ptrdiff_t>(m_pc), commands.begin(), commands.end());
    if (ended || !commands.empty())
        m_commandFresh = true;
    return ended || !commands.empty();
}

/**
 * Run one tick of a script command.
 *
 * @param acCommand The command.
 * @param aFirstTick True on the command's first tick.
 * @return True when the command is done and the script moves on.
 */
bool Bot::StepCommand(const Command& acCommand, const bool aFirstTick) noexcept
{
    const auto now = Clock::now();
    const float dt = Seconds(now - m_lastTick) + 0.01f; // a tick is ~10 ms
    const auto& args = acCommand.Args;
    const auto& name = acCommand.Name;

    auto arg = [&](const size_t aIndex, const float aDefault)
    {
        float value = aDefault;
        if (aIndex < args.size() && !ParseFloat(args[aIndex], value))
            spdlog::warn("Line {}: '{}' is not a number; using {}", acCommand.Line, args[aIndex], aDefault);
        return value;
    };

    if (name == "log")
    {
        spdlog::info("[script] {}", Join(args));
        return true;
    }

    // "timeskip <hours>": this bot presses OK in the Sleep/Wait menu for that long, as a player's game confirms a shared skip.
    if (name == "timeskip")
    {
        float hours = 0.f;
        if (args.empty() || !ParseFloat(args[0], hours))
        {
            spdlog::warn("Line {}: timeskip needs its hours", acCommand.Line);
            return true;
        }
        RequestTimeSkip request{};
        request.SkipStep = RequestTimeSkip::Step::kConfirm;
        request.Hours = hours;
        SendMsg(request);
        spdlog::info("[script] Time skip: confirmed {:.2f} h", hours);
        return true;
    }

    if (name == "wait")
        return Seconds(now - m_commandStart) >= arg(0, 1.f);

    if (name == "walk")
    {
        if (aFirstTick)
        {
            if (!args.empty() && args[0] == "rel")
            {
                m_walkTarget = m_position + glm::vec3(arg(1, 0.f), arg(2, 0.f), 0.f);
                m_walkSpeed = arg(3, 150.f);
            }
            else
            {
                m_walkTarget = glm::vec3(arg(0, m_position.x), arg(1, m_position.y), m_position.z);
                m_walkSpeed = arg(2, 150.f);
            }
            spdlog::info("Walking to ({:.0f}, {:.0f}) at {:.0f} units/s", m_walkTarget.x, m_walkTarget.y, m_walkSpeed);
        }
        return MoveTowards(m_walkTarget, m_walkSpeed, dt);
    }

    if (name == "follow")
    {
        const float distance = arg(0, 250.f);
        const float seconds = arg(1, 30.f);
        if (const KnownPlayer* pHost = Host())
        {
            glm::vec3 away = m_position - pHost->Position;
            away.z = 0.f;
            const float length = std::sqrt(away.x * away.x + away.y * away.y);
            away = length > 1.f ? away / length : glm::vec3(1.f, 0.f, 0.f);
            MoveTowards(pHost->Position + away * distance, 300.f, dt);
        }
        return Seconds(now - m_commandStart) >= seconds;
    }

    // "infront <distance>": straight to <distance> units in front of the host (its heading), at the host's height. The
    // bot never changes height otherwise (MoveTowards keeps z), so its copy can stand inside a hillside the host
    // walked up (live-blade, 2026-10-10: 156 units under the player, out of reach of a scripted swing).
    // "moveto <x> <y> <z> [speed]": walks there, its height too, so that it stays on the ground it walks over.
    if (name == "moveto")
    {
        if (aFirstTick)
        {
            m_walkTarget = glm::vec3(arg(0, m_position.x), arg(1, m_position.y), arg(2, m_position.z));
            m_walkSpeed = arg(3, 220.f);
        }
        return MoveTowards(m_walkTarget, m_walkSpeed, dt);
    }
    if (name == "reportevery")
    {
        m_reportEvery = arg(0, 1.f);
        return true;
    }
    if (name == "infront")
    {
        if (const KnownPlayer* pHost = Host())
        {
            const float distance = arg(0, 70.f);
            m_position = pHost->Position + glm::vec3(std::sin(pHost->Rotation.y), std::cos(pHost->Rotation.y), 0.f) * distance;
            spdlog::info("[script] {:.0f} units in front of the host, at ({:.0f})", distance, m_position);
        }
        else
            spdlog::error("[script] infront: no host known");
        return true;
    }

    // "markpos <who>": notes where that actor's owner last reported it, for "movedfrommark" (other, base:<hex>, ref:<hex> or a server id).
    if (name == "markpos")
    {
        const std::string cWho = args.empty() ? std::string("other") : args[0];
        const KnownActor* pActor = cWho.starts_with("ref:") ? ActorOfRef(cWho) : nullptr;
        if (!pActor)
        {
            const uint32_t cId = TargetId(cWho);
            for (const auto& actor : m_actors)
                if (actor.ServerId == cId)
                    pActor = &actor;
        }
        if (!pActor || !pActor->PositionKnown)
        {
            spdlog::warn("[script] markpos {}: {}", cWho, pActor ? "no position reported for it yet" : "no such actor known");
            return true;
        }
        m_positionMarks[pActor->ServerId] = pActor->Position;
        spdlog::info("[script] marked {:X} at ({:.0f})", pActor->ServerId, pActor->Position);
        return true;
    }

    if (name == "equip" || name == "unequip")
    {
        uint32_t baseId = 0;
        if (args.empty() || !ParseHex(args[0], baseId))
        {
            spdlog::warn("Line {}: {} needs a hex form id", acCommand.Line, name);
            return true;
        }
        uint32_t slot = kSlotRight;
        bool spell = false;
        bool npc = false;
        bool bow = false;
        uint32_t goneBaseId = 0;
        for (size_t i = 1; i < args.size(); ++i)
        {
            if (args[i] == "left")
                slot = kSlotLeft;
            else if (args[i] == "both")
                slot = kSlotBoth;
            else if (args[i] == "noslot")
                slot = 0;
            else if (args[i] == "spell")
                spell = true;
            else if (args[i] == "npc")
                npc = true;
            else if (args[i] == "bow")
            {
                slot = kSlotBoth;
                bow = true;
            }
            else if (args[i] == "without" && i + 1 < args.size())
                ParseHex(args[++i], goneBaseId);
        }
        if (!npc)
        {
            SendEquip(baseId, slot, name == "unequip", spell, bow);
            return true;
        }

        // "equip <base> [left|noslot] npc": the NPC this bot owns equips it, as its owner's game reports it; "noslot" sends no slot, as for arrows.
        // "without <base>" leaves an item out of what it wears with no change of its own, as when the game put its shield away unseen.
        const KnownActor* pNpc = nullptr;
        for (const auto& actor : m_actors)
            if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                pNpc = &actor;
        if (!pNpc)
        {
            spdlog::warn("[script] {} npc: this bot owns no NPC", name);
            return true;
        }
        RequestEquipmentChanges request{};
        request.ServerId = pNpc->ServerId;
        request.OwnershipEpoch = pNpc->OwnershipEpoch;
        request.ItemId = Skyrim(baseId);
        request.EquipSlotId = slot ? Skyrim(slot) : GameId{};
        request.Count = 1;
        request.Unequip = name == "unequip";
        request.IsSpell = spell;
        // The server takes the worn flags of the whole inventory from each change, so everything the NPC wears goes along.
        std::erase_if(m_npcWorn, [baseId, goneBaseId](const auto& acWorn) { return acWorn.first == baseId || acWorn.first == goneBaseId; });
        if (name == "equip")
            m_npcWorn.emplace_back(baseId, slot == kSlotLeft);
        for (const auto& [cWorn, cLeft] : m_npcWorn)
        {
            Inventory::Entry entry{};
            entry.BaseId = Skyrim(cWorn);
            entry.Count = 1;
            entry.ExtraWorn = !cLeft;
            entry.ExtraWornLeft = cLeft;
            request.CurrentInventory.Entries.push_back(entry);
        }
        SendMsg(request);
        spdlog::info("[script] NPC {:X} {} {:X}{}", pNpc->ServerId, name == "equip" ? "equips" : "unequips", baseId, slot ? "" : " (no slot)");
        return true;
    }

    if (name == "health")
    {
        SendHealth(arg(0, m_maxHealth));
        return true;
    }

    // "mount": this bot's character mounts the NPC it owns, the last one registered when there are several (register the
    // horse with "npc temp <base> mount" after any other NPC), as a
    // rider's game reports it (MountRequest); the other games make their copy of the rider ride their copy of the horse.
    if (name == "mount")
    {
        const KnownActor* pHorse = nullptr;
        for (const auto& actor : m_actors)
            if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                pHorse = &actor;
        if (!pHorse || !m_hasCharacter)
        {
            spdlog::error("[script] mount: no horse of ours (npc temp <base> mount) or no character yet");
            return true;
        }
        MountRequest request{};
        request.RiderId = m_serverId;
        request.RiderOwnershipEpoch = m_ownershipEpoch;
        request.MountId = pHorse->ServerId;
        request.MountOwnershipEpoch = pHorse->OwnershipEpoch;
        SendMsg(request);
        spdlog::info("[script] mounting actor {:X} (epoch {})", pHorse->ServerId, pHorse->OwnershipEpoch);
        return true;
    }

    // "partyhealth <percent>": the health (0-100) a party member reports to its party (RequestPlayerHealthUpdate), what a
    // real client sends twice a second when it changes; 0 is a player gone down ("X is down", 2026-10-10).
    if (name == "partyhealth")
    {
        RequestPlayerHealthUpdate request{};
        request.Percentage = arg(0, 100.f);
        SendMsg(request);
        spdlog::info("[script] party health {:.0f}% sent", request.Percentage);
        return true;
    }

    if (name == "damage")
    {
        SendHealth(m_health - arg(0, 10.f));
        return true;
    }

    // "recordsession start [all] [every <seconds>]" records every player's stream at once (with "all", NPCs' too), for a whole play session;
    // with "every", a piece is saved that often as captures/session-<date>-<time>-<server id>.cap, and recording goes on.
    // "recordsession stop <name>" stops and saves one capture file per character, captures/<name>-<server id>.cap, for "capturefile load".
    if (name == "recordsession")
    {
        if (!args.empty() && args[0] == "start")
        {
            const bool cAll = std::find(args.begin(), args.end(), "all") != args.end();
            const auto cEvery = std::find(args.begin(), args.end(), "every");
            m_pieceEvery = cEvery != args.end() && cEvery + 1 != args.end() ? std::max(0.f, std::strtof((cEvery + 1)->c_str(), nullptr)) : 0.f;
            m_sessionRecorder.Start(Clock::now(), !cAll);
            m_pieceStart = Clock::now();
            m_pieceStartedAt = std::chrono::system_clock::now();
            spdlog::info("[script] recording the session: {}{}", cAll ? "every character" : "players only",
                         m_pieceEvery > 0.f ? fmt::format(", a piece saved every {:.0f} s", m_pieceEvery) : std::string());
        }
        else if (args.size() >= 2 && args[0] == "stop")
        {
            m_sessionRecorder.Stop();
            std::error_code error;
            std::filesystem::create_directories("captures", error);
            const size_t cWritten = m_sessionRecorder.Save("captures/" + args[1]);
            spdlog::info("[script] session recording stopped: {} characters, {} entries, {} files written as captures/{}-<id>.cap", m_sessionRecorder.Characters(),
                         m_sessionRecorder.Entries(), cWritten, args[1]);
            // The first player's stream is also ready for "replay" at once.
            if (const auto* pStream = m_sessionRecorder.FirstPlayerStream())
                m_capture = *pStream;
        }
        else
            spdlog::warn("Line {}: recordsession needs 'start [all] [every <seconds>]' or 'stop <name>'", acCommand.Line);
        return true;
    }

    // "capturefile save <name>" keeps the last "capture" in captures/<name>.cap, and "capturefile load <name>" reads one back for "replay".
    // A real player's movements recorded once can then be replayed by any later script.
    if (name == "capturefile")
    {
        const bool cSave = !args.empty() && args[0] == "save";
        const bool cLoad = !args.empty() && args[0] == "load";
        if ((!cSave && !cLoad) || args.size() < 2)
        {
            spdlog::warn("Line {}: capturefile needs 'save <name>' or 'load <name>'", acCommand.Line);
            return true;
        }
        std::error_code error;
        std::filesystem::create_directories("captures", error);
        const std::string cPath = "captures/" + args[1] + ".cap";
        if (cSave)
        {
            if (CaptureFile::Save(cPath, m_capture))
                spdlog::info("[script] capture of {} entries saved as {}", m_capture.size(), cPath);
            else
                spdlog::warn("Line {}: could not write {}", acCommand.Line, cPath);
        }
        else if (CaptureFile::Load(cPath, m_capture))
            spdlog::info("[script] capture of {} entries loaded from {}", m_capture.size(), cPath);
        else
            spdlog::warn("Line {}: {} is missing or not a capture file", acCommand.Line, cPath);
        return true;
    }

    // "capture <who> <seconds> [keep]" records the movement stream the server relays for one character: "other" (the first
    // other player), "npc" (the first NPC this bot has a copy of) or a hex server id. Kept in memory for "replay".
    // With "keep" it adds to the recording before, on its clock, so one recording can span a command run in between.
    if (name == "capture")
    {
        const float seconds = (!args.empty() && args[0] == "base") ? arg(2, 10.f) : arg(1, 10.f);
        const bool keep = !args.empty() && args.back() == "keep";
        if (aFirstTick)
        {
            m_captureId = kNoId;
            m_captureBase = GameId{};
            if (!args.empty() && args[0] == "other")
            {
                for (const auto& player : m_players)
                    if (player.ServerId != m_serverId)
                    {
                        m_captureId = player.ServerId;
                        break;
                    }
            }
            else if (!args.empty() && args[0] == "npc")
            {
                for (const auto& actor : m_actors)
                    if (!actor.IsPlayer && !actor.OwnedByUs && actor.ServerId != m_serverId)
                    {
                        m_captureId = actor.ServerId;
                        break;
                    }
            }
            else if (args.size() >= 2 && args[0] == "base")
            {
                // "capture base <hex> <seconds>": the newest copy of that kind of creature. A real game hands over
                // every animal in the neighbourhood, so "the first NPC" is a rabbit more often than not.
                const uint32_t wanted = static_cast<uint32_t>(std::strtoul(args[1].c_str(), nullptr, 16)) & 0x00FFFFFF;
                for (const auto& actor : m_actors)
                    if (!actor.IsPlayer && !actor.OwnedByUs && (actor.Base.BaseId & 0x00FFFFFF) == wanted)
                        m_captureId = actor.ServerId;
            }
            else if (!args.empty() && args[0] == "newest")
            {
                // "capture newest <seconds>": the NPC whose copy reached this bot last, such as one the game just placed.
                for (auto it = m_actors.rbegin(); it != m_actors.rend(); ++it)
                    if (!it->IsPlayer && !it->OwnedByUs && it->ServerId != m_serverId)
                    {
                        m_captureId = it->ServerId;
                        break;
                    }
            }
            else if (!args.empty() && args[0].rfind("ref:", 0) == 0)
            {
                // "capture ref:<hex> <seconds>": the actor of that placed reference, as "claim ref:" finds it.
                if (const KnownActor* pActor = ActorOfRef(args[0]))
                    m_captureId = pActor->ServerId;
            }
            else if (!args.empty())
                m_captureId = static_cast<uint32_t>(std::strtoul(args[0].c_str(), nullptr, 16));

            if (m_captureId == kNoId)
            {
                spdlog::warn("Line {}: nobody to capture", acCommand.Line);
                return true;
            }
            for (const auto& actor : m_actors)
                if (actor.ServerId == m_captureId)
                    m_captureBase = actor.Base;
            if (!keep || m_capture.empty())
            {
                m_capture.clear();
                m_captureStart = now;
            }
            m_captureUntil = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(seconds));
            m_capturing = true;
            spdlog::info("Capturing the movement of {:X} for {:.0f} s{}", m_captureId, seconds, keep ? ", added to the recording before" : "");
        }
        if (m_captureId == kNoId)
            return true;
        if (now < m_captureUntil)
            return false;

        m_capturing = false;
        size_t updates = 0, withVariables = 0, actions = 0, withPose = 0, withHands = 0, withBones = 0;
        float travelled = 0.f;
        const ReferenceUpdate* pPrevious = nullptr;
        for (const auto& captured : m_capture)
        {
            actions += captured.Actions.size();
            if (!captured.HasUpdate)
                continue;
            ++updates;
            const auto& update = captured.Update;
            const auto& variables = update.UpdatedMovement.Variables;
            if (!variables.Booleans.empty() || !variables.Integers.empty() || !variables.Floats.empty())
                ++withVariables;
            if (update.UpdatedVRPose != VRPose{})
                ++withPose;
            if (update.UpdatedVRPose.HasHandCheck)
                ++withHands;
            if (update.UpdatedVRPose.HasData && !update.UpdatedVRPose.NoBones)
                ++withBones;
            if (pPrevious)
                travelled += glm::distance(FromNet(update.UpdatedMovement.Position), FromNet(pPrevious->UpdatedMovement.Position));
            pPrevious = &update;
        }
        spdlog::info("Captured {} updates of {:X}: {} with animation variables, {} actions, {} with a VR pose ({} with bones, {} with hand positions), {:.0f} units travelled",
                     updates, m_captureId, withVariables, actions, withPose, withBones, withHands, travelled);

        // Which actions, by name. One actor repeating one event hundreds of times is what fills a stream and starves
        // everything behind it (the "Unequip loop" of 2026-09-24); a Netch sent 1521 actions in twelve seconds on
        // 2026-10-02, and a count alone does not say of what.
        if (actions > 0)
        {
            std::map<std::string, size_t> byName;
            for (const auto& captured : m_capture)
                for (const auto& action : captured.Actions)
                    ++byName[action.EventName.empty() ? fmt::format("(no name, action {:X}, idle {:X})", action.ActionId, action.IdleId) : std::string(action.EventName.c_str())];
            std::vector<std::pair<std::string, size_t>> sorted(byName.begin(), byName.end());
            std::sort(sorted.begin(), sorted.end(), [](const auto& acLeft, const auto& acRight) { return acLeft.second > acRight.second; });
            std::string summary;
            for (size_t i = 0; i < sorted.size() && i < 6; ++i)
                summary += fmt::format("{}{} x{}", i ? ", " : "", sorted[i].first, sorted[i].second);
            spdlog::info("Captured actions of {:X}: {} different, most frequent: {}", m_captureId, sorted.size(), summary);

            // Every name once, in order, so a script can require that a recording holds a given action (live-check "bot logged").
            std::string names;
            for (const auto& entry : byName)
                names += fmt::format("{}{}", names.empty() ? "" : ", ", entry.first);
            spdlog::info("Captured action names of {:X}: {}", m_captureId, names);
        }
        return true;
    }

    // "replay [me|npc] [times] [noactions|skip <event>]" sends the captured stream back as this bot's own character, or as the NPC it
    // owns, at the pace it arrived and starting from where that body stands now. With "noactions", only movement, variables
    // and pose go out: the recording's own moveStart cannot start a copy that something else should have started.
    // With "skip <event>", the actions of that name are left out, as a copy that refused that one action.
    // Played on an NPC, a player's headset pose is left out: a game sends none for an NPC that no hand holds, and it would bend the copy's legs in place of its walk.
    // A death the recording holds kills the NPC it is played on at the same moment (live-death-replay).
    if (name == "replay")
    {
        const bool asNpc = !args.empty() && args[0] == "npc";
        const int times = std::max(1, static_cast<int>(arg(1, 1.f)));
        const bool noActions = args.size() > 2 && args[2] == "noactions";
        const std::string skipped = args.size() > 3 && args[2] == "skip" ? args[3] : std::string();
        if (aFirstTick)
        {
            m_replayTarget = kNoId;
            if (asNpc)
            {
                for (const auto& actor : m_actors)
                    if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                        m_replayTarget = actor.ServerId;
            }
            else if (m_hasCharacter)
                m_replayTarget = m_serverId;

            if (m_replayTarget == kNoId || m_capture.empty())
            {
                spdlog::warn("Line {}: nothing to replay ({} updates captured, {})", acCommand.Line, m_capture.size(), m_replayTarget == kNoId ? "no body to play them on" : "body found");
                m_replayTarget = kNoId;
                return true;
            }
            m_replayBase = asNpc ? m_npcPosition : m_position;
            m_replayIndex = 0;
            m_replayRound = 0;
            m_replaying = !asNpc; // the bot's own heartbeat would drag its character back between two updates
            if (!asNpc)
                m_lastReplayedPose = {};
            const auto updates = std::count_if(m_capture.begin(), m_capture.end(), [](const CapturedUpdate& acEntry) { return acEntry.HasUpdate; });
            spdlog::info("Replaying {} updates as {:X}, {} time(s), from ({:.0f}){}{}", updates, m_replayTarget, times, m_replayBase,
                         noActions ? ", without their actions" : "", skipped.empty() ? std::string() : ", without its " + skipped);
        }
        if (m_replayTarget == kNoId)
            return true;

        // Where the recording starts and ends: its first and last movement update (a batch of actions has no place).
        const auto cFirst = std::find_if(m_capture.begin(), m_capture.end(), [](const CapturedUpdate& acEntry) { return acEntry.HasUpdate; });
        const auto cLast = std::find_if(m_capture.rbegin(), m_capture.rend(), [](const CapturedUpdate& acEntry) { return acEntry.HasUpdate; });
        const glm::vec3 origin = cFirst != m_capture.end() ? FromNet(cFirst->Update.UpdatedMovement.Position) : glm::vec3{};
        const glm::vec3 end = cLast != m_capture.rend() ? FromNet(cLast->Update.UpdatedMovement.Position) : glm::vec3{};
        const uint32_t length = m_capture.back().AtMs + 100;
        const auto elapsed = static_cast<uint32_t>(Seconds(now - m_commandStart) * 1000.f);
        while (m_replayRound < times)
        {
            const uint32_t roundStart = static_cast<uint32_t>(m_replayRound) * length;
            if (m_replayIndex >= m_capture.size())
            {
                // Each round carries on from where the last one ended, so a walk repeated is a longer walk.
                m_replayBase += end - origin;
                m_replayIndex = 0;
                ++m_replayRound;
                continue;
            }
            const CapturedUpdate& captured = m_capture[m_replayIndex];
            if (roundStart + captured.AtMs > elapsed)
                break;

            // Each message a later tick than the one before, as the game's client sends them, even when a hitch sends several at once.
            const uint64_t cTick = std::max(GetClock().GetCurrentTick(), m_lastReplayTick + 1);
            m_lastReplayTick = cTick;

            // As the game's client sends them: the actions on their own, reliably, at the time they came.
            if (!noActions && !captured.Actions.empty())
            {
                RequestActionEvents actions{};
                auto& performed = actions.Actions[m_replayTarget];
                // In any case, as the game treats event names.
                const auto isSkipped = [&skipped](const auto& acEventName)
                {
                    return std::ranges::equal(acEventName, skipped, [](const char aA, const char aB) { return std::tolower(uint8_t(aA)) == std::tolower(uint8_t(aB)); });
                };
                for (const auto& action : captured.Actions)
                    if (skipped.empty() || !isSkipped(action.EventName))
                        performed.push_back(action);
                for (auto& action : performed)
                {
                    action.ActorId = m_replayTarget;
                    action.Tick = cTick;
                }
                if (!performed.empty())
                    SendMsg(actions);
            }

            // The recorded actor died here: so does the NPC it is played on, as its owner's game would report it.
            if (captured.Died && asNpc)
                if (KnownActor* pNpc = FindActor(m_replayTarget))
                    SendNpcLife(*pNpc, true, 0.f);

            if (captured.HasUpdate)
            {
                ClientReferencesMoveRequest message{};
                message.Tick = cTick;
                ReferenceUpdate& update = message.Updates[m_replayTarget];
                update = captured.Update;
                if (asNpc)
                    update.UpdatedVRPose = {};
                if (m_hasHandTargets && update.UpdatedVRPose.HasData)
                {
                    update.UpdatedVRPose.HasHandCheck = true;
                    for (int i = 0; i < 3; ++i)
                    {
                        update.UpdatedVRPose.LeftHandOffset[i] = m_handTargets[0][i];
                        update.UpdatedVRPose.RightHandOffset[i] = m_handTargets[1][i];
                    }
                }
                if (m_handLift != 0.f && update.UpdatedVRPose.HasData && update.UpdatedVRPose.HasHandCheck)
                {
                    update.UpdatedVRPose.LeftHandOffset[2] += m_handLift;
                    update.UpdatedVRPose.RightHandOffset[2] += m_handLift;
                }
                if (!asNpc && update.UpdatedVRPose.HasData)
                {
                    KeepReplayedPose(update.UpdatedVRPose);
                    DropUnequippedWeapons(update.UpdatedVRPose);
                    VRPose held = m_lastReplayedPose;
                    DropUnequippedWeapons(held);
                    MatchDrawToPose(held);
                }
                const glm::vec3 place = m_replayBase + (FromNet(captured.Update.UpdatedMovement.Position) - origin);
                update.UpdatedMovement.Position = ToNet(place);
                update.UpdatedMovement.CellId = m_cell;
                update.UpdatedMovement.WorldSpaceId = m_worldSpace;
                // The movement goes unreliably, so a lost one costs only itself.
                SendMsg(message, MovementFlags());

                if (!asNpc)
                {
                    m_position = place;
                    m_lastMovement = now;
                }
                else
                    m_npcPosition = place;
            }
            ++m_replayIndex;
        }
        if (m_replayRound < times)
            return false;

        m_replaying = false;
        spdlog::info("Replay finished at ({:.0f}, {:.0f}, {:.0f})", asNpc ? m_npcPosition.x : m_position.x, asNpc ? m_npcPosition.y : m_position.y, asNpc ? m_npcPosition.z : m_position.z);
        return true;
    }

    // "quiet <seconds>": no movement is sent for that long, as when the owner's game freezes or its connection stalls.
    // Right after a replay, the copy's newest report is then a walking one.
    if (name == "quiet")
    {
        const float seconds = arg(0, 3.f);
        if (aFirstTick)
        {
            m_quiet = true;
            spdlog::info("[script] quiet for {:.1f} s: no movement sent", seconds);
        }
        if (Seconds(now - m_commandStart) < seconds)
            return false;

        m_quiet = false;
        spdlog::info("[script] quiet over");
        return true;
    }

    // "burn <who> <dps> <seconds>" hurts somebody else the way a concentration spell does. A sword hit is one change
    // of many points; flames take a fraction of a point a frame, which ActorValueService::OnHealthChange does not send
    // one by one -- anything under a point is added up per actor and sent every 250 ms by RunSmallHealthUpdates. So
    // this sends dps/4 every quarter second, and a spell's damage arriving is a stream of small changes adding up.
    if (name == "burn")
    {
        const float dps = arg(1, 8.f);
        const float seconds = arg(2, 3.f);
        const int batches = std::max(1, static_cast<int>(seconds * 4.f + 0.5f));
        if (aFirstTick)
        {
            m_burnTarget = kNoId;
            m_burnSent = 0;
            if (!args.empty() && args[0] == "other")
            {
                for (const auto& player : m_players)
                    if (player.ServerId != m_serverId)
                    {
                        m_burnTarget = player.ServerId;
                        break;
                    }
            }
            else if (!args.empty())
                m_burnTarget = static_cast<uint32_t>(std::strtoul(args[0].c_str(), nullptr, 16));

            if (m_burnTarget == kNoId)
            {
                spdlog::warn("Line {}: nobody to burn", acCommand.Line);
                return true;
            }
            spdlog::info("Burning {:X} at {:.1f} a second for {:.1f} s: {} changes of {:.2f}", m_burnTarget, dps, seconds, batches, -dps / 4.f);
        }
        if (m_burnTarget == kNoId)
            return true;

        // Due batches only: a slow tick sends the ones it owes, as the game's timer would have.
        const int due = std::min(batches, static_cast<int>(Seconds(now - m_commandStart) * 4.f) + 1);
        for (; m_burnSent < due; ++m_burnSent)
        {
            RequestHealthChangeBroadcast request{};
            request.Id = m_burnTarget;
            request.DeltaHealth = -dps / 4.f;
            SendMsg(request);
        }
        return m_burnSent >= batches;
    }

    // "hit <who> <delta>" hurts somebody else. A negative delta is damage, which is the direction the game
    // actually sends and the direction the server got wrong until 2026-09-24.
    if (name == "hit")
    {
        const uint32_t target = args.empty() ? kNoId : TargetId(args[0]);

        if (target == kNoId)
        {
            spdlog::warn("Line {}: nobody to hit", acCommand.Line);
            return true;
        }

        // "atclash [<ms>]": stamped that long after the first clash relayed to this bot since its last plain hit (negative: before it).
        // Without a number, at the clash's own tick: the defender saw the blades meet one playback delay after they
        // crossed here, so this is a hit that came that delay after the crossing, whatever the delay is.
        // The first clash, because touches go on after it for as long as a hand rests there.
        // Since the last plain hit, because a hand brought to a weapon can brush it on the way, and a clash that old is past the defender's window.
        uint64_t tick = 0;
        if (args.size() > 2 && args[2] == "atclash")
        {
            if (!m_firstClashTick)
            {
                spdlog::error("[script] hit ... atclash: no clash relayed yet");
                return true;
            }
            const int64_t cOffset = args.size() > 3 ? std::strtoll(args[3].c_str(), nullptr, 10) : 0;
            tick = static_cast<uint64_t>(std::max<int64_t>(1, static_cast<int64_t>(m_firstClashTick) + cOffset));
        }
        // "spell": a spell's hit, as a caster's game sends it: with no tick, since no weapon can block it.
        if (args.size() > 2 && args[2] == "spell")
        {
            RequestHealthChangeBroadcast request{};
            request.Id = target;
            request.DeltaHealth = arg(1, -30.f);
            SendMsg(request);
            spdlog::info("Spell hit on {:X} for {:.1f}", target, request.DeltaHealth);
            return true;
        }
        SendHit(target, arg(1, -30.f), tick);
        // A plain hit starts the count of clashes again, for the next "atclash".
        if (tick == 0)
            m_firstClashTick = 0;
        return true;
    }

    if (name == "die")
    {
        SendHealth(-4.f);
        SendDeath(true);
        return true;
    }

    // "down": this bot's player goes down and waits for a revive, as a client says when its player's bleedout starts.
    if (name == "down")
    {
        SendMsg(PlayerDownedRequest{});
        spdlog::info("[script] down sent");
        return true;
    }

    // "up": this bot's player is up again without a revive, as a client says when a save was loaded while down.
    if (name == "up")
    {
        PlayerDownedRequest up{};
        up.IsDown = false;
        SendMsg(up);
        spdlog::info("[script] up sent");
        return true;
    }

    // "giveup": this bot's game stops waiting for a revive and respawns now, as a client does when the server's word never came or the bleedout ended by itself.
    if (name == "giveup")
    {
        PlayerDownedRequest respawning{};
        respawning.IsDown = false;
        respawning.Respawning = true;
        SendMsg(respawning);
        spdlog::info("[script] giving up the wait sent");
        return true;
    }

    // "safepoint <x> <y> <z>": this bot's game would have saved here (in its cell), as a client says after a loading screen.
    if (name == "safepoint")
    {
        glm::vec3 at{};
        if (args.size() < 3 || !ParseFloat(args[0], at.x) || !ParseFloat(args[1], at.y) || !ParseFloat(args[2], at.z))
        {
            spdlog::error("[script] safepoint needs x y z");
            return true;
        }
        SafePointRequest request{};
        request.CellId = m_cell;
        request.WorldSpaceId = m_worldSpace;
        request.Position = at;
        SendMsg(request);
        spdlog::info("[script] safe point at ({}, {}, {}) sent", args[0], args[1], args[2]);
        return true;
    }

    // "effect <who> <spell hex> <effect hex> <magnitude> [caster's perk factor]": this bot's character applies that effect of a Skyrim.esm spell to someone
    // (other, base:<hex> or a server id), as a caster's game sends it.
    if (name == "effect")
    {
        uint32_t spell = 0;
        uint32_t effect = 0;
        float magnitude = 0.f;
        float perkFactor = 1.f;
        const uint32_t target = args.empty() ? kNoId : TargetId(args[0]);
        if (args.size() < 4 || !ParseHex(args[1], spell) || !ParseHex(args[2], effect) || !ParseFloat(args[3], magnitude) ||
            (args.size() > 4 && !ParseFloat(args[4], perkFactor)) || target == kNoId)
        {
            spdlog::error("[script] effect needs a target that is here, a spell, an effect and a magnitude");
            return true;
        }
        AddTargetRequest request{};
        request.TargetId = target;
        request.CasterId = m_serverId;
        request.SpellId = GameId(m_skyrimModId, spell);
        request.EffectId = GameId(m_skyrimModId, effect);
        request.Magnitude = magnitude;
        request.CasterPerkFactor = perkFactor;
        SendMsg(request);
        spdlog::info("[script] effect {:X} of spell {:X} sent to {:X}, magnitude {:.1f}, caster's perks {:.2f}", effect, spell, target, magnitude, perkFactor);
        return true;
    }

    // "launch <projectile hex> <spell hex> [miss|empty|arrow|arrowmiss]": a projectile of a Skyrim.esm spell leaves this bot's character for the host, as a caster's game sends it.
    // The host's game replays it from the bot's copy, so its own hit or miss can be tested.
    // With "miss" it flies past the host.
    // With "empty" its ids stay empty, as a form made at run time reaches another game.
    if (name == "launch")
    {
        uint32_t projectile = 0;
        uint32_t spell = 0;
        const std::string cHow = args.size() > 2 ? args[2] : "";
        const bool cMiss = cHow == "miss" || cHow == "arrowmiss";
        const bool cArrow = cHow == "arrow" || cHow == "arrowmiss";
        const KnownPlayer* pHost = Host();
        if (args.size() < 2 || !ParseHex(args[0], projectile) || !ParseHex(args[1], spell) || !pHost)
        {
            spdlog::error("[script] launch needs a projectile, a spell and a host in the world");
            return true;
        }
        // From chest height to chest height.
        const glm::vec3 cFrom = m_position + glm::vec3(0.f, 0.f, 90.f);
        const glm::vec3 cTo = pHost->Position + glm::vec3(0.f, 0.f, 90.f);
        const glm::vec3 cWay = cTo - cFrom;

        ProjectileLaunchRequest request{};
        request.ShooterID = m_serverId;
        request.OriginX = cFrom.x;
        request.OriginY = cFrom.y;
        request.OriginZ = cFrom.z;
        // The game's angles: heading clockwise from north, and pitch with down positive.
        constexpr float cMissBy = 0.6f;
        request.ZAngle = std::atan2(cWay.x, cWay.y) + (cMiss ? cMissBy : 0.f);
        request.XAngle = -std::atan2(cWay.z, glm::length(glm::vec2(cWay.x, cWay.y)));
        request.ParentCellID = pHost->CellId;
        if (cHow != "empty")
        {
            request.ProjectileBaseID = Skyrim(projectile);
            request.SpellID = Skyrim(spell);
        }
        // "arrow": no spell, and the bow and arrow a client's launch of it names (an Imperial Bow and a Steel Arrow).
        if (cArrow)
        {
            request.SpellID = GameId{};
            request.WeaponID = Skyrim(0x13841);
            request.AmmoID = Skyrim(0x1397F);
        }
        // A spell from the right hand, as the client's own launch event says.
        request.CastingSource = 1;
        request.Power = 1.f;
        request.Scale = 1.f;
        request.AutoAim = true;
        SendMsg(request);
        spdlog::info("[script] projectile {:X} of spell {:X} launched from ({:.0f}), the host {:.0f} units away {}", projectile, spell, cFrom,
                     glm::length(cWay), cHow);
        return true;
    }

    // "cast <spell hex> [stop|away [noaim]|at npc]": this bot's character casts that Skyrim.esm spell from its right hand at the host, or stops, as a client sends a concentration spell.
    // "at npc" casts at the NPC this bot registered last, whoever runs it now, facing where it was last told it stands.
    if (name == "cast")
    {
        uint32_t spell = 0;
        const KnownPlayer* pHost = Host();
        if (args.empty() || !ParseHex(args[0], spell) || !pHost)
        {
            spdlog::error("[script] cast needs a spell and a host in the world");
            return true;
        }
        if (args.size() > 1 && args[1] == "stop")
        {
            InterruptCastRequest stop{};
            stop.CasterId = m_serverId;
            stop.CastingSource = 1;
            SendMsg(stop);
            m_castAiming = false;
            spdlog::info("[script] cast of {:X} stopped", spell);
            return true;
        }
        // A copy's spell goes where its body faces, or at a target if it has one.
        // "away" turns the body from the host with no target, as a VR player's hand points where its body does not.
        // Its aim then goes with the pose, unless "noaim".
        const bool cAway = args.size() > 1 && args[1] == "away";
        const KnownActor* pNpc = nullptr;
        if (args.size() > 2 && args[1] == "at" && args[2] == "npc")
        {
            for (const auto& actor : m_actors)
                if (!actor.IsPlayer && actor.ServerId != m_serverId)
                    pNpc = &actor;
            if (!pNpc)
            {
                spdlog::error("[script] cast at npc: this bot has registered no NPC");
                return true;
            }
        }
        const glm::vec3 cTargetAt = pNpc ? (pNpc->PositionKnown ? pNpc->Position : m_npcPosition) : pHost->Position;
        const glm::vec3 cWay = cTargetAt - m_position;
        const float cHeading = std::atan2(cWay.x, cWay.y);
        m_yaw = cAway ? cHeading + glm::pi<float>() : cHeading;
        m_castAiming = cAway && !(args.size() > 2 && args[2] == "noaim");
        m_castAim[0] = cHeading;
        m_castAim[1] = 0.f;
        SendMovement();

        SpellCastRequest request{};
        request.CasterId = m_serverId;
        request.SpellFormId = Skyrim(spell);
        request.CastingSource = 1;
        request.IsDualCasting = false;
        request.DesiredTarget = cAway ? 0 : pNpc ? pNpc->ServerId : pHost->ServerId;
        SendMsg(request);
        if (pNpc)
            spdlog::info("[script] spell {:X} cast at NPC {:X}, {:.0f} units away", spell, pNpc->ServerId, glm::length(cWay));
        else
            spdlog::info("[script] spell {:X} cast at the host{}", spell, cAway ? (m_castAiming ? ", the body turned away and the aim sent" : ", the body turned away and no aim sent") : "");
        return true;
    }

    // "curse ask|accept|decline other|<player id> bite|lordbite|blood": this bot asks that player for a curse, or answers their ask, as the menu's player list does.
    // "curse offer none|<bite|lordbite|blood ...>": this bot tells which curses it can pass on, as a player's game does when that changes.
    if (name == "curse")
    {
        static constexpr std::array<const char*, 3> cKinds{"bite", "lordbite", "blood"};
        if (!args.empty() && args[0] == "offer")
        {
            CursesToGiveRequest request{};
            for (size_t i = 1; i < args.size(); ++i)
            {
                const auto cKind = std::find(cKinds.begin(), cKinds.end(), args[i]);
                if (cKind != cKinds.end())
                    request.Curses |= CurseGiftBit(static_cast<CurseGift>(cKind - cKinds.begin()));
                else if (args[i] != "none")
                    spdlog::error("[script] curse offer takes none or bite, lordbite and blood, not '{}'", args[i]);
            }
            SendMsg(request);
            spdlog::info("[script] curse offer sent: {}", DescribeCurseGiftSet(request.Curses));
            return true;
        }

        static constexpr std::array<const char*, 3> cSteps{"ask", "accept", "decline"};
        static constexpr std::array<CurseGiftStep, 3> cStepValues{CurseGiftStep::kAsk, CurseGiftStep::kAccepted, CurseGiftStep::kDeclined};
        static constexpr const char* cUsage = "[script] curse needs ask|accept|decline, 'other' or a hex player id, and bite|lordbite|blood";
        if (args.size() != 3)
        {
            spdlog::error(cUsage);
            return true;
        }

        const auto cStep = std::find(cSteps.begin(), cSteps.end(), args[0]);
        const auto cKind = std::find(cKinds.begin(), cKinds.end(), args[2]);
        uint32_t target = 0;
        bool targetRead = true;
        if (args[1] == "other")
            target = OtherPlayerId();
        else
            targetRead = ParseHex(args[1], target);
        if (cStep == cSteps.end() || cKind == cKinds.end() || !targetRead)
        {
            spdlog::error(cUsage);
            return true;
        }

        CurseGiftRequest request{};
        request.PlayerId = target;
        request.Kind = static_cast<CurseGift>(cKind - cKinds.begin());
        request.Step = cStepValues[cStep - cSteps.begin()];
        SendMsg(request);
        spdlog::info("[script] curse {} sent to player {} for {}", args[0], target, CurseGiftName(request.Kind));
        return true;
    }

    // "revive other|<player id> [hold|letgo]": this bot held a hand on that downed player long enough, as a client asks then.
    // With hold or letgo, only that its hand went on or came off, as a client says while holding.
    if (name == "revive")
    {
        uint32_t target = 0;
        if (!args.empty() && args[0] == "other")
            target = OtherPlayerId();
        else if (args.empty() || !ParseHex(args[0], target))
        {
            spdlog::error("[script] revive needs 'other' or a hex player id");
            return true;
        }
        ReviveRequest request{};
        request.TargetPlayerId = target;
        if (args.size() > 1 && args[1] == "hold")
            request.HoldStage = ReviveRequest::kHoldStart;
        else if (args.size() > 1 && args[1] == "letgo")
            request.HoldStage = ReviveRequest::kHoldStop;
        SendMsg(request);
        spdlog::info("[script] revive of player {} sent (stage {})", target, static_cast<int>(request.HoldStage));
        return true;
    }

    if (name == "respawn")
    {
        // The client sends the respawn first and its restored health on its next value tick, so the server's stored
        // health is still the death value when the others rebuild the copy. Reproduced on purpose.
        SendMsg(PlayerRespawnRequest{});
        SendDeath(false);

        // "respawn bare" stops there. The point is to leave the server holding whatever health it had at the moment
        // of death, which is what anyone building a fresh copy of this character will be handed. A bot that helpfully
        // sends its health back afterwards repairs the very thing the test is trying to catch.
        if (!args.empty() && args[0] == "bare")
        {
            spdlog::info("Respawn sent, no health follow-up");
            return true;
        }

        m_healthRestoreAt = now + 500ms;
        m_healthRestorePending = true;
        spdlog::info("Respawn sent; health back to {:.0f} in 500 ms", m_maxHealth);
        return true;
    }

    // Walk into an interior, without a door.
    //
    // The bug this exists for: a player whose own cell unloads deletes every remote copy standing in it.
    // The server is never told, and the copy is gone until something else happens to re-send it.
    // Without this it could only be reproduced by two people and a load door, which is not a test.
    //
    // A cell change is only a message.
    // The bot says it is in an interior and the server treats it exactly as a player walking through a door, which is all the bug needs.
    if (name == "cell")
    {
        // A load door: the game loads around the player on the other side.
        m_lagCentre.reset();
        if (args.empty())
        {
            spdlog::error("[script] cell needs a hex cell id, or 'out' or 'back' to go back to the worldspace");
            return true;
        }

        // Coming out has to put the worldspace back. The first run of the doorloss pair went inside, came out
        // announcing worldspace 0, and the server withheld the bot from its partner for ever -- "other
        // worldspace". That was this command losing it, not the mod.
        static GameId s_worldSpaceBeforeInterior{};
        static glm::vec3 s_positionBeforeInterior{};

        // "cell back": out again to where the bot went in; "cell out" keeps the place it had inside.
        if (args[0] == "out" || args[0] == "back")
        {
            if (args[0] == "back")
                m_position = s_positionBeforeInterior;
            m_cell = GameId{};
            m_worldSpace = s_worldSpaceBeforeInterior;
            m_standaloneCell = false;
            SendCellEntry();
            SendMovement();
            spdlog::info("[script] back out into worldspace {:X}:{:X}", m_worldSpace.ModId, m_worldSpace.BaseId);
            return true;
        }

        // "cell world <hex>": into that worldspace of Skyrim.esm, as through a city gate.
        if (args[0] == "world")
        {
            uint32_t worldId = 0;
            if (args.size() < 2 || !ParseHex(args[1], worldId))
            {
                spdlog::error("[script] cell world needs a hex worldspace id");
                return true;
            }
            s_worldSpaceBeforeInterior = m_worldSpace;
            s_positionBeforeInterior = m_position;
            m_cell = GameId{};
            m_worldSpace = GameId{m_skyrimModId, worldId & 0x00FFFFFF};
            m_standaloneCell = false;
            SendCellEntry();
            SendMovement();
            spdlog::info("[script] through a gate into worldspace {:X}:{:X}", m_worldSpace.ModId, m_worldSpace.BaseId);
            return true;
        }

        const uint32_t baseId = static_cast<uint32_t>(std::strtoul(args[0].c_str(), nullptr, 16)) & 0x00FFFFFF;
        s_worldSpaceBeforeInterior = m_worldSpace;
        s_positionBeforeInterior = m_position;
        m_cell = GameId{m_skyrimModId, baseId};
        m_worldSpace = GameId{};
        m_standaloneCell = false;

        EnterInteriorCellRequest enter{};
        enter.CellId = m_cell;
        SendMsg(enter);
        SendMovement();

        spdlog::info("[script] entered interior cell {:X}:{:X}", m_cell.ModId, m_cell.BaseId);
        return true;
    }

    // "npcplugins <file> ...": tells the server these are the plugins of this bot's game that add or change NPCs.
    if (name == "npcplugins")
    {
        RequestNpcPlugins request{};
        for (const auto& plugin : args)
            request.Plugins.push_back(plugin.c_str());
        SendMsg(request);
        spdlog::info("[script] told the server of {} NPC plugins", request.Plugins.size());
        return true;
    }

    // "gridshift on" sends both messages centred where the bot stands, "lag" walks as the game does (its centre trails),
    // "off" sends the exterior-enter alone.
    if (name == "gridshift")
    {
        if (args.empty() || (args[0] != "on" && args[0] != "off" && args[0] != "lag"))
        {
            spdlog::error("[script] gridshift needs 'on', 'off' or 'lag'");
            return true;
        }

        m_sendGridShift = args[0] != "off";
        m_gridShiftLags = args[0] == "lag";
        m_lagCentre.reset();
        spdlog::info("[script] grid shift {}", m_gridShiftLags ? "lag: the centre trails as the game's does" :
                                               m_sendGridShift ? "on: cell changes send both messages" : "off: cell changes send the exterior enter alone");
        return true;
    }

    // Drop an item where this bot stands. The server remembers it and gives it to everyone in range now, and to anyone
    // who enters this cell later -- which is the part a two-player session could never test on purpose.
    // "dropitem <base> <n>": a stack of n.
    // "dropitem brewed": a potion brewed in this bot's game, which travels as its effects: Restore Health 25, Fortify Health 30 for 60 s.
    // "dropitem <base> poisoned": that weapon, coated with a poison brewed in this bot's game: Damage Health 15, two uses.
    if (name == "dropitem")
    {
        if (args.empty())
        {
            spdlog::error("[script] dropitem needs a hex base form id or 'brewed', e.g. 'dropitem 12EB7' (an iron dagger)");
            return true;
        }

        RequestDroppedItemAdd request{};
        request.Item.Count = -1; // the inventory change that made it, as the client sends it
        if (args[0] == "brewed")
        {
            request.Item.BaseId = GameId(0xFFFFFFFF, 0);
            request.Item.BrewedPotion.Effects = {MakeScriptEffect(m_skyrimModId, kRestoreHealth, 25.f, 0), MakeScriptEffect(m_skyrimModId, kFortifyHealth, 30.f, 60)};
        }
        else
            request.Item.BaseId = GameId(m_skyrimModId, static_cast<uint32_t>(std::strtoul(args[0].c_str(), nullptr, 16)) & 0x00FFFFFF);
        for (size_t i = 1; i < args.size(); ++i)
        {
            if (args[i] == "poisoned")
            {
                request.Item.ExtraPoisonId = GameId(0xFFFFFFFF, 0);
                request.Item.ExtraPoisonCount = 2;
                request.Item.BrewedPoison.IsPoison = true;
                request.Item.BrewedPoison.Effects = {MakeScriptEffect(m_skyrimModId, kDamageHealth, 15.f, 0)};
            }
            else if (const int count = std::atoi(args[i].c_str()); count > 0)
                request.Item.Count = -count;
        }
        request.CellId = m_cell;
        request.WorldSpaceId = m_worldSpace;
        request.Position = m_position;
        SendMsg(request);
        m_pendingDropBase = request.Item.BaseId;

        spdlog::info("[script] dropped {:X}:{:X}{} at ({:.0f}) in cell {:X}", request.Item.BaseId.ModId, request.Item.BaseId.BaseId,
                     request.Item.ExtraPoisonId ? ", poisoned" : "", m_position, m_cell.BaseId);
        return true;
    }

    // Pick up an item the server has told this bot about.
    // Set the factions of the first NPC this bot owns: "faction npc <hex faction> [rank]" leaves it in that one faction,
    // the way an owner reports a creature whose allegiances changed (a bandit turned on, a creature charmed). For
    // "factions corrected on return": the other player was away when it happened (live-factions, 2026-10-03).
    if (name == "faction")
    {
        uint32_t factionId = 0;
        if (args.size() < 2 || args[0] != "npc" || !ParseHex(args[1], factionId))
        {
            spdlog::error("[script] faction needs 'npc' and a hex faction id, e.g. 'faction npc DB1 0'");
            return true;
        }
        const KnownActor* pNpc = nullptr;
        for (const auto& actor : m_actors)
            if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
            {
                pNpc = &actor;
                break;
            }
        if (!pNpc)
        {
            spdlog::warn("[script] faction: this bot owns no NPC");
            return true;
        }
        Faction faction{};
        faction.Id = Skyrim(factionId);
        faction.Rank = static_cast<int8_t>(args.size() > 2 ? std::atoi(args[2].c_str()) : 0);
        RequestFactionsChanges request{};
        request.Changes[pNpc->ServerId].ExtraFactions.push_back(faction);
        SendMsg(request);
        spdlog::info("[script] NPC {:X} put in faction {:X} at rank {}", pNpc->ServerId, factionId, faction.Rank);
        return true;
    }

    // "handtargets <lx> <ly> <lz> <rx> <ry> <rz>": where a replayed VR pose says the hands are, relative to the body's
    // root (x right, y forward, z up), instead of where the recording had them. For the hands test: the rig's headset
    // has no controllers, so a pose recorded from it has both hands on the floor, out of any arm's reach.
    if (name == "handtargets")
    {
        float v[6]{};
        for (int i = 0; i < 6; ++i)
            if (args.size() < 6 || !ParseFloat(args[i], v[i]))
            {
                spdlog::error("[script] handtargets needs six numbers: left x y z, right x y z");
                return true;
            }
        m_handTargets[0] = glm::vec3(v[0], v[1], v[2]);
        m_handTargets[1] = glm::vec3(v[3], v[4], v[5]);
        m_hasHandTargets = true;
        spdlog::info("[script] replayed hands at L({}, {}, {}) R({}, {}, {})", v[0], v[1], v[2], v[3], v[4], v[5]);
        return true;
    }

    // "handlift <units>": a replayed VR pose says the hands are this much higher than the recording had them, 0 to stop.
    // The joint angles stay, so the copy's own arms leave its hands that much below, as with a body that stands higher or lower than its owner's.
    if (name == "handlift")
    {
        if (args.empty() || !ParseFloat(args[0], m_handLift))
        {
            spdlog::error("[script] handlift needs a number of units");
            return true;
        }
        spdlog::info("[script] replayed hands raised by {}", m_handLift);
        return true;
    }

    // "npcfly on|off": the NPC's next movement updates say it is flying (Movement::Flying), as a dragon's owner's game
    // does while it is in the air; sent at once with no movement.
    if (name == "npcfly")
    {
        m_npcFlying = args.empty() || args[0] != "off";
        spdlog::info("[script] the NPC is {}", m_npcFlying ? "flying" : "not flying");
        return StepCommand(Command{"npcmove", {"0", "0", "0"}, acCommand.Line}, aFirstTick);
    }

    // "npcmove <dx> <dy> <dz>": the first NPC this bot owns moved by that much in one update, the way an owner's game
    // reports a body it is dragging. For the dead-body hand-off: a body its owner moves must not be asked for by a
    // game that only watches it move (2026-10-03 20:55, the Mistwatch dragon's corpse traded back and forth).
    if (name == "npcmove")
    {
        // "npcmove here": the NPC goes to where this bot stands.
        const bool cHere = !args.empty() && args[0] == "here";
        float dx = 0.f, dy = 0.f, dz = 0.f;
        if (!cHere && (args.size() < 3 || !ParseFloat(args[0], dx) || !ParseFloat(args[1], dy) || !ParseFloat(args[2], dz)))
        {
            spdlog::error("[script] npcmove needs an offset, e.g. 'npcmove 0 40 0', or 'here'");
            return true;
        }
        uint32_t npcId = kNoId;
        for (const auto& actor : m_actors)
            if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                npcId = actor.ServerId;
        if (npcId == kNoId)
        {
            spdlog::warn("[script] npcmove: this bot owns no NPC");
            return true;
        }
        m_npcPosition = cHere ? m_position : m_npcPosition + glm::vec3(dx, dy, dz);
        ClientReferencesMoveRequest message{};
        message.Tick = GetClock().GetCurrentTick();
        ReferenceUpdate& update = message.Updates[npcId];
        update.UpdatedMovement.Position = ToNet(m_npcPosition);
        update.UpdatedMovement.Flying = m_npcFlying;
        update.UpdatedMovement.CellId = m_cell;
        update.UpdatedMovement.WorldSpaceId = m_worldSpace;
        // "npcmove <dx> <dy> <dz> cell <hex>": the NPC alone goes into that interior cell of Skyrim.esm, as a follower through a door.
        uint32_t interiorId = 0;
        if (args.size() > 4 && args[3] == "cell" && ParseHex(args[4], interiorId))
        {
            update.UpdatedMovement.CellId = GameId{m_skyrimModId, interiorId & 0x00FFFFFF};
            update.UpdatedMovement.WorldSpaceId = GameId{};
        }
        // "npcmove <dx> <dy> <dz> posed": with a position-only body pose, as an owner sends while it moves a body with no humanoid skeleton.
        // "... posed bones": with the joint rotations of the last captured pose instead, as an owner sends while it drags a humanoid body.
        if (args.size() > 3 && args[3] == "posed")
        {
            VRPose& pose = update.UpdatedVRPose;
            pose.HasData = true;
            pose.NoBones = true;
            if (args.size() > 4 && args[4] == "bones")
            {
                const VRPose* pLast = LastCapturedBones();
                if (!pLast)
                {
                    spdlog::error("[script] npcmove posed bones: no captured pose to send");
                    return true;
                }
                pose = *pLast;
                pose.HasHandCheck = false;
                pose.HasWeapons = false;
            }
            pose.HasRootPosition = true;
            pose.RootPosition[0] = m_npcPosition.x;
            pose.RootPosition[1] = m_npcPosition.y;
            pose.RootPosition[2] = m_npcPosition.z;
        }
        // Reliable, unlike a stream of movement: this one step is all the test sends, and no later one would make it good.
        SendMsg(message);
        spdlog::info("[script] NPC {:X} moved to ({:.0f})", npcId, m_npcPosition);
        return true;
    }

    // "holdbones ref:<hex> <seconds>": the bones of an NPC another game runs, sent as a game does whose player holds it while it stays there (it sits).
    // They are those of the last captured pose; without one every bone is unturned, which only shows that they arrive.
    if (name == "holdbones")
    {
        float seconds = 0.f;
        const KnownActor* pHeld = args.empty() ? nullptr : ActorOfRef(args[0]);
        if (!pHeld || args.size() < 2 || !ParseFloat(args[1], seconds))
        {
            spdlog::error("[script] holdbones needs the reference of a known actor and seconds, e.g. 'holdbones ref:3550C 5'");
            return true;
        }
        static Clock::time_point s_nextSend{};
        if (now >= s_nextSend)
        {
            s_nextSend = now + std::chrono::milliseconds(33);
            ClientReferencesMoveRequest message{};
            message.Tick = GetClock().GetCurrentTick();
            ReferenceUpdate& update = message.Updates[pHeld->ServerId];
            update.UpdatedMovement.Position = ToNet(pHeld->PositionKnown ? pHeld->Position : m_position);
            update.UpdatedMovement.CellId = m_cell;
            update.UpdatedMovement.WorldSpaceId = m_worldSpace;
            VRPose& pose = update.UpdatedVRPose;
            pose.HasData = true;
            if (const VRPose* pLast = LastCapturedBones())
            {
                pose.HasLegs = pLast->HasLegs;
                pose.Bones = pLast->Bones;
            }
            SendMsg(message, MovementFlags());
        }
        if (Seconds(now - m_commandStart) < seconds)
            return false;
        spdlog::info("[script] let go of {:X} after sending its bones for {:.0f} s", pHeld->ServerId, seconds);
        return true;
    }

    // "activate <hex reference> by other|me|npc|nobody [door state]": an activation of that reference of Skyrim.esm, in this bot's cell.
    // "by other" sends it in the name of the other player's character, as a game does when it sends on a door replayed on that player's copy.
    // "by me" sends it in this bot's own name; the game replays it on this bot's copy, and a game that sends the replay on sends it back here (see activationsback).
    // "by npc" sends it in the name of the first NPC this bot owns; the game has a copy of it.
    // "by nobody" sends it in the name of an actor no game has, as a door opened by an NPC the receiving game has no copy of.
    // The server relays it to the players in that cell, the game among them.
    // "refenable <hex> on|off": as party leader, tells the server a script here switched that Skyrim.esm reference.
    if (name == "refenable")
    {
        uint32_t refId = 0;
        if (args.size() < 2 || !ParseHex(args[0], refId) || (args[1] != "on" && args[1] != "off"))
        {
            spdlog::error("[script] refenable needs a hex reference and on or off");
            return true;
        }
        RequestReferenceEnable request{};
        request.Changes.push_back({GameId(m_skyrimModId, refId), args[1] == "on"});
        SendMsg(request);
        spdlog::info("[script] reference {:X} switched {} here, sent to the party", refId, args[1]);
        return true;
    }

    if (name == "activate")
    {
        uint32_t refId = 0;
        if (args.size() < 3 || !ParseHex(args[0], refId) || args[1] != "by" || (args[2] != "other" && args[2] != "me" && args[2] != "npc" && args[2] != "nobody"))
        {
            spdlog::error("[script] activate needs a hex reference and 'by other', 'by me', 'by npc' or 'by nobody'");
            return true;
        }
        constexpr uint32_t cNobody = 0x7FFFFF0;
        uint32_t otherId = args[2] == "me" ? m_serverId : args[2] == "nobody" ? cNobody : kNoId;
        for (const auto& player : m_players)
            if (args[2] == "other" && otherId == kNoId && player.ServerId != m_serverId)
            {
                otherId = player.ServerId;
                break;
            }
        for (const auto& actor : m_actors)
            if (args[2] == "npc" && otherId == kNoId && actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
            {
                otherId = actor.ServerId;
                break;
            }
        if (otherId == kNoId)
        {
            spdlog::warn("[script] activate: nobody else is here");
            return true;
        }
        ActivateRequest request{};
        request.Id = Skyrim(refId);
        request.CellId = m_cell;
        // "... cell <hex>": the door's cell given outright, e.g. the next cell over from where the players stand.
        for (size_t i = 3; i + 1 < args.size(); ++i)
        {
            uint32_t cellId = 0;
            if (args[i] == "cell" && ParseHex(args[i + 1], cellId))
                request.CellId = Skyrim(cellId);
        }
        request.ActivatorId = otherId;
        // The state the door had before it was used, as the sender saw it: a game replays a door's activation only when
        // its own door is in that state too. 3 is "closed", what a load door reports (TESObjectREFR::OpenState).
        float state = 3.f;
        if (args.size() >= 4)
            ParseFloat(args[3], state);
        request.PreActivationOpenState = static_cast<uint8_t>(state);
        SendMsg(request);
        if (const uint8_t cAfter = DoorState::AfterActivation(request.PreActivationOpenState))
            m_doorStates[refId] = cAfter;
        spdlog::info("[script] activation of {:X} sent in the name of {:X}, in cell {:X}", refId, otherId, m_cell.BaseId);
        return true;
    }

    // "report": what this bot knows of the world, one "[report]" line each, for live-check's desync scan (CHECK desync, told).
    // Every NPC with its reference (Skyrim.esm, or none), life and where its owner last had it; every door state and lock it knows.
    if (name == "report")
    {
        for (const auto& actor : m_actors)
        {
            if (actor.IsPlayer)
                continue;
            const std::string cRef = actor.Ref.ModId == m_skyrimModId && actor.Ref.BaseId ? fmt::format("{:X}", actor.Ref.BaseId) : std::string("none");
            const glm::vec3 cPlace = actor.OwnedByUs ? m_npcPosition : actor.Position;
            const std::string cAt = actor.PositionKnown || actor.OwnedByUs ? fmt::format("{:.0f} {:.0f} {:.0f}", cPlace.x, cPlace.y, cPlace.z) : std::string("unknown");
            const std::string cHealth = actor.HealthKnown ? fmt::format("{:.0f}", actor.Health) : std::string("unknown");
            spdlog::info("[report] actor {:X} ref {} {} {} at {} health {}", actor.ServerId, cRef, actor.Dead ? "dead" : "alive", actor.OwnedByUs ? "ours" : "theirs", cAt, cHealth);
        }
        for (const auto& [refId, state] : m_doorStates)
            spdlog::info("[report] door {:X} {}", refId, state == DoorState::kOpen || state == DoorState::kOpening ? "open" : "closed");
        for (const auto& [refId, locked] : m_locks)
            spdlog::info("[report] lock {:X} {}", refId, locked ? "locked" : "unlocked");
        for (const auto& player : m_players)
            if (player.ServerId != m_serverId)
                spdlog::info("[report] player {:.0f} {:.0f} {:.0f}", player.Position.x, player.Position.y, player.Position.z);
        spdlog::info("[report] me {:.0f} {:.0f} {:.0f}", m_position.x, m_position.y, m_position.z);
        spdlog::info("[report] end");
        return true;
    }

    // "moveobject <hex reference> <x> <y> <z> held|rest": a world object of Skyrim.esm moved by this bot's hand to that
    // place, the way a client reports one carried or pushed (cell and worldspace are the bot's own).
    if (name == "moveobject")
    {
        uint32_t refId = 0;
        float x = 0.f, y = 0.f, z = 0.f;
        if (args.size() < 5 || !ParseHex(args[0], refId) || !ParseFloat(args[1], x) || !ParseFloat(args[2], y) || !ParseFloat(args[3], z))
        {
            spdlog::error("[script] moveobject needs a hex reference, x y z and held|rest");
            return true;
        }
        RequestWorldObjectMove request{};
        request.ObjectId = Skyrim(refId);
        request.CellId = m_cell;
        request.WorldSpaceId = m_worldSpace;
        request.Position = ToNet(glm::vec3(x, y, z));
        request.AtRest = args[4] == "rest";
        SendMsg(request);
        spdlog::info("[script] world object {:X} moved to ({:.0f}, {:.0f}, {:.0f}){}", refId, x, y, z, request.AtRest ? ", at rest" : "");
        return true;
    }

    // "takeobject <hex reference> <x> <y> <z>": a world object of Skyrim.esm, lying there, taken into this bot's
    // inventory, the way a client reports a placed book it picked up (activation sync leaves books out). The other games
    // disable theirs; the server picks who to tell by that place.
    if (name == "takeobject")
    {
        uint32_t refId = 0;
        float x = 0.f, y = 0.f, z = 0.f;
        if (args.size() < 4 || !ParseHex(args[0], refId) || !ParseFloat(args[1], x) || !ParseFloat(args[2], y) || !ParseFloat(args[3], z))
        {
            spdlog::error("[script] takeobject needs a hex reference and the x y z it lies at");
            return true;
        }
        RequestWorldObjectMove request{};
        request.ObjectId = Skyrim(refId);
        request.CellId = m_cell;
        request.WorldSpaceId = m_worldSpace;
        request.Position = ToNet(glm::vec3(x, y, z));
        request.Taken = true;
        SendMsg(request);
        spdlog::info("[script] world object {:X} taken at ({:.0f}, {:.0f}, {:.0f})", refId, x, y, z);
        return true;
    }

    // Put an item in this bot's own inventory, the way a real client reports one it picked up or bought: the other
    // players' copies of this character then own it too. Without it an "equip" names an item the copy does not have,
    // and the game ignores it (live-equip, 2026-10-03: the copy never held the sword it was told to equip).
    // "additem <base> <n> npc": into the NPC this bot owns instead, as its owner's game reports it.
    if (name == "additem")
    {
        uint32_t baseId = 0;
        if (args.empty() || !ParseHex(args[0], baseId))
        {
            spdlog::error("[script] additem needs a hex base form id, e.g. 'additem 12EB7 1'");
            return true;
        }
        RequestInventoryChanges request{};
        request.ServerId = m_serverId;
        request.OwnershipEpoch = m_ownershipEpoch;
        if (args.size() > 2 && args[2] == "npc")
        {
            const KnownActor* pNpc = nullptr;
            for (const auto& actor : m_actors)
                if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                    pNpc = &actor;
            if (!pNpc)
            {
                spdlog::warn("[script] additem: this bot owns no NPC");
                return true;
            }
            request.ServerId = pNpc->ServerId;
            request.OwnershipEpoch = pNpc->OwnershipEpoch;
        }
        request.Item.BaseId = Skyrim(baseId);
        request.Item.Count = args.size() > 1 ? std::atoi(args[1].c_str()) : 1;
        // "additem <base> <n> quest": a quest object, as a game sends one taken from a container or given by a script.
        // "additem <base> <n> quest pickup": the same, as the echo of a pick-up from the world.
        request.Item.IsQuestItem = args.size() > 2 && args[2] == "quest";
        request.PickedUp = request.Item.IsQuestItem && args.size() > 3 && args[3] == "pickup";
        request.UpdateClients = true;
        SendMsg(request);
        spdlog::info("[script] {} of {:X} added to the inventory of server character {:X}{}", request.Item.Count, baseId, request.ServerId, request.PickedUp ? " (picked up)" : "");
        return true;
    }

    // "loot take|give|put <base>:<count>[:tempered] ...": moves stacks between this bot and the NPC it registered last,
    // which another game owns by now, all in this one tick, as a player taking several items from a corpse at once.
    // A tempered item keeps its own extra data list in the owner's game (live-loot-taken-while-open).
    if (name == "loot")
    {
        LootMove move = LootMove::Take;
        std::vector<Inventory::Entry> items;
        if (!ParseLootMove(args, m_skyrimModId, move, items))
        {
            spdlog::error("[script] loot needs take|give|put and items as <base>:<count>[:tempered], e.g. 'loot take 12EB7:1:tempered F:25'");
            return true;
        }

        const KnownActor* pNpc = nullptr;
        for (const auto& actor : m_actors)
            if (actor.ServerId == m_lastNpcId && !actor.OwnedByUs)
                pNpc = &actor;
        if (!pNpc)
        {
            spdlog::warn("[script] loot: the NPC this bot registered is not another game's");
            return true;
        }

        for (const Inventory::Entry& item : items)
            SendLootChanges(move, *pNpc, item);
        spdlog::info("[script] loot {}: {} stacks moved with server character {:X} at epoch {}", args[0], items.size(), pNpc->ServerId, pNpc->OwnershipEpoch);
        return true;
    }

    if (name == "pickup")
    {
        if (m_drops.empty())
        {
            spdlog::warn("[script] pickup: nothing lying here that the server has mentioned");
            return true;
        }

        RequestDroppedItemRemove request{};
        request.Id = DropToHandle();
        SendMsg(request);
        spdlog::info("[script] picked up dropped item {}", request.Id);
        m_dropPlaces.erase(request.Id);
        m_drops.erase(request.Id);
        return true;
    }

    // Move an item the server has told this bot about, the way a hand carrying it does: 'held' while it travels,
    // 'rest' once it is put down. The offset is from where the bot last knew the item to be.
    if (name == "moveitem")
    {
        float dx = 0.f, dy = 0.f, dz = 0.f;
        if (args.size() < 4 || !ParseFloat(args[0], dx) || !ParseFloat(args[1], dy) || !ParseFloat(args[2], dz) || (args[3] != "held" && args[3] != "rest"))
        {
            spdlog::error("[script] moveitem needs an offset and held|rest, e.g. 'moveitem 0 150 0 held'");
            return true;
        }
        if (m_drops.empty())
        {
            spdlog::warn("[script] moveitem: nothing lying here that the server has mentioned");
            return true;
        }

        const uint32_t id = DropToHandle();
        glm::vec3& place = m_dropPlaces[id];
        place += glm::vec3(dx, dy, dz);

        RequestDroppedItemMove request{};
        request.Id = id;
        request.Position = place;
        request.AtRest = args[3] == "rest";
        SendMsg(request);
        spdlog::info("[script] moved dropped item {} to ({:.0f}){}", id, place, request.AtRest ? ", put down" : ", still held");
        return true;
    }

    // "missdeath": the next death the server sends is dropped, so this bot's copy of that actor stands as if the word never came.
    if (name == "missdeath")
    {
        m_missNextDeath = true;
        spdlog::info("[script] the next death sent here is dropped");
        return true;
    }

    // Keep an actor the server hands over, instead of refusing it.
    if (name == "ownership")
    {
        if (args.empty() || (args[0] != "accept" && args[0] != "refuse"))
        {
            spdlog::error("[script] ownership needs 'accept' or 'refuse'");
            return true;
        }

        m_acceptOwnership = args[0] == "accept";
        spdlog::info("[script] ownership {}", m_acceptOwnership ? "accept: actors handed to us are kept" : "refuse: actors handed to us go straight back");
        return true;
    }

    // "teleport <x> <y>": appear somewhere else in the same worldspace, the way a player crosses the map by fast travel.
    // A cell change by coordinates sends no cell-change message, so the bot would not follow the host there on its
    // own (live-whiterun, 2026-10-03: it stayed at Mistwatch while the player stood at Whiterun's gate). The grid it
    // now stands in is reported on the next tick.
    // "teleport away": far out of everyone's range (fifteen cells east), so the other players' copies of this
    // character are removed; "teleport back": to where it left from, cell included, so the server sends the
    // character again -- with whatever it holds now, e.g. a weapon drawn ("draw on").
    if (name == "teleport" && !args.empty() && (args[0] == "away" || args[0] == "back"))
    {
        if (args[0] == "away")
        {
            m_awayFrom = m_position;
            m_awayFromCell = m_cell;
            m_awayFromStandalone = m_standaloneCell;
            m_isAway = true;
            m_position.x += 61440.f;
            m_standaloneCell = true;
            m_cell = GameId{};
        }
        else if (m_isAway)
        {
            m_position = m_awayFrom;
            m_cell = m_awayFromCell;
            m_standaloneCell = m_awayFromStandalone;
            m_isAway = false;
            // Outdoors the change of grid square reports the return by itself; indoors nothing else would.
            if (IsIndoors())
                SendCellEntry();
        }
        spdlog::info("[script] teleported {} ({:.0f}, {:.0f})", args[0], m_position.x, m_position.y);
        return true;
    }

    // "holdpose on|off": after a replay, keep sending the last VR pose it sent with this character's movement, so the
    // copy stays posed for as long as a test needs (the replayed stream alone ends, and the copy's pose with it).
    if (name == "holdpose")
    {
        m_holdPose = args.empty() || args[0] != "off";
        spdlog::info("[script] holding the last replayed pose: {}{}", m_holdPose ? "on" : "off", m_holdPose && !m_lastReplayedPose.HasData ? " (none replayed yet)" : "");
        return true;
    }

    // "voice on|off": voice turned on or off in this bot's menu (VoiceStateRequest). Off, it neither speaks nor hears.
    if (name == "voice")
    {
        VoiceStateRequest request{};
        request.Enabled = args.empty() || args[0] != "off";
        SendMsg(request);
        spdlog::info("[script] voice {}", request.Enabled ? "on" : "off");
        return true;
    }

    // "speak [file]": replays a client's microphone test recording (logs\voice_test.bin; the default is that name in
    // the current folder) as this bot's voice, piece by piece with its own timing, unreliable like a client.
    // "speak test <n>": n pieces of filler, 60 ms apart, for the server's routing only (no game decodes them).
    if (name == "speak" && !args.empty() && args[0] == "test")
    {
        const uint32_t cCount = args.size() > 1 ? static_cast<uint32_t>(std::strtoul(args[1].c_str(), nullptr, 10)) : 40;
        m_speech.clear();
        for (uint32_t i = 0; i < cCount; ++i)
            m_speech.push_back(VoicePiece{i * 60, std::vector<uint8_t>(260, static_cast<uint8_t>(i))});
        m_speechNext = 0;
        m_speechStart = Clock::now();
        spdlog::info("[script] speak: {} test pieces", cCount);
        return true;
    }
    if (name == "speak")
    {
        const std::string cPath = args.empty() ? std::string("voice_test.bin") : args[0];
        std::ifstream file(cPath, std::ios::binary);
        if (!file)
        {
            spdlog::error("[script] speak: cannot open {}", cPath);
            return true;
        }
        m_speech.clear();
        for (;;)
        {
            uint32_t atMs = 0, size = 0;
            if (!file.read(reinterpret_cast<char*>(&atMs), sizeof(atMs)) || !file.read(reinterpret_cast<char*>(&size), sizeof(size)) || size > VoiceDataRequest::kMaxBytes)
                break;
            VoicePiece piece{atMs, std::vector<uint8_t>(size)};
            if (!file.read(reinterpret_cast<char*>(piece.Bytes.data()), size))
                break;
            m_speech.push_back(std::move(piece));
        }
        m_speechNext = 0;
        m_speechStart = Clock::now();
        spdlog::info("[script] speak: {} pieces from {}, {} ms", m_speech.size(), cPath, m_speech.empty() ? 0 : m_speech.back().AtMs);
        return true;
    }

    // "clash other|<hex> [left|right]": this character's hand met that character's weapon (ClashRequest), as a client
    // says it when the other player's sword touches one of its HIGGS bodies.
    if (name == "clash")
    {
        uint32_t id = kNoId;
        if (!args.empty() && args[0] == "other")
        {
            for (const auto& player : m_players)
                if (player.ServerId != m_serverId)
                {
                    id = player.ServerId;
                    break;
                }
        }
        else if (!args.empty())
            id = static_cast<uint32_t>(std::strtoul(args[0].c_str(), nullptr, 16));
        if (!m_hasCharacter || id == kNoId)
        {
            spdlog::error("[script] clash needs a character to have met, e.g. 'clash other right'");
            return true;
        }
        ClashRequest request{};
        request.OtherId = id;
        request.OtherSide = args.size() > 1 && args[1] == "left" ? 0 : 1;
        request.OwnSide = 1;
        request.Point = m_position;
        request.Speed = 250.f;
        request.Tick = GetClock().GetCurrentTick();
        SendMsg(request);
        spdlog::info("[script] clash sent against {} ({} weapon)", id, request.OtherSide ? "right" : "left");
        return true;
    }

    // "audit time <hour>": this bot's game shows that hour, as a game's audit report says it (RequestAuditReport), so the server's hour check is tested.
    // "audit probe <hex subject>": this bot saw a test event now, which no other game sees, so the server names the games that missed it.
    // "audit keep <kind> me|other|npc[/<detail>] <number ...>": this bot's game reports that state at every mark, as a player's game does, so a copy of it here is compared.
    // "audit keep none": it reports none any more.
    if (name == "audit")
        return RunAuditCommand(args);

    // "draw on|off": this character's weapon drawn or sheathed, as a client says it (DrawWeaponRequest).
    // The server keeps it for the next spawn of the character and passes a player's on to the others live.
    // After it, replayed poses no longer draw or sheathe by themselves.
    if (name == "draw")
    {
        if (!m_hasCharacter)
            return true;
        const bool cDrawn = args.empty() || args[0] != "off";
        m_drawSetByScript = true;
        SendWeaponDrawn(cDrawn);
        spdlog::info("[script] weapon {}", cDrawn ? "drawn" : "sheathed");
        return true;
    }

    // "swing": this character strikes with its right hand, as a client reports a player's attack; "draw on" first.
    // What the strike lands on is up to each game that shows it: this bot tells nobody that it hit.
    if (name == "swing")
    {
        if (!m_hasCharacter)
            return true;
        // The game's ActionRightAttack and the plain attack's idle, with the state bits of a character that holds its weapon out.
        constexpr uint32_t cRightAttack = 0x13005;
        constexpr uint32_t cAttackIdle = 0x13215;
        constexpr uint32_t cWeaponOut = 0x106860;
        constexpr uint32_t cPerformedByPlayerOrAi = 2;
        ActionEvent swing{};
        swing.Tick = GetClock().GetCurrentTick();
        swing.ActorId = m_serverId;
        swing.ActionId = cRightAttack;
        swing.IdleId = cAttackIdle;
        swing.State2 = cWeaponOut;
        swing.Type = cPerformedByPlayerOrAi;
        swing.EventName = "attackStart";
        RequestActionEvents actions{};
        actions.Actions[m_serverId].push_back(swing);
        SendMsg(actions);
        spdlog::info("[script] swings its weapon");
        return true;
    }

    // "nock on|off": an arrow on this character's bow string, or none, as a VR client says it (ArrowNockedRequest); the
    // server passes it on and the other players' games attach the arrow on their copy of this character.
    // "nock hand [left|right] [x y z]": an arrow held in that hand (right by default), its head at x y z in the space of
    // the hand bone (by default where a VR player's game holds it).
    if (name == "nock")
    {
        ArrowNockedRequest request{};
        if (!args.empty() && args[0] == "hand")
        {
            request.InHand = true;
            request.HandSide = args.size() > 1 && args[1] == "left" ? 0 : 1;
            request.HandOffset = glm::vec3{0.f, 0.f, 67.f};
            float x = 0.f, y = 0.f, z = 0.f;
            if (args.size() > 4 && ParseFloat(args[2], x) && ParseFloat(args[3], y) && ParseFloat(args[4], z))
                request.HandOffset = glm::vec3{x, y, z};
            SendMsg(request);
            spdlog::info("[script] arrow in the {} hand, its head at ({:.0f})", request.HandSide ? "right" : "left", request.HandOffset);
            return true;
        }
        request.Nocked = args.empty() || args[0] != "off";
        SendMsg(request);
        spdlog::info("[script] arrow {} the string", request.Nocked ? "on" : "off");
        return true;
    }

    // "enter <hex world space> <x> <y> <z>": goes outdoors into another world space at that point, as a teleport there would.
    // A bot follows its host only through cell entries the server relays in range, never across world spaces, so a script
    // that sends the player into another world space sends the bot there with this.
    if (name == "enter")
    {
        uint32_t worldSpaceId = 0;
        glm::vec3 position{};
        if (args.size() < 4 || !ParseHex(args[0], worldSpaceId) || !ParseFloat(args[1], position.x) || !ParseFloat(args[2], position.y) || !ParseFloat(args[3], position.z))
        {
            spdlog::error("[script] enter needs a hex world space and x y z, e.g. 'enter D45F0 136590 43240 -12185'");
            return true;
        }
        m_worldSpace = Skyrim(worldSpaceId);
        m_position = position;
        m_walkTarget = position;
        m_cell = GameId{}; // a synthetic one for the grid square (SendCellEntry)
        SendCellEntry();
        spdlog::info("[script] entered world space {:X} at ({:.0f})", worldSpaceId, position);
        return true;
    }

    if (name == "teleport")
    {
        float x = 0.f, y = 0.f;
        if (args.size() < 2 || !ParseFloat(args[0], x) || !ParseFloat(args[1], y))
        {
            spdlog::error("[script] teleport needs x and y, e.g. 'teleport 22528 -10240'");
            return true;
        }
        m_position.x = x;
        m_position.y = y;
        m_standaloneCell = true; // no real cell: the grid square is reported instead
        m_cell = GameId{};
        spdlog::info("[script] teleported to ({:.0f}, {:.0f})", x, y);
        return true;
    }

    // Stop going where the host goes. A bot follows the host through every load door, which is what most tests
    // want; the ones about what is left behind when a player walks away need somebody to stay behind.
    // "claim ref:<hex> [follower|held]": ask the server for the actor of that reference, as a game asks for an actor it has
    // loaded (a party leader's claim), for its own follower (RequestOwnershipClaim::Follower), or for a living NPC its player
    // holds in a hand (RequestOwnershipClaim::Held).
    // "claim captured": ask for the actor the last "capture" recorded, so "replay npc" can play the recording onto the game's copy.
    if (name == "claim" && !args.empty() && args[0] == "captured")
    {
        const KnownActor* pFound = nullptr;
        for (const auto& actor : m_actors)
            if (actor.ServerId == m_captureId)
                pFound = &actor;
        if (!pFound)
        {
            spdlog::error("[script] claim: the captured actor is not known any more");
            return true;
        }
        RequestOwnershipClaim request{};
        request.ServerId = pFound->ServerId;
        request.ExpectedOwnershipEpoch = pFound->OwnershipEpoch;
        SendMsg(request);
        spdlog::info("[script] claimed the captured actor {:X} at epoch {}", request.ServerId, request.ExpectedOwnershipEpoch);
        return true;
    }

    if (name == "claim" && !args.empty() && args[0].rfind("ref:", 0) == 0)
    {
        const KnownActor* pFound = ActorOfRef(args[0]);
        if (!pFound)
        {
            spdlog::error("[script] claim: no actor of reference {} known", args[0].substr(4));
            return true;
        }
        RequestOwnershipClaim request{};
        request.ServerId = pFound->ServerId;
        request.ExpectedOwnershipEpoch = pFound->OwnershipEpoch;
        request.Follower = args.size() > 1 && args[1] == "follower";
        request.Held = args.size() > 1 && args[1] == "held";
        SendMsg(request);
        spdlog::info("[script] claimed actor {:X} (reference {:X}) at epoch {}{}", request.ServerId, pFound->Ref.BaseId & 0x00FFFFFF, request.ExpectedOwnershipEpoch,
                     request.Follower ? " as our follower" : request.Held ? " as held in our player's hand" : "");
        return true;
    }

    // "follower ref:<hex> on|off": say this bot's player gained or lost that follower, as a game does when her flag changes.
    if (name == "follower" && args.size() > 1 && args[0].rfind("ref:", 0) == 0)
    {
        const KnownActor* pFound = ActorOfRef(args[0]);
        if (!pFound)
        {
            spdlog::error("[script] follower: no actor of reference {} known", args[0].substr(4));
            return true;
        }
        RequestFollowerState request{};
        request.ServerId = pFound->ServerId;
        request.IsFollower = args[1] == "on";
        SendMsg(request);
        spdlog::info("[script] actor {:X} (reference {:X}) reported as {} our follower", request.ServerId, pFound->Ref.BaseId & 0x00FFFFFF, request.IsFollower ? "now" : "no longer");
        return true;
    }

    // "party lead": if the server makes this bot the party leader (it joined first, after a server restart), it keeps
    // the leadership instead of leaving, so the host's game is a plain member -- what a game that does not lead does.
    if (name == "party" && !args.empty() && args[0] == "lead")
    {
        m_keepLeadership = true;
        spdlog::info("[script] keeping the party's leadership if the server gives it");
        return true;
    }

    // "party give": as the party's leader, hands the lead to the other member, as the party menu does.
    if (name == "party" && !args.empty() && args[0] == "give")
    {
        const auto cOther = std::find_if(m_partyMembers.begin(), m_partyMembers.end(), [this](const uint32_t aId) { return aId != m_partyLeaderId; });
        if (cOther == m_partyMembers.end() || m_partyLeaderId != m_playerId)
        {
            spdlog::warn("Line {}: party give: this bot does not lead a party with another member", acCommand.Line);
            return true;
        }
        m_keepLeadership = false;
        m_leftParty = true; // the lead may not come back to this bot and make it leave
        PartyChangeLeaderRequest request{};
        request.PartyMemberPlayerId = *cOther;
        SendMsg(request);
        spdlog::info("[script] the party's lead handed to player {}", *cOther);
        return true;
    }

    // "weather <hex>": as the party's leader, says the weather is that Skyrim.esm form.
    if (name == "weather")
    {
        uint32_t baseId = 0;
        if (args.empty() || !ParseHex(args[0], baseId))
        {
            spdlog::warn("Line {}: weather needs a hex form id", acCommand.Line);
            return true;
        }
        RequestWeatherChange request{};
        request.Id = Skyrim(baseId);
        SendMsg(request);
        spdlog::info("[script] weather {:X} sent", baseId);
        return true;
    }

    // "party leave": leaves the party it is in, as the party menu's "leave" does.
    if (name == "party" && !args.empty() && args[0] == "leave")
    {
        m_leftParty = true;
        SendMsg(PartyLeaveRequest{});
        spdlog::info("[script] leaving the party");
        return true;
    }

    // "quest <base hex> start|stage|stop <stage>": this player's quest change, as a game in a party sends it.
    // The quest is a main quest of Skyrim.esm as the server numbers mods; the server checks nothing else about it.
    if (name == "quest")
    {
        // A line it cannot read is logged and skipped like any other command's: false would run it again forever.
        uint32_t base = 0;
        float stage = 0.f;
        if (args.size() < 3 || !ParseHex(args[0], base) || !ParseFloat(args[2], stage))
        {
            spdlog::error("[script] quest needs a hex quest id, start|stage|stop and a stage number, e.g. 'quest 3372B stage 10'");
            return true;
        }

        RequestQuestUpdate request{};
        request.Id = GameId(0, base);
        request.Stage = static_cast<uint16_t>(stage);
        request.ClientQuestType = 1;
        if (args[1] == "start")
            request.Status = RequestQuestUpdate::Started;
        else if (args[1] == "stage")
            request.Status = RequestQuestUpdate::StageUpdate;
        else if (args[1] == "stop")
            request.Status = RequestQuestUpdate::Stopped;
        else
        {
            spdlog::error("[script] quest: '{}' is not start, stage or stop", args[1]);
            return true;
        }

        SendMsg(request);
        spdlog::info("[script] quest {:X}: {} {}", base, args[1], request.Stage);
        return true;
    }

    // "scenedone <scene hex> <action>": a package action of a Skyrim.esm scene is complete in this bot's game, as the game that runs its NPC says it.
    if (name == "scenedone")
    {
        uint32_t scene = 0;
        if (args.size() < 2 || !ParseHex(args[0], scene))
        {
            spdlog::error("[script] scenedone needs a hex scene id and an action's index, e.g. 'scenedone 2726E 1'");
            return true;
        }
        RequestSceneActionDone request{};
        request.SceneId = GameId(0, scene);
        request.ActionIndex = static_cast<uint32_t>(arg(1, 0.f));
        SendMsg(request);
        spdlog::info("[script] package action {} of scene {:X} said to be complete", request.ActionIndex, scene);
        return true;
    }

    // "war <owner> <flags> [<objective>=<flags> ...]": the civil war as a party leader's game sends it.
    // Every hold gets that owner and every objective those flags (1 shown, 2 completed, 4 failed); then each named objective its own.
    if (name == "war")
    {
        float owner = 0.f;
        float flags = 0.f;
        if (args.size() < 2 || !ParseFloat(args[0], owner) || !ParseFloat(args[1], flags))
        {
            spdlog::error("[script] war needs an owner for every hold and flags for every objective, then any <objective>=<flags>, e.g. 'war 1 0 101=3'");
            return true;
        }

        RequestWarState request{};
        request.State.Owners.fill(static_cast<uint8_t>(owner));
        request.State.Objectives.fill(static_cast<uint8_t>(flags));
        for (size_t i = 2; i < args.size(); ++i)
        {
            const size_t cEquals = args[i].find('=');
            float objective = 0.f;
            float objectiveFlags = 0.f;
            const bool cRead = cEquals != std::string::npos && ParseFloat(args[i].substr(0, cEquals), objective) && ParseFloat(args[i].substr(cEquals + 1), objectiveFlags) &&
                               objective >= 0.f;
            const auto& cObjectives = WarState::kObjectives;
            const auto cAt = std::find(cObjectives.begin(), cObjectives.end(), static_cast<uint16_t>(objective));
            if (!cRead || cAt == cObjectives.end())
            {
                spdlog::error("[script] war: '{}' is not <war objective>=<flags>", args[i]);
                continue;
            }
            request.State.Objectives[cAt - cObjectives.begin()] = static_cast<uint8_t>(objectiveFlags);
        }

        SendMsg(request);
        spdlog::info("[script] war sent (the server passes it on only from the party leader): every hold owned by {}, objectives at {} but {} named", owner, flags, args.size() - 2);
        return true;
    }

    if (name == "stay")
    {
        m_followHostCell = false;
        m_hostCellToFollow.reset();
        spdlog::info("[script] staying in this cell from here on, wherever the host goes");
        return true;
    }

    // Register an NPC owned by this bot.
    //
    // Two headless bots have nothing between them but their own two player characters, and those can never
    // change hands -- CanClaimOwnership refuses IsPlayer outright. So an ownership test has to bring its own
    // actor, and the server will make one for any reference id that is not 0:14: OnAssignCharacterRequest treats
    // everything else as an ordinary character and CreateCharacter hands it to whoever asked.
    if (name == "npc")
    {
        if (args.empty())
        {
            spdlog::error("[script] npc needs a hex form id, e.g. 'npc A2C94'");
            return true;
        }

        // "npc fights me|other|none": this bot's NPCs fight this bot's character, the other player's, or nobody.
        // A game's presence report says that of each NPC it runs; the bot starts sending them, every 2 s.
        if (args[0] == "fights")
        {
            const std::string cWho = args.size() > 1 ? args[1] : "none";
            uint32_t target = 0;
            if (cWho == "me")
                target = m_serverId;
            else if (cWho == "other")
                for (const auto& player : m_players)
                    if (player.ServerId != m_serverId)
                        target = player.ServerId;
            m_npcFightTarget = target;
            SendPresence();
            spdlog::info("[script] this bot's NPCs fight {} (server id {:X})", cWho, target);
            return true;
        }

        // "npc temp <base>" registers a temporary actor made from a base NPC, the way the game reports a creature it
        // spawned itself: a reference id in the temporary range and the base in FormId. A real client on the other
        // side then builds a new actor from that base, instead of taking over a reference that already exists in its
        // world -- "npc A2C94" is Lydia's own reference, which is fine between two bots and not in somebody's game.
        // "npc captured" registers a temporary creature of the kind last captured, under the base form id the server
        // sent for it -- the only way this bot can name a form from a plugin other than Skyrim.esm.
        const bool captured = args[0] == "captured";
        if (captured && !m_captureBase)
        {
            spdlog::error("[script] npc captured: nothing has been captured, or what was captured had no base form");
            return true;
        }
        const bool temporary = captured || args[0] == "temp";
        if (temporary && !captured && args.size() < 2)
        {
            spdlog::error("[script] npc temp needs a hex base form id, e.g. 'npc temp A91A0'");
            return true;
        }
        const uint32_t baseId = captured ? m_captureBase.BaseId : static_cast<uint32_t>(std::strtoul(args[temporary ? 1 : 0].c_str(), nullptr, 16)) & 0x00FFFFFF;
        if (baseId == 0x14)
        {
            spdlog::error("[script] npc 14 is the player and can never change hands; pick another form");
            return true;
        }

        std::random_device device;
        uint32_t cookie = device();
        while (cookie == 0 || cookie == m_cookie || m_npcCookies.count(cookie))
            cookie = device();

        AssignCharacterRequest request{};
        request.Cookie = cookie;
        // "npc <hex> dragon": registered as a dragon (CharacterComponent::IsDragon on the server).
        request.IsDragon = !args.empty() && args.back() == "dragon";
        // "npc temp <base> mount": registered as a horse one can ride (CharacterComponent::IsMount on the server).
        request.IsMount = !args.empty() && args.back() == "mount";
        // "npc temp <base> summon": registered as this player's summon, which the server removes for everyone once it is
        // let go of ("release"), as when a summon's time runs out.
        request.IsPlayerSummon = !args.empty() && args.back() == "summon";
        request.ReferenceId = temporary ? GameId(std::numeric_limits<uint32_t>::max(), 0xFF000000u | (cookie & 0x00FFFFFFu)) : GameId(m_skyrimModId, baseId);
        m_npcReference = request.ReferenceId;
        m_npcWorn.clear();
        m_npcCookies[cookie] = request.ReferenceId;
        request.FormId = captured ? m_captureBase : GameId(m_skyrimModId, baseId);
        request.CellId = m_cell;
        request.WorldSpaceId = m_worldSpace;
        request.Position = ToNet(m_position);
        request.Rotation = ToNet(glm::vec2(0.f, m_yaw));
        // "npc temp <base> dead": registered dead with no health left, as a creature killed while its game was offline.
        const bool cDead = !args.empty() && args.back() == "dead";
        request.CurrentActorData.InitialActorValues.ActorValuesList[kHealth] = cDead ? 0.f : 100.f;
        request.CurrentActorData.InitialActorValues.ActorMaxValuesList[kHealth] = 100.f;
        request.CurrentActorData.IsDead = cDead;
        if (cDead)
            m_npcDeadCookies.insert(cookie);
        // "npc <reference> pick <hex base>": what a levelled spawn point rolled on this side. The other games then
        // conform their own actor at that point to it (live-levelled, 2026-10-03: a bear's point claimed as a goat).
        // "npc <reference> base <hex base>": the base this side reports, as a real game reports the template of its pick.
        for (size_t i = 1; i + 1 < args.size(); ++i)
        {
            uint32_t hexId = 0;
            if (args[i] == "pick" && ParseHex(args[i + 1], hexId))
                request.LeveledNpcPickId = Skyrim(hexId);
            else if (args[i] == "base" && ParseHex(args[i + 1], hexId))
                request.FormId = Skyrim(hexId);
        }
        // "npc temp <base> alias <hex quest> <alias id>": made by that quest alias's "create a reference", as a real game
        // reports the intro's Headsman (QuestTwins), so a party member's own actor for that alias gives way to this one.
        for (size_t i = 1; i + 2 < args.size(); ++i)
        {
            uint32_t questId = 0;
            if (args[i] == "alias" && ParseHex(args[i + 1], questId))
            {
                request.QuestAlias.QuestId = Skyrim(questId);
                request.QuestAlias.AliasId = static_cast<uint32_t>(std::strtoul(args[i + 2].c_str(), nullptr, 10));
            }
        }
        SendMsg(request);
        m_npcPosition = m_position;

        spdlog::info("[script] asked the server to register NPC {:X}:{:X}", m_skyrimModId, baseId);
        return true;
    }

    // "npclife dead|alive [health]": an NPC this bot owns dies, or comes back to life, as its owner's game reports it.
    // The client sends the death state on its quarter-second tick and the health on its one-second value tick
    // (ActorValueService::RunDeathStateUpdates / BroadcastActorValues), so a revive goes out as "alive" and then the
    // health it got back -- there is no respawn message for an NPC; that path is only the player's beast form.
    if (name == "npclife")
    {
        if (args.empty() || (args[0] != "dead" && args[0] != "alive"))
        {
            spdlog::error("[script] npclife needs dead or alive, e.g. 'npclife alive 100'");
            return true;
        }
        KnownActor* pNpc = nullptr;
        for (auto& actor : m_actors)
            if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                pNpc = &actor;
        if (!pNpc)
        {
            spdlog::warn("[script] npclife: this bot owns no NPC");
            return true;
        }

        const bool dead = args[0] == "dead";
        SendNpcLife(*pNpc, dead, arg(1, dead ? 0.f : 100.f));
        return true;
    }

    // "npchealth <value>": only the health of an NPC this bot owns, as an owner's value tick that gets there before its death.
    if (name == "npchealth")
    {
        KnownActor* pNpc = nullptr;
        for (auto& actor : m_actors)
            if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                pNpc = &actor;
        if (!pNpc)
        {
            spdlog::warn("[script] npchealth: this bot owns no NPC");
            return true;
        }
        RequestActorValueChanges values{};
        values.Id = pNpc->ServerId;
        values.OwnershipEpoch = pNpc->OwnershipEpoch;
        values.Values[kHealth] = arg(0, 0.f);
        SendMsg(values);
        spdlog::info("[script] NPC {:X} sent at health {:.0f}", pNpc->ServerId, arg(0, 0.f));
        return true;
    }

    // "npcidle <event>": an NPC this bot owns goes into that idle, named alone as the server replays it on a copy made late.
    if (name == "npcidle")
    {
        if (args.empty())
        {
            spdlog::error("[script] npcidle needs a graph event, e.g. 'npcidle IdleTableEnterInstant'");
            return true;
        }
        const KnownActor* pNpc = nullptr;
        for (const auto& actor : m_actors)
            if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                pNpc = &actor;
        if (!pNpc)
        {
            spdlog::warn("[script] npcidle: this bot owns no NPC");
            return true;
        }
        ActionEvent idle{};
        idle.Tick = GetClock().GetCurrentTick();
        idle.ActorId = pNpc->ServerId;
        idle.EventName = args[0].c_str();
        idle.TargetEventName = args[0].c_str();
        RequestActionEvents actions{};
        actions.Actions[pNpc->ServerId].push_back(idle);
        SendMsg(actions);
        spdlog::info("[script] NPC {:X} performs '{}'", pNpc->ServerId, args[0]);
        return true;
    }

    // Hand an owned actor back, which starts the server's search for the next owner.
    // "release <server id|ref:<hex>|any> [at <x> <y> <z>]": with "at", the actor was last seen at that place in Skyrim's
    // worldspace, as a game says when it lets go of an actor it unloaded; the server then tells the other players to
    // move it there (NotifyActorTeleport).
    // "say <voice file>": an NPC this bot owns speaks that line, which the server sends to the other players in range.
    if (name == "say" && !args.empty())
    {
        for (const auto& actor : m_actors)
        {
            if (!actor.OwnedByUs || actor.IsPlayer || actor.ServerId == m_serverId)
                continue;

            DialogueRequest request{};
            request.ServerId = actor.ServerId;
            request.SoundFilename = args[0].c_str();
            SendMsg(request);
            return true;
        }
        spdlog::warn("[script] say: this bot owns no NPC to speak");
        return true;
    }

    // "waypoint <hex form>": this player sets a waypoint on that world space or cell, which the server relays to the party.
    if (name == "waypoint" && !args.empty())
    {
        uint32_t formId = 0;
        if (!ParseHex(args[0], formId))
        {
            spdlog::error("[script] waypoint needs a hex form id, e.g. 'waypoint 133C6'");
            return true;
        }

        RequestSetWaypoint request{};
        request.Position = ToNet(m_position);
        request.WorldSpaceFormID = Skyrim(formId);
        SendMsg(request);
        return true;
    }

    if (name == "release")
    {
        KnownActor* pActor = nullptr;
        if (!args.empty() && args[0].rfind("ref:", 0) == 0)
        {
            if (const KnownActor* pFound = ActorOfRef(args[0]))
                pActor = &Actor(pFound->ServerId);
        }
        else if (!args.empty() && args[0] != "any")
        {
            const uint32_t wanted = static_cast<uint32_t>(std::strtoul(args[0].c_str(), nullptr, 16));
            for (auto& actor : m_actors)
                if (actor.ServerId == wanted)
                    pActor = &actor;
        }
        else
        {
            // Our own character is never a candidate: relinquishing it would be refused, and it is not what a
            // churn test is about.
            for (auto& actor : m_actors)
                if (actor.OwnedByUs && !actor.IsPlayer && actor.ServerId != m_serverId)
                    pActor = &actor;
        }

        if (!pActor || !pActor->OwnedByUs)
        {
            spdlog::warn("[script] release: nothing owned to hand back");
            return true;
        }

        RequestOwnershipTransfer request{};
        request.ServerId = pActor->ServerId;
        // Echoed back exactly. OnOwnershipTransferRequest drops a release whose epoch does not match the
        // server's, and drops it silently.
        request.OwnershipEpoch = pActor->OwnershipEpoch;
        request.Reason = OwnershipReleaseReason::Relinquish;
        float x = 0.f, y = 0.f, z = 0.f;
        if (args.size() > 4 && args[1] == "at" && ParseFloat(args[2], x) && ParseFloat(args[3], y) && ParseFloat(args[4], z))
        {
            // Tamriel, Skyrim.esm's exterior worldspace.
            request.WorldSpaceId = GameId{m_skyrimModId, 0x3C};
            request.Position.x = x;
            request.Position.y = y;
            request.Position.z = z;
            spdlog::info("[script] actor {:X} handed back as last seen at ({:.0f}, {:.0f}, {:.0f}) in Tamriel", pActor->ServerId, x, y, z);
        }
        SendMsg(request);

        pActor->OwnedByUs = false;
        pActor->LastChange = Clock::now();
        spdlog::info("[script] handed actor {:X} back at epoch {}", pActor->ServerId, pActor->OwnershipEpoch);
        Record(Collect::Ownership, fmt::format("released {:X} epoch {}", pActor->ServerId, pActor->OwnershipEpoch));
        return true;
    }

    // Zero the per-character spawn counters, so a later `spawns` check counts only what arrived after this point.
    //
    // Needed because a bot is sent each character several times while it joins, so any absolute threshold is
    // already satisfied before the part of the script under test begins. The first cellwalk pair asserted
    // `spawns other >= 2` and passed against a server with the fix deliberately removed: the seven spawns it
    // counted had all arrived during the join, twenty seconds before the walk it was supposed to be measuring.
    if (name == "reset")
    {
        if (args.empty() || args[0] != "spawns")
        {
            spdlog::error("[script] reset needs 'spawns'");
            return true;
        }

        for (auto& player : m_players)
            player.Spawns = 0;

        spdlog::info("[script] spawn counters zeroed; later counts are of what arrives from here");
        return true;
    }

    if (name == "trade")
        return RunTradeCommand(args);

    if (name == "disconnect")
    {
        spdlog::info("[script] disconnecting on purpose");
        m_phase = Phase::Detached;
        Close();
        return true;
    }

    // "loginagain": the login once more on the same connection, which no real game sends; the server must ignore it.
    if (name == "loginagain")
    {
        SendAuthentication();
        spdlog::info("[script] second login sent on the same connection");
        return true;
    }

    if (name == "reconnect")
    {
        if (m_phase == Phase::Detached)
        {
            ++m_reconnects;
            spdlog::info("[script] reconnecting (number {})", m_reconnects);
            m_phase = Phase::Idle;
            m_connectAt = now;
        }
        return true;
    }

    if (name == "collect")
    {
        uint32_t mask = 0;
        for (const auto& kind : args)
        {
            if (kind == "all") mask = static_cast<uint32_t>(Collect::All);
            else if (kind == "none") mask = 0;
            else if (kind == "health") mask |= static_cast<uint32_t>(Collect::Health);
            else if (kind == "death") mask |= static_cast<uint32_t>(Collect::Death);
            else if (kind == "ownership") mask |= static_cast<uint32_t>(Collect::Ownership);
            else if (kind == "spawn") mask |= static_cast<uint32_t>(Collect::Spawn);
            else if (kind == "equipment") mask |= static_cast<uint32_t>(Collect::Equipment);
            else if (kind == "party") mask |= static_cast<uint32_t>(Collect::Party);
            else if (kind == "movement") mask |= static_cast<uint32_t>(Collect::Movement);
            else spdlog::warn("Line {}: unknown collect kind '{}'", acCommand.Line, kind);
        }
        m_collect = mask;
        spdlog::info("[script] collecting: {}", Join(args));
        return true;
    }

    if (name == "record")
    {
        const bool on = !args.empty() && args[0] != "off";
        if (on)
        {
            m_recording = true;
            m_recordName = args.empty() ? "unnamed" : Join(args);
            m_recordStart = now;
            m_events.clear();
            m_suppressed = 0;
            spdlog::info("[script] recording '{}'", m_recordName);
        }
        else
        {
            m_recording = false;
            spdlog::info("[script] recording stopped: {} events kept, {} suppressed", m_events.size(), m_suppressed);
        }
        return true;
    }

    if (name == "waitfor" || name == "expect")
    {
        // waitfor blocks until it holds or the timeout runs out; expect checks once, now.
        std::vector<std::string> condition(args.begin(), args.end());
        float timeout = 10.f;
        if (name == "waitfor" && condition.size() > 1)
        {
            float parsed = 0.f;
            if (ParseFloat(condition.back(), parsed))
            {
                timeout = parsed;
                condition.pop_back();
            }
        }

        std::string why;
        const std::optional<bool> held = Evaluate(condition, why);
        if (!held.has_value())
        {
            m_failures.push_back(fmt::format("line {}: cannot read condition '{}'", acCommand.Line, Join(condition)));
            spdlog::error("[script] line {}: cannot read condition '{}'", acCommand.Line, Join(condition));
            return true;
        }

        if (*held)
        {
            ++m_checksPassed;
            spdlog::info("[script] ok: {} ({})", Join(condition), why);
            Record(Collect::All, fmt::format("PASS {} ({})", Join(condition), why));
            return true;
        }

        if (name == "expect" || Seconds(now - m_commandStart) >= timeout)
        {
            const auto text = fmt::format("line {}: {} -- {}", acCommand.Line, Join(condition), why);
            m_failures.push_back(text);
            spdlog::error("[script] FAILED {}", text);
            Record(Collect::All, fmt::format("FAIL {}", text));
            return true;
        }

        return false; // keep waiting
    }

    if (name == "report")
    {
        WriteReport(args.empty() ? "bot-report.txt" : args[0]);
        return true;
    }

    if (name == "stop")
    {
        spdlog::info("[script] stop");
        m_phase = Phase::Stopped;
        Close();
        return true;
    }

    spdlog::warn("Line {}: unknown command '{}'", acCommand.Line, name);
    return true;
}

void Bot::Record(const Collect aKind, const std::string& acText) noexcept
{
    if (!m_recording)
        return;

    if ((m_collect & static_cast<uint32_t>(aKind)) == 0)
    {
        ++m_suppressed;
        return;
    }

    const double at = std::chrono::duration<double>(Clock::now() - m_recordStart).count();
    m_events.push_back(fmt::format("[{:8.3f}] {}", at, acText));
}

KnownActor* Bot::FindActor(const uint32_t aServerId) noexcept
{
    for (auto& actor : m_actors)
    {
        if (actor.ServerId == aServerId)
            return &actor;
    }
    return nullptr;
}

KnownActor& Bot::Actor(const uint32_t aServerId) noexcept
{
    for (auto& actor : m_actors)
    {
        if (actor.ServerId == aServerId)
            return actor;
    }

    m_actors.push_back(KnownActor{aServerId});
    return m_actors.back();
}

std::optional<bool> Bot::Evaluate(const std::vector<std::string>& acArgs, std::string& aOutWhy) const noexcept
{
    if (acArgs.empty())
        return std::nullopt;

    // "not <condition>": every condition can be waited on for going away as well as for arriving. Without it a
    // script can say "the sword appeared" but never "the sword was put away", which is half a test.
    if (acArgs[0] == "not")
    {
        if (acArgs.size() < 2)
            return std::nullopt;
        const std::vector<std::string> rest(acArgs.begin() + 1, acArgs.end());
        const std::optional<bool> held = Evaluate(rest, aOutWhy);
        if (!held.has_value())
            return std::nullopt;
        aOutWhy = fmt::format("not: {}", aOutWhy);
        return !*held;
    }

    const std::string& what = acArgs[0];

    if (what.starts_with("trade"))
        return EvaluateTrade(acArgs, aOutWhy);

    auto findActor = [this](const uint32_t aServerId) -> const KnownActor*
    {
        for (const auto& actor : m_actors)
        {
            if (actor.ServerId == aServerId)
                return &actor;
        }
        return nullptr;
    };

    auto parseId = [&](const size_t aIndex, uint32_t& aOut)
    {
        if (aIndex >= acArgs.size())
            return false;
        // "me" is this bot's own character, which is what most checks are actually about.
        if (acArgs[aIndex] == "me")
        {
            aOut = m_hasCharacter ? m_serverId : kNoId;
            return true;
        }

        // "ref:<hex>" is the actor the server sent for that placed reference, so that a script can name one of the other
        // game's own NPCs: "dead ref:45A63" is the Mistwatch bandit the game killed (2026-10-03, live-sender).
        if (acArgs[aIndex].rfind("ref:", 0) == 0)
        {
            const KnownActor* pActor = ActorOfRef(acArgs[aIndex]);
            aOut = pActor ? pActor->ServerId : kNoId;
            return true;
        }

        // "base:<hex>" is the newest NPC copy of that base, one the game made (DO place) and this bot only sees.
        if (acArgs[aIndex].starts_with("base:"))
        {
            aOut = TargetId(acArgs[aIndex]);
            return true;
        }

        // "mynpc" is the NPC this bot registered last, whichever game runs it now.
        if (acArgs[aIndex] == "mynpc")
        {
            aOut = m_lastNpcId;
            return true;
        }

        // "npc" is the first NPC this bot holds a copy of or owns. Like "other", a script cannot know its id.
        if (acArgs[aIndex] == "npc")
        {
            aOut = kNoId;
            for (const auto& actor : m_actors)
                if (!actor.IsPlayer && actor.ServerId != m_serverId)
                {
                    aOut = actor.ServerId;
                    break;
                }
            return true;
        }

        // "other" is the first other player this bot can see. A script cannot know the other side's server id in
        // advance, and without this no test can assert that anything actually crossed between two clients --
        // which is where the interesting bugs live.
        if (acArgs[aIndex] == "other")
        {
            for (const auto& player : m_players)
            {
                if (player.ServerId != m_serverId)
                {
                    aOut = player.ServerId;
                    return true;
                }
            }
            // Nobody else is here *yet*. That is a condition which is false right now, not a condition this
            // cannot read, and waitfor has to be able to tell those apart: a malformed condition should fail at
            // once, an unsatisfied one should be waited on.
            aOut = kNoId;
            static std::chrono::steady_clock::time_point s_lastWhoLog{};
            const auto now = Clock::now();
            if (now - s_lastWhoLog >= std::chrono::seconds(5))
            {
                s_lastWhoLog = now;
                std::string held;
                for (const auto& player : m_players)
                    held += fmt::format(" [{:X} p{}]", player.ServerId, player.PlayerId);
                spdlog::info("'other' resolves to nobody: our id {:X}, {} players held{}", m_serverId, m_players.size(), held.empty() ? std::string(" (none)") : held);
            }
            return true;
        }

        // A literal id. Anything that is not a number at all is a malformed condition and fails at once; a number
        // that happens to be zero is a real id and is not.
        const char* pStart = acArgs[aIndex].c_str();
        char* pEnd = nullptr;
        const unsigned long parsed = std::strtoul(pStart, &pEnd, 16);
        if (pEnd == pStart)
            return false;
        aOut = static_cast<uint32_t>(parsed);
        return true;
    };

    if (what == "players")
    {
        // players <op> <n>: how many other players this bot can see.
        if (acArgs.size() < 3)
            return std::nullopt;
        float wanted = 0.f;
        if (!ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const auto count = static_cast<float>(m_players.size());
        aOutWhy = fmt::format("{} players known", m_players.size());
        const std::string& op = acArgs[1];
        if (op == "==") return count == wanted;
        if (op == ">=") return count >= wanted;
        if (op == "<=") return count <= wanted;
        if (op == ">") return count > wanted;
        if (op == "<") return count < wanted;
        return std::nullopt;
    }

    if (what == "health")
    {
        // health <serverId hex> <op> <value>
        uint32_t id = 0;
        if (!parseId(1, id) || acArgs.size() < 4)
            return std::nullopt;
        float wanted = 0.f;
        if (!ParseFloat(acArgs[3], wanted))
            return std::nullopt;
        const KnownActor* pActor = id != kNoId ? findActor(id) : nullptr;
        if (!pActor || !pActor->HealthKnown)
        {
            aOutWhy = id != kNoId ? fmt::format("no health seen for {:X} yet", id) : std::string("nobody else is here yet");
            return false;
        }
        aOutWhy = fmt::format("{:X} health is {:.1f}", id, pActor->Health);
        const std::string& op = acArgs[2];
        if (op == "==") return pActor->Health == wanted;
        if (op == ">=") return pActor->Health >= wanted;
        if (op == "<=") return pActor->Health <= wanted;
        if (op == ">") return pActor->Health > wanted;
        if (op == "<") return pActor->Health < wanted;
        return std::nullopt;
    }

    if (what == "dead" || what == "alive")
    {
        uint32_t id = 0;
        if (!parseId(1, id))
            return std::nullopt;
        const KnownActor* pActor = id != kNoId ? findActor(id) : nullptr;
        if (!pActor)
        {
            aOutWhy = id != kNoId ? fmt::format("nothing known about {:X}", id) : std::string("nobody else is here yet");
            return false;
        }
        aOutWhy = fmt::format("{:X} dead={}", id, pActor->Dead);
        return what == "dead" ? pActor->Dead : !pActor->Dead;
    }

    if (what == "known")
    {
        uint32_t id = 0;
        if (!parseId(1, id))
            return std::nullopt;
        // "Known" means there is a character copy, not merely that the server mentioned somebody. Spawns now record
        // one, so this no longer needs to fall back to the player list -- and it must not: that fallback let "known
        // other" pass immediately after a reconnect, before the character had been sent, so the checks that followed
        // read an empty world and the script never waited for the copy it was about to test.
        const bool seen = id != kNoId && findActor(id) != nullptr;
        if (!seen && id != kNoId)
        {
            static std::chrono::steady_clock::time_point s_lastKnownLog{};
            const auto now = Clock::now();
            if (now - s_lastKnownLog >= std::chrono::seconds(3))
            {
                s_lastKnownLog = now;
                std::string held;
                for (const auto& actor : m_actors)
                    held += fmt::format(" {:X}", actor.ServerId);
                spdlog::info("'known {:X}' is false; copies held:{}", id, held.empty() ? std::string(" (none)") : held);
            }
        }
        aOutWhy = seen ? fmt::format("{:X} is known", id) : (id != kNoId ? fmt::format("{:X} never arrived", id) : std::string("nobody else is here yet"));
        return seen;
    }

    if (what == "equipped")
    {
        // equipped <who> <baseId hex>: is that actor holding that item, as far as this bot has been told.
        uint32_t id = 0;
        if (!parseId(1, id) || acArgs.size() < 3)
            return std::nullopt;

        const char* pStart = acArgs[2].c_str();
        char* pEnd = nullptr;
        const uint32_t wanted = static_cast<uint32_t>(std::strtoul(pStart, &pEnd, 16));
        if (pEnd == pStart)
            return std::nullopt;

        const KnownActor* pActor = id != kNoId ? findActor(id) : nullptr;
        if (!pActor)
        {
            aOutWhy = id != kNoId ? fmt::format("nothing known about {:X}", id) : std::string("nobody else is here yet");
            return false;
        }

        const bool holding = std::find(pActor->Equipped.begin(), pActor->Equipped.end(), wanted) != pActor->Equipped.end();
        std::string held;
        for (const uint32_t item : pActor->Equipped)
            held += fmt::format("{}{:X}", held.empty() ? "" : " ", item);
        aOutWhy = fmt::format("{:X} holds [{}]", id, held.empty() ? std::string("nothing") : held);
        return holding;
    }

    if (what == "samecell")
    {
        // samecell <who>: that player has announced the interior this bot stands in. "known" cannot say it: going
        // indoors does not take the outdoor copies away from a bot the way unloading the cell does in the game, so a
        // copy known outside still reads as known inside (dropmove pair, 2026-09-30).
        uint32_t id = 0;
        if (!parseId(1, id))
            return std::nullopt;
        const auto player = std::find_if(m_players.begin(), m_players.end(), [id](const KnownPlayer& acPlayer) { return acPlayer.ServerId == id; });
        const bool same = id != kNoId && player != m_players.end() && m_cell != GameId{} && player->CellId == m_cell;
        aOutWhy = player == m_players.end() ? std::string("nobody else is here yet")
                                            : fmt::format("{:X} announced cell {:X}, this bot is in {:X}", id, player->CellId.BaseId, m_cell.BaseId);
        return same;
    }

    if (what == "nearby")
    {
        // nearby <who>: that player is outdoors in this bot's worldspace, within one grid square of this bot's own.
        // An exterior cell id carries no coordinates, so the square is the player's latest position.
        // That position counts only when it was sent from the cell the player announced last: one from before a trip away does not.
        uint32_t id = 0;
        if (!parseId(1, id))
            return std::nullopt;
        const auto player = std::find_if(m_players.begin(), m_players.end(), [id](const KnownPlayer& acPlayer) { return acPlayer.ServerId == id; });
        if (id == kNoId || player == m_players.end())
        {
            aOutWhy = "nobody else is here yet";
            return false;
        }

        const auto mine = GridCellCoords::CalculateGridCellCoords(m_position.x, m_position.y);
        const auto theirs = GridCellCoords::CalculateGridCellCoords(player->Position.x, player->Position.y);
        const bool outdoorsHere = m_worldSpace != GameId{} && player->WorldSpaceId == m_worldSpace && player->MovedInWorldSpace == m_worldSpace;
        const bool fresh = player->MovedInCell != GameId{} && player->MovedInCell == player->CellId;
        const bool close = std::abs(theirs.X - mine.X) <= 1 && std::abs(theirs.Y - mine.Y) <= 1;
        aOutWhy = fmt::format("{:X} announced cell {:X} of worldspace {:X}, last moved in cell {:X} at grid ({}, {}); this bot is at grid ({}, {}) of {:X}", id,
                              player->CellId.BaseId, player->WorldSpaceId.BaseId, player->MovedInCell.BaseId, theirs.X, theirs.Y, mine.X, mine.Y, m_worldSpace.BaseId);
        return outdoorsHere && fresh && close;
    }

    if (what == "movedfrommark")
    {
        // movedfrommark <who> <op> <units>: how far the actor's reported position is from where "markpos" noted it.
        uint32_t id = 0;
        float wanted = 0.f;
        if (!parseId(1, id) || acArgs.size() < 4 || !ParseFloat(acArgs[3], wanted))
            return std::nullopt;
        const KnownActor* pActor = id != kNoId ? findActor(id) : nullptr;
        const auto cMark = m_positionMarks.find(id);
        if (!pActor || cMark == m_positionMarks.end())
        {
            aOutWhy = pActor ? fmt::format("{:X} was never marked", id) : std::string("no such actor known");
            return false;
        }
        const float cMoved = glm::distance(pActor->Position, cMark->second);
        aOutWhy = fmt::format("{:X} moved {:.0f} units from its mark ({:.0f}, {:.0f}, {:.0f}), now reported at ({:.0f}, {:.0f}, {:.0f})", id, cMoved, cMark->second.x, cMark->second.y,
                              cMark->second.z, pActor->Position.x, pActor->Position.y, pActor->Position.z);
        const std::string& op = acArgs[2];
        if (op == ">=") return cMoved >= wanted;
        if (op == "<=") return cMoved <= wanted;
        if (op == ">") return cMoved > wanted;
        if (op == "<") return cMoved < wanted;
        return std::nullopt;
    }

    if (what == "bonesago")
    {
        // bonesago <who> <op> <ms>: how long ago the server last sent the actor's bones.
        // bonesago <who> never: the actor is known and its bones never came.
        uint32_t id = 0;
        float wanted = 0.f;
        const bool cNever = acArgs.size() == 3 && acArgs[2] == "never";
        if (!parseId(1, id) || (!cNever && (acArgs.size() < 4 || !ParseFloat(acArgs[3], wanted))))
            return std::nullopt;
        const KnownActor* pActor = id != kNoId ? findActor(id) : nullptr;
        if (cNever && pActor && pActor->BonesAt == Clock::time_point{})
            return true;
        if (!pActor || pActor->BonesAt == Clock::time_point{})
        {
            aOutWhy = pActor ? fmt::format("{:X}: no bones ever came", id) : std::string("no such actor known");
            return false;
        }
        const float cAgo = static_cast<float>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - pActor->BonesAt).count());
        aOutWhy = fmt::format("{:X}: bones last came {:.0f} ms ago", id, cAgo);
        if (cNever)
            return false;
        const std::string& op = acArgs[2];
        if (op == ">=") return cAgo >= wanted;
        if (op == "<=") return cAgo <= wanted;
        if (op == ">") return cAgo > wanted;
        if (op == "<") return cAgo < wanted;
        return std::nullopt;
    }

    if (what == "mydrop")
    {
        // mydrop: the server has sent this bot's own drop back.
        aOutWhy = m_drops.count(m_ownDrop) ? fmt::format("item {} is this bot's drop", m_ownDrop) : fmt::format("{} item(s) known, none of them this bot's", m_drops.size());
        return m_drops.count(m_ownDrop) != 0;
    }

    if (what == "refenabled")
    {
        // refenabled <hex> on|off|none: the latest switch of that reference the leader's game relayed here, or none ever.
        uint32_t refId = 0;
        if (acArgs.size() < 3 || !ParseHex(acArgs[1], refId) || (acArgs[2] != "on" && acArgs[2] != "off" && acArgs[2] != "none"))
            return std::nullopt;
        const auto cFound = m_refEnabled.find(refId & 0x00FFFFFF);
        aOutWhy = cFound == m_refEnabled.end() ? fmt::format("no switch of {:X} relayed here", refId) : fmt::format("{:X} last relayed {}", refId, cFound->second ? "on" : "off");
        if (acArgs[2] == "none")
            return cFound == m_refEnabled.end();
        return cFound != m_refEnabled.end() && cFound->second == (acArgs[2] == "on");
    }

    if (what == "activations")
    {
        // activations <op> <n>: every activation relayed to this bot, whoever did it.
        float wanted = 0.f;
        if (acArgs.size() < 3 || !ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const float value = static_cast<float>(m_activations);
        aOutWhy = fmt::format("{} activation(s) relayed here", m_activations);
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "activationsback")
    {
        // activationsback <op> <n>: activations relayed to this bot in its own name -- its own, sent back by a game
        // that replayed them on this bot's copy.
        float wanted = 0.f;
        if (acArgs.size() < 3 || !ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const float value = static_cast<float>(m_activationsBack);
        aOutWhy = fmt::format("{} activation(s) came back in this bot's name", m_activationsBack);
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "objectmoves")
    {
        // objectmoves [<hex>] <op> <n>: world-object moves the server relayed to this bot. With a Skyrim.esm form id, only
        // that object's: without it, anything rolling near the player can stand in for the object a script moved.
        uint32_t objectId = 0;
        const bool cOneObject = acArgs.size() >= 4 && ParseHex(acArgs[1], objectId);
        const size_t cOp = cOneObject ? 2 : 1;
        float wanted = 0.f;
        if (acArgs.size() < cOp + 2 || !ParseFloat(acArgs[cOp + 1], wanted))
            return std::nullopt;
        const auto cMoves = m_objectMovesOf.find(objectId);
        const uint32_t cCount = !cOneObject ? m_objectMoves : cMoves != m_objectMovesOf.end() ? cMoves->second : 0;
        const float value = static_cast<float>(cCount);
        aOutWhy = cOneObject ? fmt::format("{} move(s) of {:X} relayed", cCount, objectId) : fmt::format("{} world-object move(s) relayed", cCount);
        const std::string& op = acArgs[cOp];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "whereabouts")
    {
        // whereabouts <op> <n>: the server's every-two-seconds list of where players are, counted when it names another.
        float wanted = 0.f;
        if (acArgs.size() < 3 || !ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const float value = static_cast<float>(m_whereabouts);
        aOutWhy = fmt::format("{} whereabouts naming another player", m_whereabouts);
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "downstate")
    {
        // downstate me|other down|revived|respawned|fallen|none: the last downed state the server sent for that player.
        if (acArgs.size() < 3)
            return std::nullopt;
        const uint32_t cPlayerId = acArgs[1] == "me" ? m_playerId : OtherPlayerIdOrLast();
        const auto cState = m_downStates.find(cPlayerId);
        const std::string cNow = cState != m_downStates.end() ? cState->second : "none";
        aOutWhy = fmt::format("player {} is {}", cPlayerId, cNow);
        return cNow == acArgs[2];
    }

    if (what == "respawnpoint")
    {
        // respawnpoint me|other none|<x> <y>: where the server last said that player respawns (died or fallen), within 50 units.
        if (acArgs.size() < 3)
            return std::nullopt;
        const uint32_t cPlayerId = acArgs[1] == "me" ? m_playerId : OtherPlayerIdOrLast();
        const auto cPoint = m_respawnPoints.find(cPlayerId);
        if (cPoint == m_respawnPoints.end())
        {
            aOutWhy = fmt::format("no respawn told for player {}", cPlayerId);
            return false;
        }
        if (!cPoint->second)
        {
            aOutWhy = fmt::format("player {} respawns at the game's own spot", cPlayerId);
            return acArgs[2] == "none";
        }
        aOutWhy = fmt::format("player {} respawns at ({:.0f}, {:.0f}, {:.0f})", cPlayerId, cPoint->second->x, cPoint->second->y, cPoint->second->z);
        float wantedX = 0.f;
        float wantedY = 0.f;
        if (acArgs[2] == "none" || acArgs.size() < 4 || !ParseFloat(acArgs[2], wantedX) || !ParseFloat(acArgs[3], wantedY))
            return false;
        return std::abs(cPoint->second->x - wantedX) <= 50.f && std::abs(cPoint->second->y - wantedY) <= 50.f;
    }

    if (what == "questupdates")
    {
        // questupdates <quest base hex> <op> <n>: how many of that quest's updates the server relayed to this bot.
        uint32_t base = 0;
        float wanted = 0.f;
        if (acArgs.size() < 4 || !ParseHex(acArgs[1], base) || !ParseFloat(acArgs[3], wanted))
            return std::nullopt;
        const auto cFound = m_questUpdates.find(base);
        const int cCount = cFound != m_questUpdates.end() ? cFound->second : 0;
        const float value = static_cast<float>(cCount);
        aOutWhy = fmt::format("{} update(s) of quest {:X} relayed to this bot", cCount, base);
        const std::string& op = acArgs[2];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "downcount")
    {
        // downcount me|other <state> <op> <n>: how many times the server sent that downed state for that player (down, revived, respawned, fallen, died, up, left, held, letgo).
        float wanted = 0.f;
        if (acArgs.size() < 5 || !ParseFloat(acArgs[4], wanted))
            return std::nullopt;
        const uint32_t cPlayerId = acArgs[1] == "me" ? m_playerId : OtherPlayerIdOrLast();
        const auto cCounts = m_downCounts.find(cPlayerId);
        const auto cCount = cCounts != m_downCounts.end() && cCounts->second.count(acArgs[2]) ? cCounts->second.at(acArgs[2]) : 0;
        const float value = static_cast<float>(cCount);
        aOutWhy = fmt::format("player {} was told '{}' {} time(s)", cPlayerId, acArgs[2], cCount);
        const std::string& op = acArgs[3];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "addtarget")
    {
        // addtarget <spell hex> <effect hex> <n> <factor>: the n-th caster's perk factor another game sent for that effect of that spell, within 1 %.
        uint32_t spell = 0;
        uint32_t effect = 0;
        float wanted = 0.f;
        if (acArgs.size() < 5 || !ParseHex(acArgs[1], spell) || !ParseHex(acArgs[2], effect) || !ParseFloat(acArgs[4], wanted))
            return std::nullopt;
        const size_t cIndex = std::strtoul(acArgs[3].c_str(), nullptr, 10);
        const auto cSpell = m_addTargets.find(spell);
        const std::vector<float>* pFactors = nullptr;
        if (cSpell != m_addTargets.end())
            if (const auto cEffect = cSpell->second.find(effect); cEffect != cSpell->second.end())
                pFactors = &cEffect->second;
        if (!pFactors || cIndex == 0 || cIndex > pFactors->size())
        {
            aOutWhy = fmt::format("{} factor(s) received for effect {:X} of spell {:X}", pFactors ? pFactors->size() : 0, effect, spell);
            return false;
        }
        const float cValue = (*pFactors)[cIndex - 1];
        aOutWhy = fmt::format("caster's perks {:.2f}", cValue);
        return std::abs(cValue - wanted) <= std::abs(wanted) * 0.01f;
    }

    if (what == "refused")
    {
        // refused <reason>|none: why the server last refused a revive this bot asked for (toofar, late, party, place, notdown, reviverdown, self).
        if (acArgs.size() < 2)
            return std::nullopt;
        aOutWhy = fmt::format("last refusal: {}", m_lastRefusal);
        return m_lastRefusal == acArgs[1];
    }

    if (what == "voices")
    {
        // voices <op> <n>: pieces of other players' voices the server relayed to this bot (NotifyVoiceData).
        float wanted = 0.f;
        if (acArgs.size() < 3 || !ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const float value = static_cast<float>(m_voicesHeard);
        aOutWhy = fmt::format("{} voice piece(s) relayed from {} player(s)", m_voicesHeard, m_voicesHeardFrom.size());
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "carries")
    {
        // carries <hex base id> <op> <n>: how many of that item the server said another player carries, when it last sent their character.
        uint32_t baseId = 0;
        float wanted = 0.f;
        if (acArgs.size() < 4 || !ParseHex(acArgs[1], baseId) || !ParseFloat(acArgs[3], wanted))
            return std::nullopt;
        const KnownPlayer* pHost = Host();
        if (!pHost)
        {
            aOutWhy = "nobody else is here yet";
            return false;
        }
        int32_t count = 0;
        for (const auto& entry : pHost->InventoryContent.Entries)
            if (entry.BaseId == Skyrim(baseId))
                count += entry.Count;
        const float value = static_cast<float>(count);
        aOutWhy = fmt::format("the server has them carrying {} of item {:X}", count, baseId);
        const std::string& op = acArgs[2];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "invchanges")
    {
        // invchanges <hex base id> <op> <n>: changes of that item the server passed on for other players' characters.
        uint32_t baseId = 0;
        float wanted = 0.f;
        if (acArgs.size() < 4 || !ParseHex(acArgs[1], baseId) || !ParseFloat(acArgs[3], wanted))
            return std::nullopt;
        const auto cFound = m_inventoryChanges.find(baseId);
        const int cCount = cFound != m_inventoryChanges.end() ? cFound->second : 0;
        const float value = static_cast<float>(cCount);
        aOutWhy = fmt::format("{} change(s) of item {:X} passed on", cCount, baseId);
        const std::string& op = acArgs[2];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "clashes")
    {
        // clashes <op> <n>: clashes the server relayed to this bot (NotifyClash).
        float wanted = 0.f;
        if (acArgs.size() < 3 || !ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const float value = static_cast<float>(m_clashes);
        aOutWhy = fmt::format("{} clash(es) relayed", m_clashes);
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "dropmoves" || what == "dropmoved")
    {
        // dropmoves <op> <n>: moves the server relayed to this bot.
        // dropmoved <op> <n>: how far this bot's drop (or else the first known item) now lies from where this bot first heard of it.
        if (acArgs.size() < 3)
            return std::nullopt;
        float wanted = 0.f;
        if (!ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        float moved = -1.f;
        if (!m_drops.empty())
        {
            const uint32_t id = DropToHandle();
            if (m_dropPlaces.count(id) && m_dropFirstPlaces.count(id))
                moved = glm::distance(m_dropPlaces.at(id), m_dropFirstPlaces.at(id));
        }
        const float value = what == "dropmoves" ? static_cast<float>(m_dropMoves) : moved;
        aOutWhy = fmt::format("{} move(s) relayed; first item lies {} from where it was first heard of", m_dropMoves,
                              moved < 0.f ? std::string("(no item)") : fmt::format("{:.0f} units", moved));
        if (what == "dropmoved" && moved < 0.f)
            return false;
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "brewedpotions" || what == "brewedpoisons")
    {
        // brewedpotions <op> <n>: known dropped items that are potions brewed in their dropper's game.
        // brewedpoisons <op> <n>: known dropped items coated with a poison brewed in their dropper's game.
        if (acArgs.size() < 3)
            return std::nullopt;
        float wanted = 0.f;
        if (!ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const bool cPoisons = what == "brewedpoisons";
        const auto cBrewed = std::count_if(m_drops.begin(), m_drops.end(),
                                           [cPoisons](const auto& acDrop) { return !(cPoisons ? acDrop.second.BrewedPoison : acDrop.second.BrewedPotion).IsEmpty(); });
        const float value = static_cast<float>(cBrewed);
        aOutWhy = fmt::format("{} of the {} dropped item(s) known carry a {} brewed in their dropper's game", cBrewed, m_drops.size(), cPoisons ? "poison" : "potion");
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "drops" || what == "dropremovals")
    {
        // drops <op> <n>: items lying in the world as the server has told this bot.
        // dropremovals <op> <n>: how many of them somebody else picked up.
        if (acArgs.size() < 3)
            return std::nullopt;
        float wanted = 0.f;
        if (!ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const float value = what == "drops" ? static_cast<float>(m_drops.size()) : static_cast<float>(m_dropRemovals);
        aOutWhy = fmt::format("{} dropped item(s) known, {} picked up by others", m_drops.size(), m_dropRemovals);
        const std::string& op = acArgs[1];
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "ownedby")
    {
        // ownedby <who> me|other: whether that actor is this bot's now, as the server last said.
        // "owned" counts every actor, and a bot that accepts hand-overs is given all the actors a player leaves behind.
        uint32_t id = 0;
        if (acArgs.size() < 3 || !parseId(1, id) || (acArgs[2] != "me" && acArgs[2] != "other"))
            return std::nullopt;
        const KnownActor* pActor = id != kNoId ? findActor(id) : nullptr;
        if (!pActor)
        {
            aOutWhy = id != kNoId ? fmt::format("nothing known about {:X}", id) : std::string("no such actor known");
            return false;
        }
        aOutWhy = fmt::format("{:X} is {}this bot's, epoch {}", id, pActor->OwnedByUs ? "" : "not ", pActor->OwnershipEpoch);
        return pActor->OwnedByUs == (acArgs[2] == "me");
    }

    if (what == "owned")
    {
        // owned <op> <n>: how many actors this bot owns that are not its own character.
        //
        // Exactly the number a churn test watches: it should be 1 on the side holding the actor and 0 on the
        // other, and every hand-over should move it. Two bots reading 1 at once means the server handed the same
        // actor to both; both reading 0 means a hand-over went nowhere and the actor is ownerless.
        if (acArgs.size() < 3)
            return std::nullopt;
        float wanted = 0.f;
        if (!ParseFloat(acArgs[2], wanted))
            return std::nullopt;

        uint32_t count = 0;
        std::string held;
        for (const auto& actor : m_actors)
        {
            if (!actor.OwnedByUs || actor.IsPlayer || actor.ServerId == m_serverId)
                continue;
            ++count;
            held += fmt::format("{}{:X}@{}", held.empty() ? "" : " ", actor.ServerId, actor.OwnershipEpoch);
        }

        aOutWhy = fmt::format("{} actor(s) owned [{}]", count, held.empty() ? std::string("none") : held);
        const std::string& op = acArgs[1];
        const auto value = static_cast<float>(count);
        if (op == "==") return value == wanted;
        if (op == ">=") return value >= wanted;
        if (op == "<=") return value <= wanted;
        if (op == ">") return value > wanted;
        if (op == "<") return value < wanted;
        return std::nullopt;
    }

    if (what == "spawns")
    {
        // spawns <who> <op> <n>: how many times the server has sent us that character.
        //
        // The server re-sends a character to put a copy right that is stale or missing, so this counts repairs.
        // It is the only way a test can see a repair that *should* have happened and did not: a copy that was
        // never sent again is indistinguishable from one that is simply still correct, right up until the moment
        // the player it belongs to turns out to be invisible.
        if (acArgs.size() < 4)
            return std::nullopt;

        uint32_t id = kNoId;
        if (!parseId(1, id))
            return std::nullopt;

        float wanted = 0.f;
        if (!ParseFloat(acArgs[3], wanted))
            return std::nullopt;

        const KnownPlayer* pPlayer = nullptr;
        for (const auto& player : m_players)
        {
            if (player.ServerId == id)
            {
                pPlayer = &player;
                break;
            }
        }

        const auto count = pPlayer ? static_cast<float>(pPlayer->Spawns) : 0.f;
        aOutWhy = pPlayer ? fmt::format("{:X} has been sent to us {} time(s)", id, pPlayer->Spawns)
                          : std::string("nobody else is here yet");

        const std::string& op = acArgs[2];
        if (op == "==") return count == wanted;
        if (op == ">=") return count >= wanted;
        if (op == "<=") return count <= wanted;
        if (op == ">") return count > wanted;
        if (op == "<") return count < wanted;
        return std::nullopt;
    }

    // "timeskipsagreed <op> <n>": how many shared time skips everyone agreed on since this bot joined.
    if (what == "timeskipsagreed" && acArgs.size() > 2)
    {
        float wanted = 0.f;
        if (!ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        aOutWhy = fmt::format("{} time skip(s) agreed", m_timeSkipsAgreed);
        return BotParse::Compare(acArgs[1], static_cast<float>(m_timeSkipsAgreed), wanted);
    }

    if (what == "actors")
    {
        // actors <op> <n>: how many character copies this bot is holding, its own included. A join-and-leave loop
        // should always come back to the same number; a number that climbs is a removal that missed one.
        if (acArgs.size() < 3)
            return std::nullopt;
        float wanted = 0.f;
        if (!ParseFloat(acArgs[2], wanted))
            return std::nullopt;
        const auto count = static_cast<float>(m_actors.size());
        aOutWhy = fmt::format("{} character copies held", m_actors.size());
        const std::string& op = acArgs[1];
        if (op == "==") return count == wanted;
        if (op == ">=") return count >= wanted;
        if (op == "<=") return count <= wanted;
        if (op == ">") return count > wanted;
        if (op == "<") return count < wanted;
        return std::nullopt;
    }

    if (what == "connected")
    {
        const bool inWorld = m_phase == Phase::InWorld;
        aOutWhy = inWorld ? "in world" : "not in world";
        return inWorld;
    }

    return std::nullopt;
}

void Bot::WriteReport(const std::string& acPath) const noexcept
{
    std::ofstream out(acPath, std::ios::trunc);
    if (!out)
    {
        spdlog::error("[script] could not write the report to {}", acPath);
        return;
    }

    out << "Skyrim Together VR bot report\n";
    out << "run: " << (m_recordName.empty() ? "unnamed" : m_recordName) << "\n";
    out << "server: " << m_options.Server << " (" << m_serverVersion << ")\n";
    out << "checks passed: " << m_checksPassed << ", failed: " << m_failures.size() << "\n";
    out << "verdict: " << (m_failures.empty() ? "PASS" : "FAIL") << "\n\n";

    if (!m_failures.empty())
    {
        out << "failures\n";
        for (const auto& failure : m_failures)
            out << "  " << failure << "\n";
        out << "\n";
    }

    out << "events kept: " << m_events.size() << ", suppressed by the collect filter: " << m_suppressed << "\n";
    for (const auto& event : m_events)
        out << event << "\n";

    out << "\nactors seen\n";
    for (const auto& actor : m_actors)
    {
        out << fmt::format("  {:X}{}{} health {}{} \n", actor.ServerId, actor.IsPlayer ? " (player)" : "",
                           actor.Name.empty() ? "" : " " + actor.Name,
                           actor.HealthKnown ? fmt::format("{:.1f}", actor.Health) : std::string("unknown"),
                           actor.Dead ? ", dead" : "");
    }

    spdlog::info("[script] report written to {} ({})", acPath, m_failures.empty() ? "PASS" : "FAIL");
}

bool Bot::MoveTowards(const glm::vec3& acTarget, const float aSpeed, const float aDt) noexcept
{
    const auto gridBefore = GridCellCoords::CalculateGridCellCoords(m_position.x, m_position.y);

    glm::vec3 delta = acTarget - m_position;
    delta.z = 0.f;
    const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y);
    bool arrived = false;

    if (distance <= 1.f)
        arrived = true;
    else
    {
        const float step = aSpeed * aDt;
        if (step >= distance)
        {
            m_position.x = acTarget.x;
            m_position.y = acTarget.y;
            arrived = true;
        }
        else
        {
            m_position += delta / distance * step;
        }
        m_yaw = std::atan2(delta.x, delta.y); // Skyrim's z rotation: 0 faces +Y, clockwise positive
        if (m_yaw < 0.f)
            m_yaw += 2.f * kPi;
    }

    // Ground height is unknown to a headless player; stay at the host's height.
    if (const KnownPlayer* pHost = Host())
        m_position.z = pHost->Position.z;

    const auto gridAfter = GridCellCoords::CalculateGridCellCoords(m_position.x, m_position.y);
    // Indoors there are no grid squares to report.
    if (gridAfter != gridBefore && !IsIndoors())
        SendCellEntry();

    return arrived;
}

const KnownPlayer* Bot::Host() const noexcept
{
    // The host connected first, so the lowest player id is the best guess.
    const KnownPlayer* pBest = nullptr;
    for (const auto& player : m_players)
        if (!pBest || player.PlayerId < pBest->PlayerId)
            pBest = &player;
    return pBest;
}

uint32_t Bot::OtherPlayerId() const noexcept
{
    for (const auto& player : m_players)
        if (player.PlayerId != m_playerId)
            return player.PlayerId;
    return 0;
}

uint32_t Bot::OtherPlayerIdOrLast() const noexcept
{
    if (const uint32_t cOther = OtherPlayerId())
        m_lastOtherPlayerId = cOther;
    return m_lastOtherPlayerId;
}

uint32_t Bot::TargetId(const std::string& acWho) const noexcept
{
    if (acWho == "other")
    {
        for (const auto& player : m_players)
            if (player.ServerId != m_serverId)
                return player.ServerId;
        return kNoId;
    }
    if (acWho.starts_with("base:"))
    {
        const uint32_t cBase = static_cast<uint32_t>(std::strtoul(acWho.c_str() + 5, nullptr, 16));
        uint32_t found = kNoId;
        for (const auto& actor : m_actors)
            if (!actor.IsPlayer && !actor.OwnedByUs && actor.Base.BaseId == cBase)
                found = actor.ServerId;
        return found;
    }
    char* pEnd = nullptr;
    const unsigned long cId = std::strtoul(acWho.c_str(), &pEnd, 16);
    return pEnd != acWho.c_str() ? static_cast<uint32_t>(cId) : kNoId;
}

/**
 * Find the bones of the newest captured update that has some.
 *
 * @return Its pose, or null when nothing captured holds bones.
 */
const VRPose* Bot::LastCapturedBones() const noexcept
{
    const auto cLast = std::find_if(m_capture.rbegin(), m_capture.rend(), [](const CapturedUpdate& acCaptured) {
        return acCaptured.HasUpdate && acCaptured.Update.UpdatedVRPose.HasData && !acCaptured.Update.UpdatedVRPose.NoBones;
    });
    return cLast == m_capture.rend() ? nullptr : &cLast->Update.UpdatedVRPose;
}

const KnownActor* Bot::ActorOfRef(const std::string& acWord) const noexcept
{
    if (acWord.rfind("ref:", 0) != 0)
        return nullptr;
    const uint32_t cWanted = static_cast<uint32_t>(std::strtoul(acWord.c_str() + 4, nullptr, 16)) & 0x00FFFFFF;
    const KnownActor* pFound = nullptr;
    for (const auto& actor : m_actors)
        if (actor.Ref != GameId{} && (actor.Ref.BaseId & 0x00FFFFFF) == cWanted)
            pFound = &actor;
    return pFound;
}

KnownPlayer* Bot::FindPlayerCharacter(const uint32_t aServerId) noexcept
{
    for (auto& player : m_players)
        if (player.ServerId == aServerId)
            return &player;
    return nullptr;
}

std::optional<glm::vec2> Bot::GuessStart() const noexcept
{
    if (m_options.HostLog.empty())
        return std::nullopt;

    std::ifstream file(m_options.HostLog);
    if (!file)
    {
        spdlog::warn("Could not read the host log '{}'", m_options.HostLog);
        return std::nullopt;
    }

    // "standing in (5, -2) at (22516, -7587)" from Grid change lines, "player at (20509, -6091)" from InterpDiag.
    static const std::regex gridLine(R"(standing in \(-?\d+, -?\d+\) at \((-?\d+), (-?\d+)\))");
    static const std::regex playerLine(R"(player at \((-?\d+), (-?\d+)\))");

    std::optional<glm::vec2> last;
    std::string line;
    std::smatch match;
    while (std::getline(file, line))
    {
        if (std::regex_search(line, match, gridLine) || std::regex_search(line, match, playerLine))
            last = glm::vec2(std::stof(match[1].str()), std::stof(match[2].str()));
    }

    if (last)
        spdlog::info("Host last seen at ({:.0f}, {:.0f}) according to '{}'", last->x, last->y, m_options.HostLog);
    else
        spdlog::warn("No position line found in '{}'", m_options.HostLog);
    return last;
}
