#pragma once

#include <cstdint>

#include <AuditKinds.h>

/**
 * What this game tells the sync audit of the lines it plays: each line an actor speaks here, its own or replayed from the speaker's game, or one not heard here.
 * The server matches them by speaker and voice file across the games that show the speaker, so a line heard in one game only, or another line in its place, is named.
 */
namespace SpeechAudit
{
/** What a game did with a line. */
enum Outcome : int64_t
{
    kNotStarted = AuditKinds::kEventRefused,        //!< the game would not start it, after waiting
    kPlayed = AuditKinds::kEventDone,               //!< spoken here
    kNotHeardHere = AuditKinds::kEventNotShownHere, //!< left out here: the speaker too far from this player, without its 3D, or dead
};

/**
 * Note a line an actor spoke here, or did not, from any thread.
 * The game calls its speak function twice for some lines (the first only loads the lip file), so one speaker's same line within 1.5 s counts once.
 *
 * @param aSpeakerFormId The speaker, by form id here.
 * @param acpVoiceFile The voice file's path.
 * @param aOutcome What this game did with it.
 */
void NoteLine(uint32_t aSpeakerFormId, const char* acpVoiceFile, Outcome aOutcome) noexcept;
} // namespace SpeechAudit
