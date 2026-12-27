#include <TiltedOnlinePCH.h>

#include <Copies/CopyReferee.h>

#include <unordered_map>

namespace CopyReferee
{
namespace
{
//! How often the worst values read on a copy are logged.
constexpr std::chrono::seconds kSummaryEvery{10};
//! When the first of those lines comes, early so that a copy posed only briefly still leaves the count of its frames.
constexpr std::chrono::seconds kFirstSummaryAfter{2};

//! What is remembered of one copy.
struct Judged
{
    const void* pRoot = nullptr; // the 3D root its rest lengths were measured on
    CopyRules::Segments Rest{};  // each bone's length before it was posed, else the first time it was measured; 0 until then
    bool RestKept = false;       // whether KeepRest has taken them on this root
    bool Body = false;           // a dead NPC's body, not a player's copy
    std::array<CopyRules::Watch, CopyRules::kRuleCount> Watches{};
    std::array<std::optional<float>, CopyRules::kRuleCount> Worst{}; // the worst value of each rule since the last summary
    uint32_t Frames = 0;                                             // judged since the last summary
    std::chrono::steady_clock::time_point NextSummary{};
};

std::unordered_map<uint32_t, Judged> s_copies; // frame end only

/**
 * What the log calls what is judged.
 *
 * @param aBody True for a dead NPC's body.
 * @return "body" or "copy".
 */
const char* KindOf(const bool aBody) noexcept
{
    return aBody ? "body" : "copy";
}

/**
 * Start a copy's judging on a new 3D.
 *
 * @param aCopy What is remembered of it.
 * @param aFormId The copy.
 * @param apRoot Its 3D root.
 * @param aNow The time of this frame end.
 * @param aBody True for a dead NPC's body.
 */
void StartWatching(Judged& aCopy, const uint32_t aFormId, const void* apRoot, const std::chrono::steady_clock::time_point aNow, const bool aBody) noexcept
{
    aCopy = Judged{};
    aCopy.pRoot = apRoot;
    aCopy.NextSummary = aNow + kFirstSummaryAfter;
    aCopy.Body = aBody;
    spdlog::info("Referee: watching {} {:X}", KindOf(aBody), aFormId);
}

/**
 * Keep the first length each bone is measured at: it is what the bone must keep.
 *
 * @param aCopy What is remembered of the copy.
 * @param acLengths Its bone lengths now; 0 for one not measured.
 */
void KeepFirstLengths(Judged& aCopy, const CopyRules::Segments& acLengths) noexcept
{
    for (size_t i = 0; i < aCopy.Rest.size(); ++i)
        if (aCopy.Rest[i] <= 0.f)
            aCopy.Rest[i] = acLengths[i];
}

/**
 * Judge one rule of a copy, and log it when it has just broken or mended.
 *
 * @param aCopy What is remembered of the copy.
 * @param aFormId The copy.
 * @param aRule Which rule.
 * @param aValue What it reads now.
 * @param aNow The time of this frame end.
 */
void JudgeRule(Judged& aCopy, const uint32_t aFormId, const CopyRules::Rule aRule, const float aValue, const std::chrono::steady_clock::time_point aNow) noexcept
{
    const size_t cIndex = static_cast<size_t>(aRule);
    auto& worst = aCopy.Worst[cIndex];
    worst = std::max(aValue, worst.value_or(aValue));

    CopyRules::Watch& watch = aCopy.Watches[cIndex];
    const float cLimit = CopyRules::LimitOf(aRule);
    // A value that is not a number is over every limit.
    const CopyRules::Change cChange = CopyRules::Note(watch, !(aValue <= cLimit), aNow, CopyRules::HoldOf(aRule));
    if (cChange == CopyRules::Change::Broke)
        spdlog::warn("Referee: {} {:X} broke {}: {:.2f} (limit {:.2f})", KindOf(aCopy.Body), aFormId, CopyRules::NameOf(aRule), aValue, cLimit);
    else if (cChange == CopyRules::Change::Mended)
        spdlog::info("Referee: {} {:X} keeps {} again: {:.2f}", KindOf(aCopy.Body), aFormId, CopyRules::NameOf(aRule), aValue);
}

/**
 * Log the worst value of every rule since the last time, and start counting again.
 * A rule that was not measured in all that time is forgotten: a weapon put away is not still missing.
 *
 * @param aCopy What is remembered of the copy.
 * @param aFormId The copy.
 * @param aNow The time of this frame end.
 */
void LogSummary(Judged& aCopy, const uint32_t aFormId, const std::chrono::steady_clock::time_point aNow) noexcept
{
    std::string values;
    std::string broken;
    for (size_t i = 0; i < CopyRules::kRuleCount; ++i)
    {
        const char* pName = CopyRules::NameOf(static_cast<CopyRules::Rule>(i));
        if (!aCopy.Worst[i])
            aCopy.Watches[i] = {};
        values += aCopy.Worst[i] ? fmt::format(" {} {:.2f};", pName, *aCopy.Worst[i]) : fmt::format(" {} not measured;", pName);
        if (aCopy.Watches[i].Reported)
            broken += fmt::format(" {}", pName);
    }
    spdlog::info("Referee: {} {:X} judged at {} frame ends, worst:{} broken now:{}", KindOf(aCopy.Body), aFormId, aCopy.Frames, values, broken.empty() ? " nothing" : broken);
    aCopy.Worst = {};
    aCopy.Frames = 0;
    aCopy.NextSummary = aNow + kSummaryEvery;
}
} // namespace

/**
 * Whether the bone lengths a copy must keep are still to be taken on this 3D (KeepRest).
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root.
 * @return True until KeepRest has been called for this copy on this root.
 */
bool NeedsRest(const uint32_t aFormId, const void* apRoot) noexcept
{
    const auto it = s_copies.find(aFormId);
    return it == s_copies.end() || it->second.pRoot != apRoot || !it->second.RestKept;
}

/**
 * Take the bone lengths a copy must keep, and start watching it.
 * Called before the first pose is written to a 3D, so a copy posed wrong from its first frame is not taken as right.
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root.
 * @param acLengths Its bone lengths as the game animates it; 0 for one not measured, which Judge then takes at the first frame it is.
 * @param aNow The time of this frame end.
 * @param aBody True for a dead NPC's body, not a player's copy.
 */
void KeepRest(const uint32_t aFormId, const void* apRoot, const CopyRules::Segments& acLengths, const std::chrono::steady_clock::time_point aNow, const bool aBody) noexcept
{
    Judged& copy = s_copies[aFormId];
    if (copy.pRoot != apRoot)
        StartWatching(copy, aFormId, apRoot, aNow, aBody);
    KeepFirstLengths(copy, acLengths);
    copy.RestKept = true;
}

/**
 * Judge one drawn copy at this frame end, and log each rule that has just broken or mended, and every 10 s the worst it read and what is still broken.
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root; a new one is measured afresh.
 * @param acMeasures What was measured on it now.
 * @param aNow The time of this frame end.
 * @param aBody True for a dead NPC's body, not a player's copy.
 */
void Judge(const uint32_t aFormId, const void* apRoot, const CopyRules::Measures& acMeasures, const std::chrono::steady_clock::time_point aNow, const bool aBody) noexcept
{
    Judged& copy = s_copies[aFormId];
    if (copy.pRoot != apRoot)
        StartWatching(copy, aFormId, apRoot, aNow, aBody);
    KeepFirstLengths(copy, acMeasures.Lengths);

    ++copy.Frames;
    for (size_t i = 0; i < CopyRules::kRuleCount; ++i)
    {
        const auto cRule = static_cast<CopyRules::Rule>(i);
        if (const auto cValue = CopyRules::ValueOf(cRule, acMeasures, copy.Rest))
            JudgeRule(copy, aFormId, cRule, *cValue, aNow);
    }

    if (aNow >= copy.NextSummary)
        LogSummary(copy, aFormId, aNow);
}
} // namespace CopyReferee
