#include "VoteAlong.h"

namespace VoteAlong
{
namespace
{
/**
 * Check if this bot is the only player who has not confirmed yet, with someone else confirmed.
 *
 * @param acNotice Where the vote stands.
 * @param acOwnName This bot's name.
 * @return True when the vote waits for this bot alone.
 */
bool WaitsForMeAlone(const NotifyTimeSkip& acNotice, const std::string& acOwnName) noexcept
{
    return acNotice.ReadyCount > 0 && acNotice.MissingPlayerNames.size() == 1 && acNotice.MissingPlayerNames[0] == acOwnName.c_str();
}

/**
 * Check if this bot's confirmation is the only one left, the others having withdrawn while it was on its way.
 *
 * @param acNotice Where the vote stands.
 * @param acOwnName This bot's name.
 * @return True when one player is confirmed and this bot is not among the missing.
 */
bool ConfirmedAlone(const NotifyTimeSkip& acNotice, const std::string& acOwnName) noexcept
{
    if (acNotice.ReadyCount != 1)
        return false;
    for (const auto& name : acNotice.MissingPlayerNames)
        if (name == acOwnName.c_str())
            return false;
    return true;
}

/**
 * Make a step of the vote.
 *
 * @param aStep What this bot does.
 * @param aHours The length confirmed, read with a confirmation only.
 * @return The request to send.
 */
RequestTimeSkip MakeStep(const RequestTimeSkip::Step aStep, const float aHours) noexcept
{
    RequestTimeSkip request{};
    request.SkipStep = aStep;
    request.Hours = aHours;
    return request;
}
} // namespace

/**
 * The step this bot sends for a notice about the vote, if any.
 *
 * @param acNotice Where the vote stands, as the server just sent it.
 * @param acOwnName This bot's name, as the server lists it among the missing players.
 * @return A confirmation of the vote's hours when this bot is the only player missing, the drop of its confirmation when it is the only one left
 *         confirmed, the end of its rest after an agreed skip, or nothing.
 */
std::optional<RequestTimeSkip> Answer(const NotifyTimeSkip& acNotice, const std::string& acOwnName) noexcept
{
    // The server waits for every game to say its rest is over before a plugin's hour move; a bot has no rest to wait for.
    if (acNotice.SkipEvent == NotifyTimeSkip::Event::kAgreed)
        return MakeStep(RequestTimeSkip::Step::kAwake, 0.f);

    // The hours already confirmed: the shortest length wins, so the same length never shortens anyone's skip.
    if (acNotice.SkipEvent == NotifyTimeSkip::Event::kVoteChanged && WaitsForMeAlone(acNotice, acOwnName))
        return MakeStep(RequestTimeSkip::Step::kConfirm, acNotice.Hours);

    // A confirmation that crossed the others' withdrawals: dropped, so no vote stays open for this bot alone until it runs out.
    if (acNotice.SkipEvent == NotifyTimeSkip::Event::kVoteChanged && ConfirmedAlone(acNotice, acOwnName))
        return MakeStep(RequestTimeSkip::Step::kDropCrossed, 0.f);

    return std::nullopt;
}
} // namespace VoteAlong
