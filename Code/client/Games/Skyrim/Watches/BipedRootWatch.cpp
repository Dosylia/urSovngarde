#include <TiltedOnlinePCH.h>

#ifdef SKYRIMVR
#include <Games/Skyrim/Watches/BipedRootRules.h>
#include <Games/Skyrim/Watches/GameStack.h>
#include <Games/Skyrim/Watches/NodeWatch.h>
#include <Games/Skyrim/NetImmerse/NiLayout.h>
#include <Games/References.h>
#include <Copies/RecentModelChanges.h>
#include <Games/Skyrim/Misc/BipedAnim.h>
#include <Helpers/GuardedRead.h>
#include <Helpers/ModuleImage.h>
#include <Helpers/PatchCheck.h>

#include <atomic>

// TEMPORARY (T-199): catches the game about to look an attached weapon's node up under an equipment record's freed 3D root.
// That look-up calls through freed memory (SkyrimVR.exe+0xD8A96D).
// It only writes a line before the game goes on as it would have: which actor, whether it is a copy, our last change to its 3D, and the stack.
// The hook goes on the game's removal of one part, and the root is checked only for a part the game may look up under it.
// A root freed and then reused by a new node passes as live: no line before such a crash means freed late or reused, not live.
// Its type information check is stricter than IsLiveGameObject's (a vtable anywhere in the image), which reused memory can pass.
// BoneHold's ClassOf reads the same record to name a class, not to judge an object.
namespace
{
using BipedRootRules::PartFacts;
using BipedRootRules::RootFacts;
using BipedRootRules::RootState;

static_assert(BipedRootRules::kWeaponFormType == static_cast<uint8_t>(FormType::Weapon));

// BipedAnim::RemoveObject in SkyrimVR 1.4.15 (SE id 15496, which the VR library does not map): removes one part of a record.
constexpr uintptr_t kRemoveObject = 0x1D6690;
// Its first bytes, as the game has them.
constexpr std::initializer_list<uint8_t> kRemoveObjectStart = {0x44, 0x89, 0x4C, 0x24, 0x20, 0x44, 0x88, 0x44, 0x24, 0x18, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54};
// BipedAnim's fields (CommonLibVR-NG): the actor's 3D root, and the actor's handle.
constexpr size_t kRootOffset = offsetof(BipedAnim, pRoot);
constexpr size_t kActorHandleOffset = 0x2770;
// A part's fields (BIPOBJECT): its item, and its 3D.
constexpr size_t kPartItemOffset = offsetof(BipedAnim::Part, pItem);
constexpr size_t kPartModelOffset = offsetof(BipedAnim::Part, pShown3D);
// TESObjectWEAP::weaponData.animationType, the byte the game's part removal reads.
constexpr size_t kWeaponTypeOffset = 0x19D;
// Where a type information record names its own place, as an offset from the image's start.
constexpr size_t kTypeInformationOwnOffset = 0x14;
// How many return addresses a line keeps.
constexpr USHORT kStackDepth = 24;

using TRemoveObject = void(void*, void*, uint64_t, uint64_t);
TRemoveObject* s_realRemoveObject = nullptr;
// How many weapon removals met a gone root this session.
std::atomic<size_t> s_goneCount{0};
// Whether the first weapon removal with a live root was told: it shows the hook runs.
std::atomic<bool> s_firstLiveTold{false};

/**
 * What could be read of an equipment record's 3D root.
 */
struct RootReading
{
    void* pRoot = nullptr;
    void* pFirstWord = nullptr; // a live object's vtable
    RootFacts Facts;
    RootState State = RootState::None;
};

/**
 * Find where the game's image starts in memory: its type information names places as offsets from there.
 *
 * @return The image's first address.
 */
uintptr_t FindGameImageStart() noexcept
{
    static const uintptr_t s_start = ModuleImage::RangeOf(GetModuleHandleW(nullptr)).Begin;
    return s_start;
}

/**
 * Check if a vtable has the game's type information right before it, as every live game object's vtable does.
 * Everything is read guarded: a freed object's first word can point anywhere.
 *
 * @param apVtable What the object's first word points to; null for none.
 * @return True when the type information is there and names its own place.
 */
bool HasGameTypeInformation(const void* apVtable) noexcept
{
    const uint8_t* pRecord = nullptr;
    if (!apVtable || !GuardedRead::Value(static_cast<const void* const*>(apVtable) - 1, pRecord) || !pRecord)
        return false;
    uint32_t signature = 0;
    uint32_t ownOffset = 0;
    if (!GuardedRead::Value(pRecord, signature) || !GuardedRead::Value(pRecord + kTypeInformationOwnOffset, ownOffset))
        return false;
    return BipedRootRules::IsTypeInformation(signature, ownOffset, reinterpret_cast<uintptr_t>(pRecord), FindGameImageStart());
}

/**
 * Read an equipment record's 3D root, and judge whether it is still a live game object.
 *
 * @param apBiped The record a part is removed from.
 * @return The root, its first word, its references and what it is.
 */
RootReading ReadRoot(const uint8_t* apBiped) noexcept
{
    RootReading reading;
    GuardedRead::Value(apBiped + kRootOffset, reading.pRoot);
    if (!reading.pRoot)
        return reading;
    const auto* pRootBytes = static_cast<const uint8_t*>(reading.pRoot);
    RootFacts& facts = reading.Facts;
    facts.Readable = GuardedRead::Value(pRootBytes, reading.pFirstWord) && GuardedRead::Value(pRootBytes + NiLayout::kRefCountOffset, facts.References);
    facts.HasTypeInformation = facts.Readable && HasGameTypeInformation(reading.pFirstWord);
    reading.State = BipedRootRules::JudgeRoot(facts);
    return reading;
}

/**
 * Read a part's item.
 *
 * @param apPart The part, inside its record.
 * @return The item; null when the part has none or it cannot be read.
 */
const TESForm* ReadItem(const uint8_t* apPart) noexcept
{
    const TESForm* pItem = nullptr;
    GuardedRead::Value(apPart + kPartItemOffset, pItem);
    return pItem;
}

/**
 * Read what the game's part removal looks at in a part: its 3D, that 3D's parent, its item's form type and weapon type.
 *
 * @param apPart The part being removed, inside its record.
 * @return What could be read of it.
 */
PartFacts ReadPart(const uint8_t* apPart) noexcept
{
    const TESForm* pItem = ReadItem(apPart);
    const uint8_t* pModel = nullptr;
    GuardedRead::Value(apPart + kPartModelOffset, pModel);
    PartFacts facts;
    facts.HasModel = pModel != nullptr;
    void* pParent = nullptr;
    facts.ModelHasParent = pModel && GuardedRead::Value(pModel + NiLayout::kParentOffset, pParent) && pParent;
    FormType formType{};
    if (pItem && GuardedRead::Value(&pItem->formType, formType))
        facts.ItemFormType = static_cast<uint8_t>(formType);
    if (facts.ItemFormType == BipedRootRules::kWeaponFormType)
        GuardedRead::Value(reinterpret_cast<const uint8_t*>(pItem) + kWeaponTypeOffset, facts.WeaponType);
    return facts;
}

/**
 * Find the actor a record belongs to.
 * The game's own part removal finds the actor by the same handle, so the lookup is safe here.
 *
 * @param apBiped The record.
 * @return The actor; null when it is no longer found.
 */
Actor* FindActorOf(const uint8_t* apBiped) noexcept
{
    uint32_t handle = 0;
    GuardedRead::Value(apBiped + kActorHandleOffset, handle);
    return handle ? Cast<Actor>(TESObjectREFR::GetByHandle(handle)) : nullptr;
}

/**
 * Describe an actor for the log: its id, whether this game runs it, and our last change to its 3D.
 *
 * @param apActor The actor; null when it is no longer found.
 * @return The description.
 */
std::string DescribeActor(Actor* apActor) noexcept
{
    if (!apActor)
        return "an actor no longer found";
    const ActorExtension* pExtension = apActor->GetExtension();
    const char* pWhoRunsIt = pExtension && pExtension->IsRemote() ? "a copy, run by another game" : "run by this game";
    return fmt::format("actor {:X} ({}; our last change to its 3D: {})", apActor->formID, pWhoRunsIt, RecentModelChanges::DescribeNewestChange(apActor));
}

/**
 * Say what a gone root is, for the log.
 *
 * @param aState What the root is.
 * @return A short description.
 */
const char* DescribeGoneRoot(const RootState aState) noexcept
{
    switch (aState)
    {
    case RootState::Unreadable: return "can no longer be read";
    case RootState::NotAnObject: return "is no longer a game object (freed, then cleared or reused)";
    case RootState::NoReferences: return "has no reference left (destroyed, its memory not reused yet)";
    default: return "is live";
    }
}

/**
 * Read the id of a part's item, for the log.
 *
 * @param apPart The part.
 * @return The item's form id; 0 when it cannot be read.
 */
uint32_t ReadItemId(const uint8_t* apPart) noexcept
{
    const TESForm* pItem = ReadItem(apPart);
    uint32_t id = 0;
    if (pItem)
        GuardedRead::Value(&pItem->formID, id);
    return id;
}

/**
 * Write a line for a weapon about to be looked up under a gone root: the record, its actor, the root, the weapon and the stack.
 * The first ones and then fewer are written, as NodeWatch counts them; the game usually crashes right after the first.
 *
 * @param apBiped The record.
 * @param apPart The weapon part being removed.
 * @param acRoot What was read of the root.
 */
void ReportGoneRoot(const uint8_t* apBiped, const uint8_t* apPart, const RootReading& acRoot) noexcept
{
    const size_t cNumber = ++s_goneCount;
    if (!NodeWatch::IsTold(cNumber))
        return;
    void* frames[kStackDepth]{};
    const USHORT cDepth = GameStack::Capture(frames, kStackDepth);
    const std::string cRoot = fmt::format("{} (first word {}, {} references)", fmt::ptr(acRoot.pRoot), ModuleImage::Where(acRoot.pFirstWord), acRoot.Facts.References);
    spdlog::error("BipedRootWatch: weapon {:X} is removed from the equipment record {} of {}, whose 3D root {} {}. "
                  "The game may look the weapon's node up under that root next (T-199's crash), unless its parent node passes one more test of the game's. "
                  "{} so far; the stack:\n{}",
                  ReadItemId(apPart), fmt::ptr(apBiped), DescribeActor(FindActorOf(apBiped)), cRoot, DescribeGoneRoot(acRoot.State), cNumber,
                  GameStack::Describe(frames, cDepth));
}

/**
 * Write once a session that a weapon removal was checked and its root was live: it shows the hook runs.
 *
 * @param apBiped The record.
 */
void TellFirstLiveCheck(const uint8_t* apBiped) noexcept
{
    if (s_firstLiveTold.exchange(true))
        return;
    spdlog::info("BipedRootWatch: the first weapon removal checked had a live 3D root ({})", DescribeActor(FindActorOf(apBiped)));
}

/**
 * Check a part removal: for a weapon the game may look up under the record's root, judge the root and tell what was found.
 *
 * @param apBiped The record a part is removed from.
 * @param apPart The part; null when the game passes none.
 */
void CheckPartRemoval(const uint8_t* apBiped, const uint8_t* apPart) noexcept
{
    if (!apBiped || !apPart || !BipedRootRules::MayLookUpUnderRoot(ReadPart(apPart)))
        return;
    const RootReading cRoot = ReadRoot(apBiped);
    if (BipedRootRules::IsGone(cRoot.State))
        ReportGoneRoot(apBiped, apPart, cRoot);
    else if (cRoot.State == RootState::Live)
        TellFirstLiveCheck(apBiped);
}

/**
 * The hook on the game's removal of one part: check it, then let the game go on as it would have, with its own arguments.
 * The last two pass through as whole registers, so the game reads them exactly as it was given them.
 *
 * @param apBiped The record.
 * @param apPart The part being removed; may be null.
 * @param aClearPartFlag The game's flag, in its lowest byte: clear the part's item and addon afterwards.
 * @param aClearedPartValue What the game then writes into the cleared part, in its lowest 32 bits.
 */
void HookRemoveObject(void* apBiped, void* apPart, const uint64_t aClearPartFlag, const uint64_t aClearedPartValue)
{
    CheckPartRemoval(static_cast<const uint8_t*>(apBiped), static_cast<const uint8_t*>(apPart));
    s_realRemoveObject(apBiped, apPart, aClearPartFlag, aClearedPartValue);
}
} // namespace

static TiltedPhoques::Initializer s_bipedRootWatch(
    []()
    {
        // Without the image's start every root would be judged no object: a false alarm at each weapon removal.
        if (FindGameImageStart() == 0)
        {
            spdlog::error("BipedRootWatch: the game's image start could not be read; weapon removals are not checked");
            return;
        }
        auto* pRemoveObject = reinterpret_cast<uint8_t*>(FindGameImageStart() + kRemoveObject);
        const bool cOwn = PatchCheck::Is(pRemoveObject, kRemoveObjectStart);
        if (!cOwn && !PatchCheck::IsHookJump(pRemoveObject))
        {
            spdlog::error("BipedRootWatch: the part removal at {} is not the expected code ({}); weapon removals are not checked", fmt::ptr(pRemoveObject),
                          PatchCheck::Bytes(pRemoveObject, kRemoveObjectStart.size()));
            return;
        }
        GameStack::Ready();
        s_realRemoveObject = reinterpret_cast<TRemoveObject*>(pRemoveObject);
        TP_HOOK(&s_realRemoveObject, HookRemoveObject);
        spdlog::info("BipedRootWatch: each weapon removal from an equipment record is checked for a freed 3D root{}", PatchCheck::OtherHookNote(pRemoveObject));
    });
#endif
