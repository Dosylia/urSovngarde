#include <Services/ReviveService.h>

#include <World.h>
#include <Components.h>
#include <Utils.h>

#include <Events/UpdateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/PartyLeftEvent.h>

#include <Messages/ReviveRequest.h>
#include <Messages/NotifyDownedState.h>

#include <Services/DownedText.h>
#include <Services/PartyService.h>
#include <Services/TransportService.h>
#include <NetImmerse/NiGlm.h>
#include <Helpers/PlayerView.h>

#include <Actor.h>
#include <PlayerCharacter.h>

#ifdef SKYRIMVR
#include <Games/Skyrim/VR/VRBodySync.h>
#include <Games/Skyrim/VR/VRHaptics.h>
#endif

namespace
{
// How long a hand has to stay on the downed player.
constexpr auto cHoldTime = std::chrono::seconds(4);
// The middle of a body kneeling in bleedout, above where it stands, and how close a hand must come to it.
constexpr float cBodyCentreHeight = 50.f;
constexpr float cTouchUnits = 50.f;
// Flat Skyrim has no hands to hold out: standing this close counts.
constexpr float cStandByUnits = 100.f;
// A hold already started ends only this much further out, so a hand trembling at the edge does not restart the hold over and over.
constexpr float cLetGoMargin = 20.f;
// The first line saying where a downed member lies waits until the "is down" message has been read, and then comes again this often.
constexpr auto cFirstWhereLine = std::chrono::seconds(5);
constexpr auto cWhereLineEvery = std::chrono::seconds(15);

// Why the server refused, as the reviver reads it.
const char* RefusalText(const ReviveRefusal aRefusal) noexcept
{
    switch (aRefusal)
    {
    case ReviveRefusal::kNone: break;
    case ReviveRefusal::kSelf: return "you cannot revive yourself";
    case ReviveRefusal::kTargetNotDown: return "they are not down";
    case ReviveRefusal::kTargetOutOfTime: return "it is too late";
    case ReviveRefusal::kReviverDown: return "you are down yourself";
    case ReviveRefusal::kNotSameParty: return "they are not in your party";
    case ReviveRefusal::kNotSamePlace: return "they are somewhere else";
    case ReviveRefusal::kTooFar: return "you are too far from them";
    }
    return "the server said no";
}

/**
 * Work out where a body lies from this player, along the way the player looks.
 * Measured from the character's feet, as the body's own place is.
 *
 * @param apBody The body, or null when it is not loaded here.
 * @return Where it lies, or nothing when it is not loaded here.
 */
std::optional<DownedText::Offset> OffsetTo(const Actor* apBody) noexcept
{
    glm::vec3 eyes{}, forward{}, right{};
    if (!apBody || !PlayerView::GetEyePose(eyes, forward, right))
        return std::nullopt;

    // Level directions, taken from the right one, which stays level when the player looks up or down.
    const glm::vec2 cRight = glm::normalize(glm::vec2(right));
    // In the game's frame, ahead is the right direction turned a quarter to the left.
    const glm::vec2 cAhead(-cRight.y, cRight.x);
    const glm::vec3 cToBody = ToGlm(apBody->position) - ToGlm(PlayerCharacter::Get()->position);
    return DownedText::Offset{glm::dot(glm::vec2(cToBody), cAhead), glm::dot(glm::vec2(cToBody), cRight), cToBody.z};
}
} // namespace

ReviveService::ReviveService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&ReviveService::OnUpdate>(this))
    , m_disconnectedConnection(aDispatcher.sink<DisconnectedEvent>().connect<&ReviveService::OnDisconnected>(this))
    , m_partyLeftConnection(aDispatcher.sink<PartyLeftEvent>().connect<&ReviveService::OnPartyLeft>(this))
    , m_downedStateConnection(aDispatcher.sink<NotifyDownedState>().connect<&ReviveService::OnNotifyDownedState>(this))
{
}

void ReviveService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (!m_revivedChecks.empty())
        LogRevivedCopies(cNow);

    if (m_downed.empty())
        return;

    // Ten times a second: the hold is seconds long, and each check is also one haptic tick.
    if (cNow < m_nextCheck)
        return;
    m_nextCheck = cNow + std::chrono::milliseconds(100);

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead() || pPlayer->actorState.IsBleedingOut())
    {
        StopHolding();
        return;
    }

    ShowWhereDowned(cNow);

    uint32_t touched = 0;
    int hand = -1;
    float touchedDistance = 0.f;
    for (const DownedMember& cMember : m_downed)
    {
        const uint32_t cPlayerId = cMember.PlayerId;
        float distance = -1.f;
        const int cHand = TouchingHand(Utils::FindPlayerActor(m_world, cPlayerId), cPlayerId == m_holdTarget, distance);
        if (cPlayerId == m_holdTarget)
            m_holdDistance = distance;
        if (cHand >= 0 && !touched)
        {
            touched = cPlayerId;
            hand = cHand;
            touchedDistance = distance;
        }
    }

    if (touched != m_holdTarget)
    {
        StopHolding();
        if (touched)
        {
            m_holdTarget = touched;
            m_holdSince = cNow;
            spdlog::info("Revive: holding a hand on player {} '{}', {:.0f} units from its body", touched, NameOf(touched).c_str(), touchedDistance);
            Utils::ShowModHudMessage(String("reviving ") + NameOf(touched) + ", keep your hand on them");
            // The downed player learns someone is on it.
            ReviveRequest held{};
            held.TargetPlayerId = touched;
            held.HoldStage = ReviveRequest::kHoldStart;
            m_transport.Send(held);
        }
        return;
    }

    if (!m_holdTarget || m_asked)
        return;

    const float cProgress = std::chrono::duration<float>(cNow - m_holdSince) / std::chrono::duration<float>(cHoldTime);
