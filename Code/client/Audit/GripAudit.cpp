#include <TiltedOnlinePCH.h>

#include <Audit/GripAudit.h>

#include <AuditKinds.h>

#include <array>
#include <chrono>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace GripAudit
{
namespace
{
//! A grip older than this is of a weapon put away or a body no longer drawn.
constexpr auto cFreshFor = std::chrono::milliseconds(500);

/** One hand's weapon as last drawn. */
struct Drawn
{
    GripAudit::Grip Grip{};
    std::chrono::steady_clock::time_point At{};
};

//! The drawing thread keeps the grips, the main thread reports them.
std::mutex s_lock;
//! Each player's hands, left then right, by form id.
std::unordered_map<uint32_t, std::array<Drawn, 2>> s_drawn;

/**
 * Put a grip into a record's numbers (AuditKinds::kPlayerGrip).
 *
 * @param acGrip The grip.
 * @return The numbers.
 */
TiltedPhoques::Vector<int64_t> NumbersOf(const Grip& acGrip) noexcept
{
    TiltedPhoques::Vector<int64_t> numbers;
    for (int axis = 0; axis < 3; ++axis)
        numbers.push_back(std::llround(acGrip.At[axis] * AuditKinds::kGripUnitParts));
    for (const float cPart : {acGrip.Turn.w, acGrip.Turn.x, acGrip.Turn.y, acGrip.Turn.z, acGrip.Size})
        numbers.push_back(std::llround(cPart * AuditKinds::kScaleParts));
    return numbers;
}

/**
 * Tell whether every number of a grip is one.
 *
 * @param acGrip The grip.
 * @return False when one is infinite or not a number.
 */
bool IsFinite(const Grip& acGrip) noexcept
{
    for (const float cNumber : {acGrip.At.x, acGrip.At.y, acGrip.At.z, acGrip.Turn.w, acGrip.Turn.x, acGrip.Turn.y, acGrip.Turn.z, acGrip.Size})
        if (!std::isfinite(cNumber))
            return false;
    return true;
}
} // namespace

/**
 * Keep how a player's weapon sits in one hand as it was just drawn.
 *
 * @param aFormId The player character, or its copy.
 * @param aSide The hand, 0 left, 1 right.
 * @param acGrip The weapon as the hand sees it.
 */
void Note(const uint32_t aFormId, const size_t aSide, const Grip& acGrip) noexcept
{
    if (aSide >= 2 || !IsFinite(acGrip))
        return;
    std::scoped_lock lock(s_lock);
    s_drawn[aFormId][aSide] = Drawn{acGrip, std::chrono::steady_clock::now()};
}

/**
 * Add a player's weapons, as last drawn, to a report; one not drawn since a moment ago is no longer in the hand.
 *
 * @param aFormId The player character, or its copy.
 * @param aServerId Its server id.
 * @param aRecords The report's records.
 */
void Add(const uint32_t aFormId, const uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    std::scoped_lock lock(s_lock);
    const auto cHands = s_drawn.find(aFormId);
    if (cHands == s_drawn.end())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    bool anyFresh = false;
    for (size_t side = 0; side < cHands->second.size(); ++side)
    {
        const Drawn& cDrawn = cHands->second[side];
        if (cNow - cDrawn.At > cFreshFor)
            continue;
        anyFresh = true;
        aRecords.push_back(AuditRecord{AuditKinds::kPlayerGrip, aServerId, side, 0, NumbersOf(cDrawn.Grip)});
    }
    if (!anyFresh)
        s_drawn.erase(cHands);
}
} // namespace GripAudit
