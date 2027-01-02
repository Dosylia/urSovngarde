#include <TiltedOnlinePCH.h>

#include <Copies/ReportedValue.h>

#include <Actor.h>
#include <BSAnimationGraphManager.h>
#include <Components.h>
#include <Games/ActorExtension.h>
#include <Structs/AnimationGraphDescriptorManager.h>

#include <map>

namespace
{
//! Where each value is in the reports of each graph, by the graph's descriptor and the value's name; none when that graph's reports do not have it.
std::map<std::pair<size_t, std::string>, std::optional<size_t>> s_slots;

/**
 * Find the place of a graph's value in the reports of that graph.
 *
 * @param apManager The graph's manager, locked.
 * @param acDescriptor What the reports of that graph hold.
 * @param acpName The value's name.
 * @return Its place among the reported booleans; nothing when they do not have it.
 */
std::optional<size_t> FindSlot(BSAnimationGraphManager* apManager, const AnimationGraphDescriptor& acDescriptor, const char* acpName) noexcept
{
    for (const auto& [cNumber, cpName] : apManager->VariableNamesByNumber(-1))
    {
        if (!cpName || _stricmp(cpName, acpName) != 0)
            continue;
        const auto& cTable = acDescriptor.BooleanLookUpTable;
        // Past the original graph's values, a behaviour mod's own follow, which another game can have in another order or not at all.
        const auto cShared = cTable.begin() + std::min<size_t>(acDescriptor.SharedBooleans, cTable.size());
        const auto cFound = std::find(cTable.begin(), cShared, cNumber);
        return cFound == cShared ? std::nullopt : std::make_optional(static_cast<size_t>(cFound - cTable.begin()));
    }
    return std::nullopt;
}

/**
 * Look up the place of a value in the reports of a copy's graph, found once for each graph.
 *
 * @param apCopy The copy.
 * @param acpName The value's name.
 * @return Its place among the reported booleans; nothing when this graph's reports do not have it, or the graph is not known yet.
 */
std::optional<size_t> SlotFor(Actor* apCopy, const char* acpName) noexcept
{
    const std::pair<size_t, std::string> cKey{apCopy->GetExtension()->GraphDescriptorHash, acpName};
    if (const auto cKnown = s_slots.find(cKey); cKnown != s_slots.end())
        return cKnown->second;
    const AnimationGraphDescriptor* pDescriptor = AnimationGraphDescriptorManager::Get().GetDescriptor(cKey.first);
    BSAnimationGraphManager* pManager = nullptr;
    if (!pDescriptor || !apCopy->animationGraphHolder.GetBSAnimationGraph(&pManager))
        return std::nullopt;
    std::optional<size_t> slot;
    {
        BSScopedLock<BSRecursiveLock> _{pManager->lock};
        slot = FindSlot(pManager, *pDescriptor, acpName);
    }
    pManager->Release();
    s_slots[cKey] = slot;
    return slot;
}
} // namespace

namespace ReportedValue
{
/**
 * Read a boolean of the newest report.
 *
 * @param apCopy The copy.
 * @param acInterpolation What its owner's game reports of it.
 * @param acpName The value's name in the graph, as a literal.
 * @return Its value; nothing when there is no report, or this graph's reports do not have it in every game.
 */
std::optional<bool> Boolean(Actor* apCopy, const InterpolationComponent& acInterpolation, const char* acpName) noexcept
{
    const std::optional<size_t> cSlot = SlotFor(apCopy, acpName);
    if (!cSlot || acInterpolation.TimePoints.empty())
        return std::nullopt;
    const auto& cBooleans = acInterpolation.TimePoints.back().Variables.Booleans;
    return *cSlot < cBooleans.size() ? std::make_optional(static_cast<bool>(cBooleans[*cSlot])) : std::nullopt;
}
} // namespace ReportedValue