#ifdef SKYRIMVR
    // A tick on the touching hand, stronger as the revive comes closer.
    VRHaptics::Pulse(hand == 1, static_cast<uint16_t>(500.f + std::min(cProgress, 1.f) * 3499.f));
#endif
    if (cProgress < 1.f)
        return;

    ReviveRequest request{};
    request.TargetPlayerId = m_holdTarget;
    m_transport.Send(request);
    m_asked = true;
    spdlog::info("Revive: held a hand on player {} '{}' long enough; asking to revive them", m_holdTarget, NameOf(m_holdTarget).c_str());
}

void ReviveService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_downed.clear();
    m_revivedChecks.clear();
    StopHolding();
}

// Out of the party, its downed members are nobody this player can revive; on joining one, the server tells who is down in it.
void ReviveService::OnPartyLeft(const PartyLeftEvent&) noexcept
{
    m_downed.clear();
    StopHolding();
}

void ReviveService::OnNotifyDownedState(const NotifyDownedState& acMessage) noexcept
{
    if (acMessage.PlayerId == m_transport.GetLocalPlayerId())
        return;

    const String who = NameOf(acMessage.PlayerId);

    // This player's revive was refused: still down, so the hold starts over, and a hand still on them asks again.
    if (acMessage.Change == NotifyDownedState::kReviveRefused)
    {
        if (acMessage.ReviverId != m_transport.GetLocalPlayerId())
            return;
        spdlog::info("Revive: the server refused the revive of player {} '{}': {}", acMessage.PlayerId, who.c_str(), RefusalText(acMessage.Refusal));
        Utils::ShowModHudMessage(String("cannot revive ") + who + ", " + RefusalText(acMessage.Refusal));
        if (m_holdTarget == acMessage.PlayerId)
        {
            m_holdSince = std::chrono::steady_clock::now();
            m_asked = false;
        }
        return;
    }
    std::erase_if(m_downed, [&acMessage](const DownedMember& acMember) { return acMember.PlayerId == acMessage.PlayerId; });
    if (m_holdTarget == acMessage.PlayerId)
        StopHolding();

    switch (acMessage.Change)
    {
    case NotifyDownedState::kDown:
        m_downed.push_back({acMessage.PlayerId, std::chrono::steady_clock::now() + std::chrono::seconds(acMessage.SecondsLeft)});
        m_nextWhereLine = std::chrono::steady_clock::now() + cFirstWhereLine;
        spdlog::info("Revive: player {} '{}' is down; {} s to revive them", acMessage.PlayerId, who.c_str(), acMessage.SecondsLeft);
#ifdef SKYRIMVR
        Utils::ShowModHudMessage(who + " is down; hold a hand on them to revive them");
#else
        Utils::ShowModHudMessage(who + " is down; stand by them to revive them");
#endif
        break;
    case NotifyDownedState::kRevived:
        spdlog::info("Revive: player {} '{}' was revived by player {}", acMessage.PlayerId, who.c_str(), acMessage.ReviverId);
        if (acMessage.ReviverId == m_transport.GetLocalPlayerId())
            Utils::ShowModHudMessage(String("you revived ") + who);
        else
            Utils::ShowModHudMessage(NameOf(acMessage.ReviverId) + " revived " + who);
        m_revivedChecks.push_back({acMessage.PlayerId, std::chrono::steady_clock::now() + std::chrono::seconds(5)});
        break;
    case NotifyDownedState::kRespawned: spdlog::info("Revive: player {} '{}' respawned", acMessage.PlayerId, who.c_str()); break;
    case NotifyDownedState::kDied:
        spdlog::info("Revive: player {} '{}' was not revived in time", acMessage.PlayerId, who.c_str());
        Utils::ShowModHudMessage(who + " was not revived in time");
        break;
    case NotifyDownedState::kStoodUp: spdlog::info("Revive: player {} '{}' is up again without a revive", acMessage.PlayerId, who.c_str()); break;
    case NotifyDownedState::kLeft:
        spdlog::info("Revive: player {} '{}' left the party or the server while down; nobody here can revive them", acMessage.PlayerId, who.c_str());
        Utils::ShowModHudMessage(who + " left while down");
        break;
    case NotifyDownedState::kPartyFallen:
    case NotifyDownedState::kReviveRefused:
    case NotifyDownedState::kReviveHeld:
    case NotifyDownedState::kReviveLetGo: break;
    }
}

