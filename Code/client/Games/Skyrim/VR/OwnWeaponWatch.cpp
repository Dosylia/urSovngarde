#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/VR/OwnWeaponWatch.h>
#include <Games/Skyrim/VR/OwnWeaponWait.h>
#include <Games/Skyrim/VR/VRBodySync.h>

#include <PlayerCharacter.h>
#include <Forms/TESObjectWEAP.h>

namespace OwnWeaponWatch
{
namespace
{
/**
 * Find the right-hand weapon the wait follows: a swung weapon, as bows and staffs hang elsewhere.
 *
 * @param apPlayer The local player.
 * @return Its form id; 0 for fists, none, or another kind.
 */
uint32_t SwungRightWeapon(PlayerCharacter* apPlayer) noexcept
{
    TESForm* pForm = apPlayer->GetEquippedWeapon(1);
    if (!pForm || pForm->formType != FormType::Weapon)
        return 0;
    return static_cast<const TESObjectWEAP*>(pForm)->IsSwung() ? pForm->formID : 0;
}

/**
 * Write one ended wait to the log.
 *
 * @param acOutcome The wait.
 */
void Log(const OwnWeaponWait::Outcome& acOutcome) noexcept
{
    const char* pWhere = acOutcome.Reached ? "in this player's hand" : "still not in this player's hand";
    const char* pCause = acOutcome.StartedBy == OwnWeaponWait::Cause::Equip ? "equipped with the hands out" : "drawn";
    spdlog::info("OwnWeaponWait: weapon {:X} {} {} ms after it was {}; {} swing(s) and {} put-away(s) meanwhile", acOutcome.Weapon, pWhere, acOutcome.Milliseconds, pCause,
                 acOutcome.Swings, acOutcome.PutAways);
}
} // namespace

/**
 * Take this player's reading for this tick and log a wait that ended.
 *
 * @param apPlayer The local player.
 * @param apRightSlotAttach The first-person attach node the right-hand weapon hangs from (WEAPON); null when not found.
 * @param aNow The time now.
 */
void Note(PlayerCharacter* apPlayer, void* apRightSlotAttach, const std::chrono::steady_clock::time_point aNow) noexcept
{
    static OwnWeaponWait::Watch s_watch;
    if (!apPlayer)
        return;

    OwnWeaponWait::Reading reading;
    reading.Weapon = SwungRightWeapon(apPlayer);
    reading.State = OwnWeaponWait::HandsFromWeaponState(static_cast<uint32_t>(apPlayer->actorState.GetWeaponState()));
    reading.InHand = reading.Weapon != 0 && VRBodySync::AttachHolds(apRightSlotAttach, reading.Weapon);
    reading.Swinging = apPlayer->actorState.AttackState() != 0;
    reading.At = aNow;

    const auto cEnded = s_watch.Step(reading);
    if (cEnded && OwnWeaponWait::WorthALine(*cEnded))
        Log(*cEnded);
}
} // namespace OwnWeaponWatch
