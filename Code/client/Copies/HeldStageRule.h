#pragma once

#include <algorithm>
#include <cstdint>

//! In which order the quest stages other games reached wait to be applied here (QuestService).
//! Pure, so the unit tests check it (Code/tests/held_stage.cpp).
namespace HeldStageRule
{
/**
 * Find where a stage goes among those already waiting.
 * While the scripts of an applied stage still run it goes last, in the order the other game ran them; otherwise the stages wait in rising order.
 * Either way it goes before a higher stage that a playing scene holds, so that it is not held up with it.
 *
 * @param acStages The stages waiting, in the order they go.
 * @param aStage The stage to add.
 * @param aScriptsRun Whether the scripts of an applied stage still run.
 * @param acIsHeldByScene Tells of a waiting stage whether a playing scene holds it.
 * @return The place to insert it before.
 */
template <class TStages, class TIsHeldByScene>
[[nodiscard]] auto PlaceFor(const TStages& acStages, const uint16_t aStage, const bool aScriptsRun, const TIsHeldByScene& acIsHeldByScene) noexcept
{
    return std::find_if(acStages.begin(), acStages.end(), [&](const uint16_t aWaiting) { return aWaiting > aStage && (!aScriptsRun || acIsHeldByScene(aWaiting)); });
}
} // namespace HeldStageRule
