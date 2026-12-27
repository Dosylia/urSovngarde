#include <TiltedOnlinePCH.h>

#include <Copies/NpcHitDiag.h>

#include <Components.h>
#include <Forms/TESNPC.h>
#include <PlayerCharacter.h>
#include <Services/TransportService.h>
#include <World.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace NpcHitDiag
{
namespace
{
// Only copies this near the player could reach it with a bite, a blade or a spell aimed at it.
constexpr float kNear = 500.f;
constexpr std::chrono::seconds kWindow{10};
// A window lists at most this many actors; a fight has a few.
constexpr size_t kMaxListed = 12;

struct Attacks
{
    uint32_t Taken = 0;
    uint32_t Refused = 0;
};

struct Hits
{
    uint32_t Count = 0;
    float Damage = 0.f;
};

std::mutex s_lock;
std::chrono::steady_clock::time_point s_since{};
std::map<uint32_t, Attacks> s_attacks;
std::map<uint32_t, Hits> s_hits;

// Whom an NPC this game runs fights.
struct Fight
{
    std::optional<uint32_t> PlayerId; // the player it fights; none for an NPC or nobody
    uint32_t TargetFormId = 0;        // its target here; 0 for nobody
};

// How often the fights of this game's NPCs are looked at: a switch shows within this.
constexpr std::chrono::milliseconds kFightLook{250};
// Each NPC this game runs, as the last look found it fighting; only the world's update reads and writes these.
std::unordered_map<uint32_t, Fight> s_fights;
std::chrono::steady_clock::time_point s_nextFightLook{};

/**
 * Tell whether a replayed graph event is an attack: a swing, a bite, a bash, or a spell's release.
 *
 * @param acpEvent The event name.
 * @return True for an attack.
 */
bool IsAttackEvent(const char* acpEvent) noexcept
{
    if (!acpEvent)
        return false;
    const std::string cName = acpEvent;
    std::string lower(cName.size(), '\0');
    std::transform(cName.begin(), cName.end(), lower.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower.rfind("attack", 0) == 0 || lower.rfind("bash", 0) == 0 || lower.find("spellrelease") != std::string::npos;
}

/**
 * Start a window at the first thing counted in it. Under s_lock.
 */
void StartWindow() noexcept
{
    if (s_attacks.empty() && s_hits.empty())
        s_since = std::chrono::steady_clock::now();
}

/**
 * Find which player an actor is.
 *
 * @param aWorld The world, for this player's id and the other players' copies.
 * @param apActor The actor; null for nobody.
 * @return Its player id; none for an NPC or nobody.
 */
std::optional<uint32_t> PlayerIdOf(World& aWorld, const Actor* apActor) noexcept
{
    if (!apActor)
        return std::nullopt;
    if (apActor == PlayerCharacter::Get())
        return aWorld.GetTransport().GetLocalPlayerId();
    auto view = aWorld.view<FormIdComponent, PlayerComponent>();
    for (const auto cEntity : view)
    {
        if (view.get<FormIdComponent>(cEntity).Id == apActor->formID)
            return view.get<PlayerComponent>(cEntity).Id;
    }
    return std::nullopt;
}

/**
 * Describe whom an NPC fights, for the log.
 *
 * @param aWorld The world, for this player's id.
 * @param acFight The fight.
 * @return "player N (this player)", "player N", "NPC X" or "nobody".
 */
std::string FightText(World& aWorld, const Fight& acFight)
{
    if (acFight.PlayerId)
        return fmt::format("player {}{}", *acFight.PlayerId, *acFight.PlayerId == aWorld.GetTransport().GetLocalPlayerId() ? " (this player)" : "");
    if (acFight.TargetFormId)
        return fmt::format("NPC {:X}", acFight.TargetFormId);
    return "nobody";
}
} // namespace

void NoteReplay(const uint32_t aCopyFormId, const char* acpEvent, const float aDistance, const bool aTaken) noexcept
{
    if (!(aDistance <= kNear) || !IsAttackEvent(acpEvent))
        return;
    std::scoped_lock _{s_lock};
    StartWindow();
    if (s_attacks.size() >= kMaxListed && !s_attacks.contains(aCopyFormId))
        return;
    Attacks& attacks = s_attacks[aCopyFormId];
    ++(aTaken ? attacks.Taken : attacks.Refused);
}

void NoteHitOnPlayer(const uint32_t aAttackerFormId, const float aDamage) noexcept
{
    std::scoped_lock _{s_lock};
    StartWindow();
    if (s_hits.size() >= kMaxListed && !s_hits.contains(aAttackerFormId))
        return;
    Hits& hits = s_hits[aAttackerFormId];
    ++hits.Count;
    hits.Damage += aDamage;
}

void NoteTargets(World& aWorld) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_nextFightLook)
        return;
    s_nextFightLook = cNow + kFightLook;

    // Rebuilt at each look, so NPCs that died or left this game drop out.
    std::unordered_map<uint32_t, Fight> fights;
    auto view = aWorld.view<FormIdComponent, LocalComponent>();
    for (const auto cEntity : view)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
        if (!pActor || pActor == PlayerCharacter::Get() || pActor->IsDead())
            continue;

        const Actor* pTarget = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        const Fight cFight{PlayerIdOf(aWorld, pTarget), pTarget ? pTarget->formID : 0};
        fights[pActor->formID] = cFight;

        // Only a fight with a player begun, ended or moved to another player is told; NPCs among themselves are left out.
        const auto cBefore = s_fights.find(pActor->formID);
        const Fight cFought = cBefore != s_fights.end() ? cBefore->second : Fight{};
        if (cFight.PlayerId == cFought.PlayerId)
            continue;

        const auto* pBase = Cast<TESNPC>(pActor->baseForm);
        const std::string cDistance =
            pTarget ? fmt::format(", {:.0f} units away", glm::distance(glm::vec3(pActor->position), glm::vec3(pTarget->position))) : std::string{};
        spdlog::info("NpcHitDiag: {:X} ({}) now fights {}{}, before {}", pActor->formID, pBase ? pBase->fullName.value.AsAscii() : "?", FightText(aWorld, cFight), cDistance,
                     cBefore != s_fights.end() ? FightText(aWorld, cFought) : "not run here");
    }
    s_fights = std::move(fights);
}

void Report() noexcept
{
    std::scoped_lock _{s_lock};
    if (s_attacks.empty() && s_hits.empty())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - s_since < kWindow)
        return;

    std::string attacks;
    for (const auto& [formId, count] : s_attacks)
        attacks += fmt::format("{}{:X} {} taken, {} refused", attacks.empty() ? "" : "; ", formId, count.Taken, count.Refused);
    std::string hits;
    for (const auto& [formId, count] : s_hits)
        hits += fmt::format("{}{:X} {} for {:.0f}", hits.empty() ? "" : "; ", formId, count.Count, count.Damage);
    spdlog::info("NpcHitDiag: in {} ms, attacks NPC copies replayed within {:.0f} units of this player: {}; NPC hits on this player: {}",
                 std::chrono::duration_cast<std::chrono::milliseconds>(cNow - s_since).count(), kNear, attacks.empty() ? "none" : attacks, hits.empty() ? "none" : hits);
    s_attacks.clear();
    s_hits.clear();
}
} // namespace NpcHitDiag
