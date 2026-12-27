#include <TiltedOnlinePCH.h>

#include <Copies/HeldElsewhere.h>
#include <Copies/BoneBlend.h>
#include <Games/ActorExtension.h>
#include <Games/Skyrim/VR/VRBodySync.h>

#include <Actor.h>

#include <unordered_map>

namespace
{
using Clock = std::chrono::steady_clock;

// The holder's game sends about 30 times a second, and for a second after the hand lets go.
constexpr auto kGoneAfter = 500ms;
constexpr Clock::duration kUsualStep = 33ms;
constexpr Clock::duration kLongestStep = 150ms;

struct Hold
{
    uint32_t ServerId{};
    // What was drawn when the newest bones came, and those: the drawing goes from one to the other in the time between two sends.
    VRPose Drawn{};
    VRPose Newest{};
    uint64_t Tick{};
    Clock::time_point Since{};
    Clock::time_point CameAt{};
    Clock::duration Step = kUsualStep;
};

std::unordered_map<uint32_t, Hold> s_holds;

/**
 * Check whether another player's hand may bend an NPC here: alive, not down, and not in this player's own hand.
 *
 * @param apActor The NPC.
 * @return True when its bones may be written.
 */
bool CanBeBent(Actor* apActor) noexcept
{
    const auto& state = apActor->actorState;
    return apActor->formID != 0x14 && !state.IsDeadOrDying() && !state.IsBleedingOut() && !state.IsInKnockRagdoll() &&
           !VRBodySync::WasHeldByThisPlayerWithin(apActor->formID, VRBodySync::cHeldPoseAfter);
}

/**
 * Work out a held NPC's pose at a moment, on the way from what was drawn when the newest bones came to those.
 *
 * @param acHold The hold.
 * @param aNow The moment.
 * @return The pose, with nothing but bones in it.
 */
VRPose PoseAt(const Hold& acHold, const Clock::time_point aNow) noexcept
{
    const float cPart = std::clamp(std::chrono::duration<float>(aNow - acHold.CameAt) / std::chrono::duration<float>(acHold.Step), 0.f, 1.f);
    VRPose pose{};
    pose.HasData = true;
    BlendBones(acHold.Drawn, acHold.Newest, cPart, pose);
    return pose;
}
} // namespace

void HeldElsewhere::NoteBones(Actor* apActor, const uint32_t aServerId, const uint64_t aTick, const VRPose& acPose) noexcept
{
    if (!apActor || !acPose.HasData || acPose.NoBones || acPose.HasRootPosition || !CanBeBent(apActor))
        return;

    const auto cNow = Clock::now();
    const auto [it, cIsNew] = s_holds.try_emplace(apActor->formID);
    Hold& hold = it->second;
    if (cIsNew)
    {
        hold.ServerId = aServerId;
        hold.Since = cNow;
        spdlog::info("HeldActor: NPC {:X} (server id {:X}), which this game runs, is in another player's hand; showing what the hand does to it", apActor->formID, aServerId);
    }
    else
    {
        if (aTick <= hold.Tick)
            return;
        hold.Drawn = PoseAt(hold, cNow);
        hold.Step = std::clamp<Clock::duration>(cNow - hold.CameAt, 1ms, kLongestStep);
    }

    hold.Newest = VRPose{};
    hold.Newest.HasLegs = acPose.HasLegs;
    hold.Newest.Bones = acPose.Bones;
    if (cIsNew)
        hold.Drawn = hold.Newest;
    hold.Tick = aTick;
    hold.CameAt = cNow;
}

void HeldElsewhere::ShowHolds() noexcept
{
    const auto cNow = Clock::now();
    for (auto it = s_holds.begin(); it != s_holds.end();)
    {
        const uint32_t cFormId = it->first;
        const Hold& hold = it->second;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        const bool cRunElsewhere = pActor && pActor->GetExtension()->IsRemote();
        if (pActor && !cRunElsewhere && cNow - hold.CameAt < kGoneAfter && CanBeBent(pActor))
        {
            VRBodySync::SetRemotePose(pActor, PoseAt(hold, cNow), static_cast<double>(hold.Tick));
            ++it;
            continue;
        }

        // Once another game runs it, its pose comes with that game's reports and is not cleared here.
        if (!cRunElsewhere)
            VRBodySync::ClearRemotePose(cFormId);
        spdlog::info("HeldActor: NPC {:X} (server id {:X}) is no longer shown in another player's hand, after {} ms", cFormId, hold.ServerId,
                     std::chrono::duration_cast<std::chrono::milliseconds>(cNow - hold.Since).count());
        it = s_holds.erase(it);
    }
}
