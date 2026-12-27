#include <TiltedOnlinePCH.h>

#include <Audit/SpeechAudit.h>

#include <AuditKinds.h>
#include <Services/AuditService.h>

#include <mutex>

namespace SpeechAudit
{
namespace
{
//! One speaker's same line again within this long is the same line.
constexpr auto cSameLineWithin = std::chrono::milliseconds(1500);
//! The most speaker and line pairs kept; past it they are all forgotten.
constexpr size_t cMostKept = 2048;

std::mutex s_lastLock;
//! When each speaker's line was last noted, by speaker form id and voice file fingerprint.
TiltedPhoques::Map<uint64_t, std::chrono::steady_clock::time_point> s_lastNoted;

/**
 * Tell whether a speaker's line was noted a moment ago, and note it now.
 *
 * @param aSpeakerFormId The speaker.
 * @param aFingerprint The voice file's fingerprint.
 * @return True when it was, so it is the same line.
 */
bool IsRepeat(const uint32_t aSpeakerFormId, const uint32_t aFingerprint) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const uint64_t cKey = static_cast<uint64_t>(aSpeakerFormId) << 32 | aFingerprint;
    std::scoped_lock lock(s_lastLock);
    if (s_lastNoted.size() > cMostKept)
        s_lastNoted.clear();
    auto& lastNoted = s_lastNoted[cKey];
    const bool cRepeat = cNow - lastNoted < cSameLineWithin;
    lastNoted = cNow;
    return cRepeat;
}
} // namespace

/**
 * Note a line an actor spoke here, or did not, from any thread.
 * The game calls its speak function twice for some lines (the first only loads the lip file), so one speaker's same line within 1.5 s counts once.
 *
 * @param aSpeakerFormId The speaker, by form id here.
 * @param acpVoiceFile The voice file's path.
 * @param aOutcome What this game did with it.
 */
void NoteLine(const uint32_t aSpeakerFormId, const char* acpVoiceFile, const Outcome aOutcome) noexcept
{
    if (!acpVoiceFile || !*acpVoiceFile)
        return;
    const uint32_t cFingerprint = AuditKinds::FingerprintOf(acpVoiceFile);
    if (!IsRepeat(aSpeakerFormId, cFingerprint))
        AuditService::NoteFormEvent(AuditKinds::kLine, aSpeakerFormId, cFingerprint, false, 0, {aOutcome});
}
} // namespace SpeechAudit