int ReviveService::TouchingHand(Actor* apCopy, const bool aHeld, float& aDistance) const noexcept
{
    aDistance = -1.f;
    if (!apCopy || !apCopy->GetNiNode())
        return -1;
    const float cMargin = aHeld ? cLetGoMargin : 0.f;

    const NiPoint3 cAt = apCopy->position;
#ifdef SKYRIMVR
    const glm::vec3 cBodyCentre(cAt.x, cAt.y, cAt.z + cBodyCentreHeight);
    int nearest = -1;
    for (uint8_t side = 0; side < 2; ++side)
    {
        glm::vec3 hand{};
        if (!VRBodySync::LocalHandPosition(side, hand))
            continue;
        const float cDistance = glm::distance(hand, cBodyCentre);
        if (aDistance < 0.f || cDistance < aDistance)
        {
            aDistance = cDistance;
            nearest = side;
        }
    }
    return aDistance >= 0.f && aDistance <= cTouchUnits + cMargin ? nearest : -1;
#else
    const NiPoint3 cPlayerAt = PlayerCharacter::Get()->position;
    aDistance = glm::distance(glm::vec3(cAt.x, cAt.y, cAt.z), glm::vec3(cPlayerAt.x, cPlayerAt.y, cPlayerAt.z));
    return aDistance <= cStandByUnits + cMargin ? 1 : -1;
#endif
}

String ReviveService::NameOf(const uint32_t aPlayerId) const noexcept
{
    return m_world.GetPartyService().GetPlayerName(aPlayerId, "A party member");
}

/**
 * Tell this player, every few seconds, where each downed party member lies and how long is left to revive them.
 * The one this player has a hand on is left out: its revive message already says it.
 *
 * @param aNow The current time.
 */
void ReviveService::ShowWhereDowned(const std::chrono::steady_clock::time_point aNow) noexcept
{
    if (aNow < m_nextWhereLine)
        return;
    m_nextWhereLine = aNow + cWhereLineEvery;

    for (const DownedMember& cMember : m_downed)
    {
        if (cMember.PlayerId == m_holdTarget)
            continue;
        const int64_t cSecondsLeft = std::max<int64_t>(0, std::chrono::ceil<std::chrono::seconds>(cMember.Until - aNow).count());
        const auto cToBody = OffsetTo(Utils::FindPlayerActor(m_world, cMember.PlayerId));
        const std::string cLine = DownedText::WhereLine(NameOf(cMember.PlayerId).c_str(), cToBody, static_cast<uint32_t>(cSecondsLeft));
        spdlog::info("Revive: {}", cLine);
        Utils::ShowModHudMessage(String(cLine.c_str()));
    }
}

// TEMPORARY: whether a revived party member's copy is up again here, for a copy seen still lying down after a revive.
// The head's height above the copy's root says whether it stands (about 105) or lies (under 30).
void ReviveService::LogRevivedCopies(const std::chrono::steady_clock::time_point aNow) noexcept
{
    for (auto it = m_revivedChecks.begin(); it != m_revivedChecks.end();)
    {
        if (aNow < it->second)
        {
            ++it;
            continue;
        }
        const uint32_t cPlayerId = it->first;
        it = m_revivedChecks.erase(it);
        Actor* pCopy = Utils::FindPlayerActor(m_world, cPlayerId);
        if (!pCopy)
        {
            spdlog::info("Revive: player {} '{}' 5 s after the revive: no copy of them here", cPlayerId, NameOf(cPlayerId).c_str());
            continue;
        }
#ifdef SKYRIMVR
        const std::string cBody = VRBodySync::DescribeBody(pCopy);
#else
        const std::string cBody = "body not described on this build";
#endif
        spdlog::info("Revive: player {} '{}' 5 s after the revive, copy {:X} here: bleedout {}, dead {}; {}", cPlayerId, NameOf(cPlayerId).c_str(), pCopy->formID,
                     pCopy->actorState.IsBleedingOut(), pCopy->IsDead(), cBody);
    }
}

void ReviveService::StopHolding() noexcept
{
    if (m_holdTarget && !m_asked)
    {
        spdlog::info("Revive: hand taken off player {} '{}' before the revive, {:.0f} units from its body", m_holdTarget, NameOf(m_holdTarget).c_str(), m_holdDistance);
        ReviveRequest letGo{};
        letGo.TargetPlayerId = m_holdTarget;
        letGo.HoldStage = ReviveRequest::kHoldStop;
        m_transport.Send(letGo);
    }
    m_holdTarget = 0;
    m_asked = false;
}
