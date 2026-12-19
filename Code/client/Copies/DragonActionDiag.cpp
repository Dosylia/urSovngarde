#include <TiltedOnlinePCH.h>

#include <Copies/DragonActionDiag.h>

#include <Actor.h>

#include <mutex>

namespace
{
std::mutex s_lock;
// The last line of each dragon, by form id: a dragon asks for the same roar many times a second.
TiltedPhoques::Map<uint32_t, std::string> s_lastLine;
} // namespace

namespace DragonActionDiag
{
/**
 * Log a dragon's action, once while the same one repeats; any other actor's is left out.
 *
 * @param apActor The actor.
 * @param acpEvent The action's graph event.
 * @param apTarget What the action is aimed at; null for nothing.
 * @param acpTargetEvent The event for the target's graph.
 * @param aReplayed Whether its owner's game performed it and it is replayed on the copy here.
 * @param aTaken Whether the game carried it out here.
 */
void Note(Actor* apActor, const char* acpEvent, const TESObjectREFR* apTarget, const char* acpTargetEvent, const bool aReplayed, const bool aTaken) noexcept
{
    if (!apActor || !acpEvent || !*acpEvent || !apActor->IsDragon())
        return;

    std::string line = fmt::format("{:X} {} '{}' ({}), target {:X}, its event '{}'", apActor->formID, aReplayed ? "replayed" : "performed", acpEvent, aTaken ? "taken" : "refused",
                                   apTarget ? apTarget->formID : 0, acpTargetEvent ? acpTargetEvent : "");
    std::scoped_lock _{s_lock};
    std::string& lastLine = s_lastLine[apActor->formID];
    if (lastLine == line)
        return;
    spdlog::info("DragonActionDiag: {}", line);
    lastLine = std::move(line);
}
} // namespace DragonActionDiag
