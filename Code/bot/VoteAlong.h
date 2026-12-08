#pragma once

#include <EncodingPch.h>

#include <Messages/NotifyTimeSkip.h>
#include <Messages/RequestTimeSkip.h>

#include <optional>
#include <string>

/**
 * How a watching bot (the session recorder) takes part in the shared time skip vote without ever holding it up.
 * It confirms only when it is the last player missing, so its confirmation ends the vote at once.
 * It never confirms alone, so it never has to withdraw, and never waits out a withdrawal's cooldown.
 * Should the others withdraw while its confirmation is on its way, it drops the confirmation left alone, so no vote waits on it.
 */
namespace VoteAlong
{
/**
 * The step this bot sends for a notice about the vote, if any.
 *
 * @param acNotice Where the vote stands, as the server just sent it.
 * @param acOwnName This bot's name, as the server lists it among the missing players.
 * @return A confirmation of the vote's hours when this bot is the only player missing, the drop of its confirmation when it is the only one left
 *         confirmed, the end of its rest after an agreed skip, or nothing.
 */
std::optional<RequestTimeSkip> Answer(const NotifyTimeSkip& acNotice, const std::string& acOwnName) noexcept;
} // namespace VoteAlong
