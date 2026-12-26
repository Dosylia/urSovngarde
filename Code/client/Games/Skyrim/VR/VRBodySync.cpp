#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/VR/VRBodySync.h>
#include <Audit/BodyAudit.h>
#include <Games/Skyrim/VR/BodyScale.h>
#include <Games/Skyrim/VR/HavokCalls.h>
#include <Games/Skyrim/VR/PoseKeepDiag.h>
#include <Games/Skyrim/VR/GripDiag.h>
#include <Games/Skyrim/VR/OwnWeaponWatch.h>
#include <Games/Skyrim/VR/LegLocalDiag.h>
#include <Games/Skyrim/VR/PosedCopyPlacement.h>
#include <Games/Skyrim/VR/PoseReplay.h>
#include <Games/Skyrim/VR/Rebase.h>
#include <Games/Skyrim/VR/VRHaptics.h>
#include <Games/Skyrim/VR/VRControllers.h>
#include <Games/Skyrim/VR/FingerChains.h>
#include <Games/Skyrim/GameSound.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Games/TES.h>
#include <Copies/ArmReach.h>
#include <Copies/BladeLength.h>
#include <Copies/BodyClaimRule.h>
#include <Copies/CopyReferee.h>
#include <Copies/CopyRegistry.h>
#include <Copies/CorpseGround.h>
#include <Copies/FallStop.h>
#include <Copies/FrameStartSwitchOff.h>
#include <Copies/StanceRule.h>

#include <Actor.h>
#include <Games/ActorExtension.h>
#include <PlayerCharacter.h>
#include <BSAnimationGraphManager.h>
#include <Components/BGSBipedObjectForm.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESObjectARMO.h>
#include <Forms/TESNPC.h>
#include <NetImmerse/NiNode.h>
#include <NetImmerse/NiTransform.h>
#include <NetImmerse/NiGlm.h>
#include <NetImmerse/NiLayout.h>
#include <NetImmerse/NiRead.h>

#include <glm/gtc/quaternion.hpp>

#include <Helpers/PatchCheck.h>
#include <Helpers/PerfScope.h>
#include <Helpers/ReadableMemory.h>
#include <Helpers/FiniteVector.h>
#include <Helpers/Throttle.h>
#ifndef SKYRIMVR
#include <Camera/CameraView.h>
#endif

#include <atomic>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <tlhelp32.h>
#include <cwctype>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <vector>

// NetImmerse objects are read through raw offsets (NiLayout).
namespace
{
using NiLayout::kChildCountOffset;
using NiLayout::kChildrenOffset;
using NiLayout::kChildSlotsOffset;
using NiLayout::kLocalOffset;
using NiLayout::kNameOffset;
using NiLayout::kNiAVObjectSize;
using NiLayout::kParentOffset;
using NiLayout::kWorldOffset;
// NiAVObject::worldBound, a centre and a radius. On VR it is at 0xE4: 0xB0, where SE keeps it, is previousWorld.
// Read only through ReadWorldBound, which refuses anything not the size and place of a weapon.
constexpr uint32_t kWorldBoundOffset = 0xE4;

constexpr uint32_t kVTableGetRttiSlot = 2; // NiObject::GetRTTI

// BSFlattenedBoneTree: the skeleton keeps a flat array of every bone; flattened-away bones (fingers, face) only exist there.
#ifdef SKYRIMVR
// As measured on SkyrimVR 1.4.15 by TiltedEvolutionVR.
constexpr uint32_t kTreeBoneArray = 0x158;
#else
// As measured on 1.7.104, where the count sits just before the array.
constexpr uint32_t kTreeBoneArray = 0x130;
constexpr uint32_t kTreeBoneCount = 0x128;
#endif
constexpr uint32_t kBoneEntrySize = 0x80;
constexpr uint32_t kBoneEntryLocal = 0x00;
constexpr uint32_t kBoneEntryWorld = 0x34;
constexpr uint32_t kBoneEntryIndices = 0x68; // four int16, one of them the parent index
constexpr uint32_t kBoneEntryNode = 0x70;    // the bone's node, null when it was flattened away
constexpr uint32_t kMaxBones = 1024;

// PlayerCharacter's headset node (same measurement), checked by name before use.
constexpr uint32_t kHmdNodeOffset = 0x570;

constexpr std::array<const char*, VRPose::kBoneCount> kBoneNames{
    "NPC Spine1 [Spn1]",   "NPC Spine2 [Spn2]",   "NPC Neck [Neck]",       "NPC Head [Head]",
    "NPC L Clavicle [LClv]", "NPC L UpperArm [LUar]", "NPC L Forearm [LLar]", "NPC L Hand [LHnd]",
    "NPC R Clavicle [RClv]", "NPC R UpperArm [RUar]", "NPC R Forearm [RLar]", "NPC R Hand [RHnd]",
    // Lower body (VRPose::HasLegs). The pelvis hangs off NPC COM, beside the spine, so it is searched from the root.
    "NPC Pelvis [Pelv]",   "NPC L Thigh [LThg]",  "NPC L Calf [LClf]",     "NPC L Foot [Lft ]",
    "NPC R Thigh [RThg]",  "NPC R Calf [RClf]",   "NPC R Foot [Rft ]",
};

// Parent bone index for each entry of kBoneNames (-1: searched under "NPC Root [Root]").
constexpr std::array<int8_t, VRPose::kBoneCount> kBoneParents{-1, 0, 1, 2, 1, 4, 5, 6, 1, 8, 9, 10, -1, 12, 13, 14, 12, 16, 17};

// Where a weapon hangs, the left slot's item then the right slot's (VRPose::HasWeapons).
// Both are searched below the forearm, because the shield node hangs off its twist bone, not the hand.
constexpr std::array<const char*, 2> kAttachNames{"SHIELD", "WEAPON"};
constexpr std::array<const char*, 2> kHandNames{"NPC L Hand [LHnd]", "NPC R Hand [RHnd]"};
// The magic nodes a readied spell's art hangs from, left and right.
constexpr std::array<const char*, 2> kMagicNodeNames{"NPC L MagicNode [LMag]", "NPC R MagicNode [RMag]"};

/**
 * The equip slot whose item a hand holds, which is also its attach node's index in kAttachNames: 0 the left slot (SHIELD), 1 the right one (WEAPON).
 * Left-handed, the game hangs the right slot's weapon off the left hand and the left slot's shield off the right one; the hands and the body stay on their sides.
 *
 * @param aHandSide The hand, 0 left, 1 right.
 * @param aLeftHanded True when that player plays left-handed.
 * @return The slot, 0 or 1.
 */
constexpr size_t SlotHeldBy(const size_t aHandSide, const bool aLeftHanded) noexcept
{
    return aLeftHanded ? 1 - aHandSide : aHandSide;
}

// PlayerCharacter's first-person hands, left then right: VR_NODE_DATA::NPCLHnd and NPCRHnd in CommonLibVR-NG.
// Not measured here, so FirstPersonHand checks each by name before use.
constexpr std::array<uint32_t, 2> kFirstPersonHandOffsets{0x590, 0x598};

using BoneNodes = std::array<void*, VRPose::kBoneCount>;

using NiRead::At;
using NiRead::AsNode;
using NiRead::ChildSlots;
using NiRead::ChildSlotsOf;
using NiRead::GetName;

/**
 * Find the node one entry of a raw bone array points to.
 *
 * @param apEntry The bone's entry, as the game keeps it.
 * @return The bone's node, or null when the bone was flattened away.
 */
void* NodeOfEntry(const uint8_t* apEntry) noexcept
{
    void* pNode = nullptr;
    std::memcpy(&pNode, apEntry + kBoneEntryNode, sizeof(pNode));
    return pNode;
}

/**
 * Call a visitor, and say whether the walk goes on.
 * A visitor that returns nothing never stops it; one that returns a bool stops it with false.
 *
 * @param aVisit The visitor.
 * @param aArguments What the visitor is called with: the object, and for some walks its node.
 * @return False when the visitor asked to stop.
 */
template <class TVisit, class... TArguments> bool VisitGoesOn(TVisit& aVisit, TArguments... aArguments) noexcept
{
    if constexpr (std::is_same_v<std::invoke_result_t<TVisit&, TArguments...>, bool>)
        return aVisit(aArguments...);
    else
    {
        aVisit(aArguments...);
        return true;
    }
}

/**
 * Call a visitor on each child of a node, in slot order, skipping empty slots.
 *
 * @param apNode A node, as AsNode gives it.
 * @param aVisit Called with each child; it may return false to stop before the next one.
 * @return False when the visitor stopped it, true when every child was visited.
 */
template <class TVisit> bool ForEachChild(void* apNode, TVisit&& aVisit) noexcept
{
    const ChildSlots cChildren = ChildSlotsOf(apNode);
    for (uint16_t i = 0; cChildren.pSlots && i < cChildren.Count; ++i)
        if (cChildren.pSlots[i] && !VisitGoesOn(aVisit, cChildren.pSlots[i]))
            return false;
    return true;
}

/**
 * Visit a tree of nodes breadth first: the root, then its children, then theirs, each in slot order.
 * A visitor that takes one object is called before the walk asks the object for its node.
 * A visitor that takes the object and its node (null for one that is not a node) gets the node the walk asked for, so it need not ask again.
 *
 * @param apRoot The tree's root; null visits nothing.
 * @param aMaxObjects The most objects visited, so that a broken tree cannot keep the walk going.
 * @param aVisit Called with each object; it may return false to end the walk at once.
 */
template <class TVisit> void VisitTree(void* apRoot, const size_t aMaxObjects, TVisit&& aVisit) noexcept
{
    if (!apRoot)
        return;

    TiltedPhoques::Vector<void*> queue;
    queue.push_back(apRoot);
    for (size_t head = 0; head < queue.size() && head < aMaxObjects; ++head)
    {
        void* pObject = queue[head];
        void* pNode = nullptr;
        if constexpr (std::is_invocable_v<TVisit&, void*, void*>)
        {
            pNode = AsNode(pObject);
            if (!VisitGoesOn(aVisit, pObject, pNode))
                return;
        }
        else
        {
            if (!VisitGoesOn(aVisit, pObject))
                return;
            pNode = AsNode(pObject);
        }
        if (pNode)
            ForEachChild(pNode, [&queue](void* pChild) { queue.push_back(pChild); });
    }
}

/**
 * Visit a tree of nodes as VisitTree does with a visitor that takes one object, but not its root.
 * The root still counts towards the limit, as the walk passes through it.
 *
 * @param apRoot The tree's root; null visits nothing.
 * @param aMaxObjects The most objects walked through, the root included.
 * @param aVisit Called with each object below the root; it may return false to end the walk at once.
 */
template <class TVisit> void VisitBelow(void* apRoot, const size_t aMaxObjects, TVisit&& aVisit) noexcept
{
    bool atRoot = true;
    VisitTree(apRoot, aMaxObjects, [&](void* pObject) { return std::exchange(atRoot, false) || VisitGoesOn(aVisit, pObject); });
}

/**
 * Find the shallowest node below a start node with this name, breadth first.
 * Physics armour (SMP/3BA) carries its own copies of skeleton nodes like "NPC L Hand", deeper down.
 *
 * @param apStart Where the search starts; the start itself is not a match.
 * @param acpName The name, in any case.
 * @return The node, or null when none below has that name.
 */
void* FindShallowest(void* apStart, const char* acpName) noexcept
{
    void* pFound = nullptr;
    VisitBelow(apStart, 8192, [&](void* pObject) {
        const char* pName = GetName(pObject);
        if (!pName || _stricmp(pName, acpName) != 0)
            return true;
        pFound = pObject;
        return false;
    });
    return pFound;
}

/**
 * Find the first object of a game class in a tree, depth first, at most eight levels down.
 *
 * @param apStart Where the search starts; the start itself can match.
 * @param acpRttiName The class's name as the game's type information gives it.
 * @param aDepth How deep the search already is.
 * @return The object, or null when none has that class.
 */
void* FindByRtti(void* apStart, const char* acpRttiName, uint32_t aDepth = 0) noexcept
{
    if (!apStart || aDepth > 8)
        return nullptr;

    using TGetRtti = const char**(__fastcall*)(void*);
    auto** ppVTable = *static_cast<void***>(apStart);
    const char** ppRtti = static_cast<TGetRtti>(ppVTable[kVTableGetRttiSlot])(apStart);
    if (ppRtti && ppRtti[0] && std::strcmp(ppRtti[0], acpRttiName) == 0)
        return apStart;

    void* pNode = AsNode(apStart);
    if (!pNode)
        return nullptr;

    void* pFound = nullptr;
    ForEachChild(pNode, [&](void* pChild) {
        pFound = FindByRtti(pChild, acpRttiName, aDepth + 1);
        return pFound == nullptr;
    });
    return pFound;
}

/**
 * Tell whether an object is a particle system, whose particles may live in world space and so must not be moved with its parent.
 *
 * @param apObject The object.
 * @return True for any of the game's particle system classes.
 */
bool IsParticleSystem(void* apObject) noexcept
{
    using TGetRtti = const char**(__fastcall*)(void*);
    auto** ppVTable = *static_cast<void***>(apObject);
    const char** ppRtti = static_cast<TGetRtti>(ppVTable[kVTableGetRttiSlot])(apObject);
    return ppRtti && ppRtti[0] && std::strstr(ppRtti[0], "ParticleSystem") != nullptr;
}

// The skeleton root below the actor's 3D: every bone hangs off it, and its world scale is the body's size.
void* FindSkeletonRoot(void* apRoot) noexcept
{
    void* pSkeletonRoot = FindShallowest(apRoot, "NPC Root [Root]");
    return pSkeletonRoot ? pSkeletonRoot : apRoot;
}

// The upper body is required; the legs are optional (a skeleton without them is posed above the waist only).
bool FindBones(void* apRoot, BoneNodes& aNodes, bool* apLegsFound = nullptr) noexcept
{
    aNodes.fill(nullptr);

    void* pSkeletonRoot = FindShallowest(apRoot, "NPC Root [Root]");
    if (!pSkeletonRoot)
        pSkeletonRoot = apRoot;

    bool legsFound = true;
    // Each bone is searched inside the bone found for its parent, so only the real chain matches.
    for (uint32_t i = 0; i < VRPose::kBoneCount; ++i)
    {
        void* pSearchFrom = kBoneParents[i] < 0 ? pSkeletonRoot : aNodes[kBoneParents[i]];
        aNodes[i] = pSearchFrom ? FindShallowest(pSearchFrom, kBoneNames[i]) : nullptr;
        if (aNodes[i])
            continue;
        if (i < VRPose::kUpperBoneCount)
            return false;
        legsFound = false;
    }
    if (apLegsFound)
        *apLegsFound = legsFound;
    return true;
}

// Whether a full body tracking plugin is loaded (SkyrimVR FBT, Nexus 185070, or any module named like "fbt"/"fullbody").
// Legs are sent only then: otherwise they follow the walk animation on both sides anyway.
// Checked every 5 s.
bool FullBodyTrackingActive() noexcept
{
    static std::chrono::steady_clock::time_point s_nextCheck;
    static bool s_active = false;
    static std::string s_module;
    const auto now = std::chrono::steady_clock::now();
    if (now < s_nextCheck)
        return s_active;
    s_nextCheck = now + std::chrono::seconds(5);

    bool active = false;
    std::string matched;
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (hSnapshot != INVALID_HANDLE_VALUE)
    {
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL ok = Module32FirstW(hSnapshot, &entry); ok && !active; ok = Module32NextW(hSnapshot, &entry))
        {
            std::string name;
            for (const wchar_t* p = entry.szModule; *p; ++p)
                name += *p < 128 ? static_cast<char>(std::towlower(*p)) : '?';
            if (name.rfind("skyrimtogether", 0) == 0)
                continue;
            if (name.find("fbt") != std::string::npos || name.find("fullbody") != std::string::npos)
            {
                active = true;
                matched = name;
            }
        }
        CloseHandle(hSnapshot);
    }

    if (active != s_active)
    {
        if (active)
            spdlog::info("VRBodySync: full body tracking plugin '{}' is loaded, the legs are sent with the pose", matched);
        else
            spdlog::info("VRBodySync: full body tracking plugin '{}' is gone, the legs are no longer sent", s_module);
    }
    s_active = active;
    if (active)
        s_module = matched;
    return active;
}

// Defined further down, with the rig.
uint8_t* GetBoneArray(void* apTree, uint32_t& aOutCount) noexcept;
uint8_t* FindBoneEntry(uint8_t* apArray, uint32_t aCount, void* apNode) noexcept;

// The flattened bone array of a skeleton and which of an entry's four indices is its parent.
struct BoneArrayInfo
{
    void* pTree = nullptr;
    uint8_t* pArray = nullptr;
    uint32_t Count = 0;
    int ParentField = -1;
};

int16_t ReadEntryIndex(const uint8_t* apEntry, int aField) noexcept
{
    return *reinterpret_cast<const int16_t*>(apEntry + kBoneEntryIndices + aField * sizeof(int16_t));
}

// Whether following one index field up from an entry reaches an index within that many hops.
bool LeadsUpTo(const BoneArrayInfo& acInfo, const uint8_t* apEntry, const int16_t aAncestor, const int aField, const int aHops) noexcept
{
    for (int hop = 0; hop < aHops; ++hop)
    {
        const int16_t cParent = ReadEntryIndex(apEntry, aField);
        if (cParent == aAncestor)
            return true;
        if (cParent < 0 || static_cast<uint32_t>(cParent) >= acInfo.Count)
            return false;
        apEntry = acInfo.pArray + cParent * kBoneEntrySize;
    }
    return false;
}

BoneArrayInfo ResolveBoneArray(void* apRoot, const BoneNodes& acNodes, bool aLog) noexcept
{
    BoneArrayInfo info;
    info.pTree = FindByRtti(apRoot, "BSFlattenedBoneTree");
    info.pArray = GetBoneArray(info.pTree, info.Count);

    // The parent index is the one that maps the left forearm to the upper arm and the hand to the forearm.
    // Some skeletons put twist bones between them, so a longer way up is tried only when no field does it directly.
    const uint8_t* pUpper = FindBoneEntry(info.pArray, info.Count, acNodes[VRPose::kLeftUpperArm]);
    const uint8_t* pFore = FindBoneEntry(info.pArray, info.Count, acNodes[VRPose::kLeftForearm]);
    const uint8_t* pHand = FindBoneEntry(info.pArray, info.Count, acNodes[VRPose::kLeftHand]);
    if (pUpper && pFore && pHand)
    {
        const auto indexOf = [&info](const uint8_t* apEntry) { return static_cast<int16_t>((apEntry - info.pArray) / kBoneEntrySize); };
        for (int hops = 1; hops <= 3 && info.ParentField < 0; ++hops)
            for (int field = 0; field < 4 && info.ParentField < 0; ++field)
                if (LeadsUpTo(info, pFore, indexOf(pUpper), field, hops) && LeadsUpTo(info, pHand, indexOf(pFore), field, hops))
                    info.ParentField = field;
    }

    if (!info.pArray || info.ParentField < 0)
    {
        // Nodes alone still pose the body and anything attached; flattened bones (fingers, face) then lag behind.
        if (aLog)
            spdlog::warn("VRBodySync: no usable flattened bone array under root {} (count {}, parent field {})", apRoot, info.Count, info.ParentField);
        info = BoneArrayInfo{};
    }
    return info;
}

static_assert(FingerChains::kFingers == VRPose::kFingersPerHand && FingerChains::kBonesPerFinger == VRPose::kBonesPerFinger);

/** The finger bones of one hand, as entries of a skeleton's flattened bone array (FingerChains). */
struct HandFingers
{
    // Five fingers of three bones, thumb first.
    std::array<uint8_t*, VRPose::kFingersPerHand * VRPose::kBonesPerFinger> Bones{};
    // For each finger, every entry from just below the hand to its last bone, helpers included; null past the end.
    std::array<std::array<uint8_t*, FingerChains::kMaxPath>, VRPose::kFingersPerHand> Paths{};
};

/**
 * Read a skeleton's flattened bone array as the finger search sees it: each entry's parent, and whether it sits on its parent as a helper.
 *
 * @param acInfo The flattened bone array and its parent field; usable.
 * @return One entry per bone, in the array's order.
 */
std::vector<FingerChains::Entry> ReadFingerSearchEntries(const BoneArrayInfo& acInfo) noexcept
{
    std::vector<FingerChains::Entry> entries(acInfo.Count);
    for (uint32_t i = 0; i < acInfo.Count; ++i)
    {
        const uint8_t* pEntry = acInfo.pArray + i * kBoneEntrySize;
        const glm::vec3 cOffset = ToGlm(reinterpret_cast<const NiTransform*>(pEntry + kBoneEntryLocal)->translate);
        entries[i] = FingerChains::Entry{ReadEntryIndex(pEntry, acInfo.ParentField), FingerChains::SitsOnParent(cOffset.x, cOffset.y, cOffset.z)};
    }
    return entries;
}

/**
 * Find the finger bones of one hand in a skeleton's flattened bone array, looking through helper bones such as XPMSE's CME nodes.
 *
 * @param acInfo The flattened bone array and its parent field.
 * @param apHandEntry The hand's entry; null finds nothing.
 * @param aOut Receives the fingers when they are found; emptied otherwise.
 * @return What the search found below the hand: Found() says whether the fingers are usable, the rest is for the log.
 */
FingerChains::Hand FindFingers(const BoneArrayInfo& acInfo, const uint8_t* apHandEntry, HandFingers& aOut) noexcept
{
    aOut = HandFingers{};
    if (!acInfo.pArray || !apHandEntry || acInfo.ParentField < 0)
        return FingerChains::Hand{};
    const auto cHandIndex = static_cast<int16_t>((apHandEntry - acInfo.pArray) / kBoneEntrySize);
    const FingerChains::Hand cHand = FingerChains::FindFingers(ReadFingerSearchEntries(acInfo), cHandIndex);
    if (!cHand.Found())
        return cHand;
    const auto entryAt = [&acInfo](const int16_t aIndex) { return aIndex == FingerChains::kNone ? nullptr : acInfo.pArray + aIndex * kBoneEntrySize; };
    for (size_t i = 0; i < aOut.Bones.size(); ++i)
        aOut.Bones[i] = entryAt(cHand.Bones[i]);
    for (size_t f = 0; f < aOut.Paths.size(); ++f)
        for (size_t i = 0; i < FingerChains::kMaxPath; ++i)
            aOut.Paths[f][i] = entryAt(cHand.Paths[f][i]);
    return cHand;
}

/**
 * Describe what the finger search found below both hands, for a log line.
 *
 * @param acLeft What it found below the left hand.
 * @param acRight What it found below the right hand.
 * @return "chains of three bones below the hands: left N, right M; helper bones looked through: K".
 */
std::string DescribeFingerSearch(const FingerChains::Hand& acLeft, const FingerChains::Hand& acRight) noexcept
{
    return fmt::format("chains of three bones below the hands: left {}, right {}; helper bones looked through: {}", acLeft.Chains, acRight.Chains,
                       acLeft.HelpersPassed + acRight.HelpersPassed);
}

/**
 * Read each finger bone's rotation relative to the bone before it (the hand for a finger's first), from the rendered (world) transforms.
 * A helper bone between two finger bones turns nothing, so it drops out, and a skeleton with helpers sends what one without them does.
 *
 * @param acFingers The hand's finger bones.
 * @param acHandWorld The hand's world rotation.
 * @param apOut Receives the five fingers' three rotations each, thumb first.
 */
void ReadFingerRotations(const HandFingers& acFingers, const glm::mat3& acHandWorld, glm::quat* apOut) noexcept
{
    for (size_t f = 0; f < VRPose::kFingersPerHand; ++f)
    {
        glm::mat3 parent = acHandWorld;
        for (size_t k = 0; k < VRPose::kBonesPerFinger; ++k)
        {
            const uint8_t* pEntry = acFingers.Bones[f * VRPose::kBonesPerFinger + k];
            const glm::mat3 world = ToGlm(reinterpret_cast<const NiTransform*>(pEntry + kBoneEntryWorld)->rotate);
            apOut[f * VRPose::kBonesPerFinger + k] = glm::normalize(glm::quat_cast(glm::transpose(parent) * world));
            parent = world;
        }
    }
}

struct RemotePose
{
    // The whole pose is a position and nothing else (see VRPose::NoBones): a skeleton the bone search cannot read.
    bool NoBones = false;
    bool HasLegs = false;
    std::array<glm::quat, VRPose::kBoneCount> Bones{};
    // Kept from the last update that carried them (see VRPose::HasFingers).
    bool HasFingers = false;
    std::array<glm::quat, VRPose::kFingerBoneCount> Fingers{};
    // Kept from the last update that carried it (see VRPose::HasScale).
    bool HasScale = false;
    float RootScale = 1.f;
    // Only for a dead body being moved (see VRPose::HasRootPosition).
    // Not kept, so when the sender stops the body goes back to its own ragdoll.
    bool HasRootPosition = false;
    glm::vec3 RootPosition{};
    // Where the sender's hips are relative to its root (see VRPose::HasHips).
    // Not kept, so when the sender's trackers stop driving the legs the body goes back to its own animation.
    bool HasHips = false;
    glm::vec3 HipOffset{};
    // The owner's own hand positions relative to its root (see VRPose::HasHandCheck).
    // ReachHands puts the copy's hands there, and the hand measurement compares against them.
    bool HasHandCheck = false;
    glm::vec3 HandOffsets[2]{};
    // Where the owner's weapons are held relative to its hands, left hand then right (see VRPose::HasWeapons).
    // Kept from the last update that carried them; PlaceWeapons puts the copy's weapons there.
    bool HasWeapons = false;
    bool LeftHanded = false; // which slot's item each hand holds (SlotHeldBy)
    std::array<bool, 2> WeaponHeld{};
    std::array<glm::quat, 2> WeaponRotation{};
    std::array<glm::vec3, 2> WeaponOffset{};
    // Where the owner's held spells go (see VRPose::HasSpellAim).
    // Not kept, so a copy's spell goes back to following its body when the owner stops sending.
    bool HasSpellAim = false;
    float SpellAim[2]{};
    // The moment of its owner's game this pose is of, on the server's clock, for the sync audit (BodyAudit).
    double ShownTick = 0.0;
};

std::shared_mutex s_posesLock;
TiltedPhoques::Map<uint32_t, RemotePose> s_poses;

/**
 * Sum up the direct children of one node: how many slots the array holds (high 16 bits) and how many are filled (low 16 bits).
 * Plain reads with no virtual call and no VirtualQuery, so it is cheap enough to run every frame.
 * It notices something attached below a bone, which the cached descendant list cannot see.
 *
 * @param apChildOwner The node; null gives 0.
 * @return The slots and filled count; only the slot count when the node has no array.
 */
uint32_t ChildFingerprintOf(void* apChildOwner) noexcept
{
    if (!apChildOwner)
        return 0;

    const ChildSlots cChildren = ChildSlotsOf(apChildOwner);
    if (!cChildren.pSlots)
        return cChildren.Count;

    uint32_t filled = 0;
    for (uint16_t i = 0; i < cChildren.Count; ++i)
        filled += cChildren.pSlots[i] != nullptr;

    return (static_cast<uint32_t>(cChildren.Count) << 16) | filled;
}

/**
 * A bone as the renderer sees it: its node, its slot in the flattened bone array, or both.
 *
 * NodeVTable and EntryNode record what the pointers pointed at when the skeleton was resolved.
 * Skyrim gives freed node memory straight to new objects, so a rebuilt 3D can reuse the same addresses.
 * When either changes, the skeleton is gone and nothing may be written through these pointers.
 */
struct RigBone
{
    void* pNode = nullptr;
    uint8_t* pEntry = nullptr;
    void* NodeVTable = nullptr;
    void* EntryNode = nullptr;
    // The node under which children hang, and what hung there when the skeleton was resolved.
    void* pChildOwner = nullptr;
    uint32_t ChildFingerprint = 0;

    [[nodiscard]] bool IsIntact() const noexcept
    {
        if (pNode && *static_cast<void**>(pNode) != NodeVTable)
            return false;
        return !pEntry || NodeOfEntry(pEntry) == EntryNode;
    }

    [[nodiscard]] bool ChildrenUnchanged() const noexcept
    {
        return ChildFingerprintOf(pChildOwner) == ChildFingerprint;
    }

    [[nodiscard]] const NiTransform& World() const noexcept
    {
        return pNode ? At<NiTransform>(pNode, kWorldOffset) : *reinterpret_cast<NiTransform*>(pEntry + kBoneEntryWorld);
    }

    [[nodiscard]] const NiTransform& Local() const noexcept
    {
        return pNode ? At<NiTransform>(pNode, kLocalOffset) : *reinterpret_cast<NiTransform*>(pEntry + kBoneEntryLocal);
    }

    void WriteWorld(const NiTransform& acWorld) const noexcept
    {
        if (pNode)
            At<NiTransform>(pNode, kWorldOffset) = acWorld;
        if (pEntry)
            *reinterpret_cast<NiTransform*>(pEntry + kBoneEntryWorld) = acWorld;
    }

    /**
     * Add this bone's world transforms, as they are now, to what is written again after the game's next update of the copy.
     *
     * @param aWrites Where they go: the node's, checked against its vtable, and the flattened bone's, checked against its tree's array.
     * @param apArraySlot Where the flattened bone tree keeps its array.
     * @param apArray The array the tree held when the pose was written.
     */
    void KeepWorld(PoseReplay::Writes& aWrites, void* const* apArraySlot, void* apArray) const noexcept
    {
        if (pNode)
        {
            NiTransform& world = At<NiTransform>(pNode, kWorldOffset);
            aWrites.push_back({&world, world, static_cast<void* const*>(pNode), NodeVTable});
        }
        if (pEntry && apArraySlot)
        {
            auto* pWorld = reinterpret_cast<NiTransform*>(pEntry + kBoneEntryWorld);
            aWrites.push_back({pWorld, *pWorld, apArraySlot, apArray});
        }
    }

    void WriteLocal(const NiTransform& acLocal) const noexcept
    {
        if (pNode)
            At<NiTransform>(pNode, kLocalOffset) = acLocal;
        if (pEntry)
            *reinterpret_cast<NiTransform*>(pEntry + kBoneEntryLocal) = acLocal;
    }
};

RigBone MakeRigBone(void* apNode, uint8_t* apEntry) noexcept
{
    RigBone bone{apNode, apEntry};
    if (apNode)
    {
        bone.NodeVTable = *static_cast<void**>(apNode);
        bone.pChildOwner = AsNode(apNode);
        bone.ChildFingerprint = ChildFingerprintOf(bone.pChildOwner);
    }
    if (apEntry)
        bone.EntryNode = NodeOfEntry(apEntry);
    return bone;
}

/**
 * Pose the fingers below an already posed hand: each finger bone turns as sent, relative to the bone before it.
 * Each finger's entries are walked from the hand down, so a helper bone between two finger bones follows its parent with its own local transform, its scale included.
 * Every bone's world follows its parent's, keeping its own local offset; a finger bone keeps its world scale.
 * A finger bone can have a node of its own (XPMSE's do), and the game then draws the finger from the node, so both are written.
 *
 * @param acFingers The hand's finger bones, with the helpers on the way to them.
 * @param acHandWorld The hand's world transform, as just posed.
 * @param apRotations The five fingers' three rotations each, thumb first, relative to the bone before.
 */
void WriteFingerRotations(const HandFingers& acFingers, const NiTransform& acHandWorld, const glm::quat* apRotations) noexcept
{
    for (size_t f = 0; f < VRPose::kFingersPerHand; ++f)
    {
        NiTransform parent = acHandWorld;
        glm::mat3 boneBefore = ToGlm(acHandWorld.rotate);
        size_t k = 0;
        for (uint8_t* pEntry : acFingers.Paths[f])
        {
            if (!pEntry || k == VRPose::kBonesPerFinger)
                break;
            const RigBone cBone{NodeOfEntry(pEntry), pEntry};
            NiTransform local = cBone.Local();
            NiTransform world = cBone.World();
            const glm::mat3 parentRotation = ToGlm(parent.rotate);
            if (pEntry == acFingers.Bones[f * VRPose::kBonesPerFinger + k])
            {
                const glm::mat3 cWorldRotation = boneBefore * glm::mat3_cast(apRotations[f * VRPose::kBonesPerFinger + k]);
                local.rotate = FromGlm(glm::transpose(parentRotation) * cWorldRotation);
                cBone.WriteLocal(local);
                world.rotate = FromGlm(cWorldRotation);
                boneBefore = cWorldRotation;
                ++k;
            }
            else
            {
                world.rotate = FromGlm(parentRotation * ToGlm(local.rotate));
                world.scale = parent.scale * local.scale;
            }
            world.translate = FromGlm(ToGlm(parent.translate) + parentRotation * (ToGlm(local.translate) * parent.scale));
            cBone.WriteWorld(world);
            parent = world;
        }
    }
}

// The two-sided finger arrays (Fingers, FingersFound) hold the left hand first, then the right.
// Not VRPose::kLeftHand and kRightHand, which are the hand bones' places in the skeleton.
constexpr size_t kLeftSide = 0;
constexpr size_t kRightSide = 1;

/**
 * The skeleton of one remote player, resolved once per 3D.
 */
struct Rig
{
    void* pRoot = nullptr;
    std::array<RigBone, VRPose::kBoneCount> Bones{};
    // Everything below each posed bone (nodes and flattened bones), the posed bones further down the chain included.
    std::array<std::vector<RigBone>, VRPose::kBoneCount> Descendants{};
    // Every node and flattened bone of the skeleton, each once, for the whole-body offset in PoseActor.
    // Empty when the skeleton root was not found.
    std::vector<RigBone> Body;
    // One node of the body, for RebuildStanceFromAnimation.
    struct StanceBone
    {
        RigBone Bone;
        // Its parent's place in StanceNodes; -1 when the parent is not one of them (it is then not rebuilt).
        int32_t Parent = -1;
        // True for a skeleton bone (IsSkeletonBone), a weapon attach node and every node above one, which are placed from their local transforms (MarkAnimatedStanceNodes).
        // Any other node (a physics bone of a skirt, a cloak or a tail, a sheathed weapon) only moves along with its parent.
        bool Animated = true;
    };
    // The body's nodes for RebuildStanceFromAnimation, in Body's order, each parent before its children.
    std::vector<StanceBone> StanceNodes;
    // The body's flattened bones that have no node, each with its parent's flattened bone.
    std::vector<std::pair<RigBone, uint8_t*>> StanceEntries;
    // The weapon attach nodes ("SHIELD" left, "WEAPON" right) and everything below them, for PlaceWeapons.
    // Empty on a side that has none.
    std::array<RigBone, 2> Attach{};
    std::array<std::vector<RigBone>, 2> AttachBelow{};
    // The magic nodes (left, right) a readied spell's art hangs from, for PlaceHeldObjects; empty on a side that has none.
    std::array<RigBone, 2> Magic{};
    // Finger entries below each hand (left, right); found only when the flattened array is usable.
    std::array<HandFingers, 2> Fingers{};
    std::array<bool, 2> FingersFound{};
    // "NPC Root [Root]": its local scale is set to the sender's body size.
    RigBone SkeletonRoot{};
    // The flattened bone tree and its array, so a kept pose writes a flattened bone again only while the tree still holds that array.
    void* pBoneTree = nullptr;
    uint8_t* pBoneArray = nullptr;
    std::chrono::steady_clock::time_point RetryAt{};
    // Re-resolving after an attach is rate limited.
    // Otherwise an effect that attaches every frame would rebuild the skeleton every frame.
    std::chrono::steady_clock::time_point RestructureAt{};
    bool Valid = false;
    // Whether it was in view at the last frame end: once in view, it leaves only well past the cone's edge.
    bool InView = false;
    // TEMPORARY (PoseKeepDiag): where a frame end last left the pelvis, and which frame end that was.
    glm::vec3 PelvisLeft{};
    uint64_t PelvisLeftAt = 0;
    // The last pose written: the moment of its owner's game it is of, whether it drives the legs, and which frame end wrote it, for the sync audit (TellAuditOfDrawnCopy).
    double PosedTick = 0.0;
    bool PosedLegs = false;
    uint64_t PosedAt = 0;
};

std::unordered_map<uint32_t, Rig> s_rigs; // frame end only

/**
 * Find the node one bone of a raw bone array points to.
 *
 * @param apArray The bone array, as the game keeps it.
 * @param aIndex Which bone, counted from 0.
 * @return The bone's node, or null when the bone has none.
 */
void* GetBoneNode(const uint8_t* apArray, uint32_t aIndex) noexcept
{
    return NodeOfEntry(apArray + static_cast<size_t>(aIndex) * kBoneEntrySize);
}

/**
 * Check if a bone array really holds as many bones as its count says, before reading through it.
 * The count must be between 1 and kMaxBones, the whole array readable, and every bone's node readable or absent.
 *
 * @param apArray The bone array, as the game keeps it.
 * @param aCount How many bones the game says it holds.
 * @return True when the array can be read safely with that count.
 */
bool IsPlausibleBoneCount(const uint8_t* apArray, uint32_t aCount) noexcept
{
    if (aCount == 0 || aCount > kMaxBones)
        return false;

    const size_t arraySize = static_cast<size_t>(aCount) * kBoneEntrySize;
    if (!ReadableMemory::IsReadable(apArray, arraySize))
        return false;

    for (uint32_t i = 0; i < aCount; ++i)
    {
        void* pNode = GetBoneNode(apArray, i);
        if (pNode && !ReadableMemory::IsReadable(pNode, kNiAVObjectSize))
            return false;
    }
    return true;
}

uint8_t* GetBoneArray(void* apTree, uint32_t& aOutCount) noexcept
{
    ReadableMemory::CacheScope regions; // a few hundred readability questions, almost all about the same few regions
    aOutCount = 0;
    if (!apTree || !ReadableMemory::IsReadable(static_cast<uint8_t*>(apTree) + kTreeBoneArray, sizeof(void*)))
        return nullptr;

    auto* pArray = At<uint8_t*>(apTree, kTreeBoneArray);
    if (!ReadableMemory::IsReadable(pArray, kBoneEntrySize))
        return nullptr;

#ifdef SKYRIMVR
    // The count sits near the array pointer at an offset that is not measured.
    for (uint32_t offset = kChildrenOffset + 0x18; offset <= kTreeBoneArray + 0x20; offset += sizeof(uint32_t))
    {
        const uint32_t candidate = At<uint32_t>(apTree, offset);
        if (IsPlausibleBoneCount(pArray, candidate))
        {
            aOutCount = candidate;
            return pArray;
        }
    }
    return nullptr;
#else
    const uint32_t count = At<uint32_t>(apTree, kTreeBoneCount);
    if (!IsPlausibleBoneCount(pArray, count))
        return nullptr;
    aOutCount = count;
    return pArray;
#endif
}

uint8_t* FindBoneEntry(uint8_t* apArray, uint32_t aCount, void* apNode) noexcept
{
    for (uint32_t i = 0; apArray && i < aCount; ++i)
        if (GetBoneNode(apArray, i) == apNode)
            return apArray + i * kBoneEntrySize;
    return nullptr;
}

/**
 * List every object below a node, depth first: each child, then everything below it, before the next child.
 *
 * @param apNode The node whose descendants are listed; not listed itself.
 * @param aOut Receives the descendants.
 * @param aDepth How deep the walk already is; it stops 64 levels down.
 */
void CollectNodeDescendants(void* apNode, std::vector<void*>& aOut, uint32_t aDepth = 0) noexcept
{
    void* pNode = aDepth < 64 ? AsNode(apNode) : nullptr;
    if (!pNode)
        return;

    ForEachChild(pNode, [&](void* pChild) {
        aOut.push_back(pChild);
        CollectNodeDescendants(pChild, aOut, aDepth + 1);
    });
}

#ifdef SKYRIMVR
/**
 * Whether a node is a bone of the skeleton itself, which the walk animation moves: its name starts with "NPC ".
 *
 * @param apNode The node.
 * @return True for a skeleton bone; false for a physics bone, a sheathed weapon's node or any other node added to the body.
 */
bool IsSkeletonBone(void* apNode) noexcept
{
    const char* pName = GetName(apNode);
    return pName && std::strncmp(pName, "NPC ", 4) == 0;
}

/**
 * Whether the walk animation's rebuild understands a rig's skeleton.
 * The body is built from the skeleton root down, so NPC Spine1, which carries the upper body, must hang below that root.
 * Without a flattened bone for Spine1, the flattened bones below it would be built from one that was not.
 * A rig it does not understand keeps the pose as it did before the rebuild existed, legs and all; logged once.
 *
 * @param acRig The rig, its Bones found.
 * @return True when the rebuild may run on it.
 */
bool StanceRebuildUnderstands(const Rig& acRig) noexcept
{
    constexpr uint32_t cMostWaistNodes = 16;
    const RigBone& cSpine = acRig.Bones[VRPose::kSpine1];
    const char* pWhy = nullptr;
    if (!cSpine.pEntry)
        pWhy = "NPC Spine1 has no flattened bone";
    else
    {
        void* pAt = At<void*>(cSpine.pNode, kParentOffset);
        for (uint32_t hops = 0; pAt && pAt != acRig.SkeletonRoot.pNode && hops < cMostWaistNodes; ++hops)
            pAt = At<void*>(pAt, kParentOffset);
        if (pAt != acRig.SkeletonRoot.pNode)
            pWhy = "NPC Spine1 does not hang below the skeleton root within a few nodes";
    }
    static bool s_logged = false;
    if (pWhy && !s_logged)
    {
        s_logged = true;
        spdlog::warn("VRBodySync: the walk animation's rebuild is off for a copy's skeleton: {}; its legs are left to the pose", pWhy);
    }
    return pWhy == nullptr;
}

/**
 * Mark which of a rig's stance nodes are built again from their local transforms: the skeleton's bones, the weapon attach nodes and every node above one.
 *
 * @param aRig The rig, its StanceNodes listed and its Attach nodes found.
 */
void MarkAnimatedStanceNodes(Rig& aRig) noexcept
{
    std::vector<int32_t> parents;
    std::vector<bool> bones;
    for (const Rig::StanceBone& cStance : aRig.StanceNodes)
    {
        parents.push_back(cStance.Parent);
        bones.push_back(IsSkeletonBone(cStance.Bone.pNode) || cStance.Bone.pNode == aRig.Attach[kLeftSide].pNode || cStance.Bone.pNode == aRig.Attach[kRightSide].pNode);
    }
    const std::vector<bool> cAnimated = StanceRule::WithEveryNodeAbove(parents, std::move(bones));
    for (size_t i = 0; i < aRig.StanceNodes.size(); ++i)
        aRig.StanceNodes[i].Animated = cAnimated[i];
}

/**
 * List the bones RebuildStanceFromAnimation builds again every frame end: everything in Rig::Body, particle systems left out.
 * Worked out once per 3D; left empty for a skeleton the rebuild does not understand.
 *
 * @param aRig The rig, its Bones, Body and Attach nodes already found.
 * @param aParentField Where a flattened bone keeps its parent's index (BoneArrayInfo::ParentField).
 * @param aCount How many flattened bones the array holds.
 */
void ListStanceBones(Rig& aRig, const int aParentField, const uint32_t aCount) noexcept
{
    if (!aRig.Bones[VRPose::kSpine1].pNode || !StanceRebuildUnderstands(aRig))
        return;

    std::unordered_map<const void*, int32_t> placeOf;
    for (const RigBone& bone : aRig.Body)
    {
        if (bone.pNode)
        {
            if (IsParticleSystem(bone.pNode))
                continue;
            const auto cParent = placeOf.find(At<void*>(bone.pNode, kParentOffset));
            placeOf.emplace(bone.pNode, static_cast<int32_t>(aRig.StanceNodes.size()));
            aRig.StanceNodes.push_back(Rig::StanceBone{bone, cParent != placeOf.end() ? cParent->second : -1});
            continue;
        }
        if (!bone.pEntry || aParentField < 0 || !aRig.pBoneArray)
            continue;
        const int16_t cParent = ReadEntryIndex(bone.pEntry, aParentField);
        if (cParent >= 0 && static_cast<uint32_t>(cParent) < aCount)
            aRig.StanceEntries.emplace_back(bone, aRig.pBoneArray + static_cast<uint32_t>(cParent) * kBoneEntrySize);
    }
    MarkAnimatedStanceNodes(aRig);
}
#endif

/**
 * Find a copy's bones under its 3D root: the posed bones, what hangs from each, the whole skeleton, the weapon attach nodes, the magic nodes and the fingers.
 *
 * @param apRoot The copy's 3D root.
 * @param aRig Filled in; Valid only when the bones were found.
 * @param aLog False to keep quiet about what was not found.
 * @return True when the rig can be posed.
 */
bool ResolveRig(void* apRoot, Rig& aRig, bool aLog = true) noexcept
{
    aRig = Rig{};
    aRig.pRoot = apRoot;
    aRig.SkeletonRoot = MakeRigBone(FindSkeletonRoot(apRoot), nullptr);

    BoneNodes nodes;
    if (!FindBones(apRoot, nodes))
        return false;

    const BoneArrayInfo arrayInfo = ResolveBoneArray(apRoot, nodes, aLog);
    aRig.pBoneTree = arrayInfo.pTree;
    aRig.pBoneArray = arrayInfo.pArray;
    uint8_t* pArray = arrayInfo.pArray;
    const uint32_t count = arrayInfo.Count;
    const int parentField = arrayInfo.ParentField;
    const auto readIndex = [](const uint8_t* apEntry, int aField) { return ReadEntryIndex(apEntry, aField); };

    std::unordered_map<void*, uint8_t*> entryByNode;
    for (uint32_t i = 0; i < count; ++i)
        if (void* pNode = GetBoneNode(pArray, i))
            entryByNode.emplace(pNode, pArray + i * kBoneEntrySize);

    const auto entryFor = [&entryByNode](void* apNode) -> uint8_t*
    {
        const auto it = entryByNode.find(apNode);
        return it == entryByNode.end() ? nullptr : it->second;
    };

    for (uint32_t bone = 0; bone < VRPose::kBoneCount; ++bone)
    {
        aRig.Bones[bone] = MakeRigBone(nodes[bone], entryFor(nodes[bone]));
        if (!nodes[bone])
            continue; // a leg bone this skeleton lacks; never posed

        // Nodes below the bone: weapon, shield, magic node and the next bones.
        std::vector<RigBone>& descendants = aRig.Descendants[bone];
        std::unordered_map<const uint8_t*, bool> entriesSeen;
        std::vector<void*> childNodes;
        CollectNodeDescendants(nodes[bone], childNodes);
        for (void* pChild : childNodes)
        {
            uint8_t* pEntry = entryFor(pChild);
            descendants.push_back(MakeRigBone(pChild, pEntry));
            if (pEntry)
                entriesSeen[pEntry] = true;
        }

        // Flattened bones below it (fingers, facial bones), found through each entry's parent chain.
        const uint8_t* pBoneEntry = aRig.Bones[bone].pEntry;
        for (uint32_t i = 0; pBoneEntry && i < count; ++i)
        {
            uint8_t* pEntry = pArray + i * kBoneEntrySize;
            if (pEntry == pBoneEntry || entriesSeen.count(pEntry))
                continue;

            int16_t walk = static_cast<int16_t>(i);
            for (uint32_t step = 0; step < 128; ++step)
            {
                walk = readIndex(pArray + static_cast<uint32_t>(walk) * kBoneEntrySize, parentField);
                if (walk < 0 || static_cast<uint32_t>(walk) >= count)
                    break;
                if (pArray + static_cast<uint32_t>(walk) * kBoneEntrySize == pBoneEntry)
                {
                    descendants.push_back(MakeRigBone(NodeOfEntry(pEntry), pEntry));
                    break;
                }
            }
        }
    }

    // The whole skeleton, for the whole-body offset.
    // The posed bones miss NPC COM and NPC Spine [Spn0], and the waist is skinned to Spn0.
    if (void* pSkeleton = aRig.SkeletonRoot.pNode)
    {
        std::unordered_set<const uint8_t*> bodyEntries;
        std::vector<void*> bodyNodes{pSkeleton};
        CollectNodeDescendants(pSkeleton, bodyNodes);
        for (void* pNode : bodyNodes)
        {
            uint8_t* pEntry = entryFor(pNode);
            aRig.Body.push_back(MakeRigBone(pNode, pEntry));
            if (pEntry)
                bodyEntries.insert(pEntry);
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            uint8_t* pEntry = pArray + i * kBoneEntrySize;
            if (!bodyEntries.count(pEntry))
                aRig.Body.push_back(MakeRigBone(nullptr, pEntry));
        }
    }

    // The weapon attach nodes, by name below each forearm: "SHIELD" hangs off the forearm's twist bone, not the hand.
    for (size_t side = 0; side < 2; ++side)
    {
        void* pForearm = nodes[side == 0 ? VRPose::kLeftForearm : VRPose::kRightForearm];
        void* pAttach = pForearm ? FindShallowest(pForearm, kAttachNames[side]) : nullptr;
        if (!pAttach || !AsNode(pAttach))
            continue;
        aRig.Attach[side] = MakeRigBone(pAttach, entryFor(pAttach));
        std::vector<void*> below;
        CollectNodeDescendants(pAttach, below);
        for (void* pNode : below)
            aRig.AttachBelow[side].push_back(MakeRigBone(pNode, entryFor(pNode)));
    }

    // The magic nodes, searched below each forearm as the attach nodes are, so a physics armour's own copy of the arm is never taken.
    for (size_t side = 0; side < 2; ++side)
    {
        void* pForearm = nodes[side == 0 ? VRPose::kLeftForearm : VRPose::kRightForearm];
        void* pMagic = pForearm ? FindShallowest(pForearm, kMagicNodeNames[side]) : nullptr;
        if (pMagic && AsNode(pMagic))
            aRig.Magic[side] = MakeRigBone(pMagic, entryFor(pMagic));
    }

    const FingerChains::Hand cLeft = FindFingers(arrayInfo, aRig.Bones[VRPose::kLeftHand].pEntry, aRig.Fingers[kLeftSide]);
    const FingerChains::Hand cRight = FindFingers(arrayInfo, aRig.Bones[VRPose::kRightHand].pEntry, aRig.Fingers[kRightSide]);
    aRig.FingersFound[kLeftSide] = cLeft.Found();
    aRig.FingersFound[kRightSide] = cRight.Found();
    if (aLog && (!cLeft.Found() || !cRight.Found()))
        spdlog::warn("VRBodySync: finger bones not found by shape under root {} (left {}, right {}); the hands stay on the animation pose; {}", apRoot,
                     cLeft.Found(), cRight.Found(), DescribeFingerSearch(cLeft, cRight));
    // Once a session: a skeleton such as XPMSE's, whose fingers are found only through its helper bones.
    static bool s_helpersNoted = false;
    if (aLog && !s_helpersNoted && cLeft.Found() && cRight.Found() && cLeft.HelpersPassed + cRight.HelpersPassed > 0)
    {
        s_helpersNoted = true;
        spdlog::info("VRBodySync: a copy's finger bones found through helper bones under root {}; {}", apRoot, DescribeFingerSearch(cLeft, cRight));
    }
#ifdef SKYRIMVR
    ListStanceBones(aRig, parentField, count);
    if (aLog)
        spdlog::info("VRBodySync: under root {}, {} nodes and {} flattened bones without a node stand on the walk animation", apRoot, aRig.StanceNodes.size(),
                     aRig.StanceEntries.size());
#endif
    aRig.Valid = true;
    return true;
}

[[nodiscard]] bool RigIntact(const Rig& acRig) noexcept
{
    if (!acRig.SkeletonRoot.IsIntact())
        return false;
    for (const auto& bone : acRig.Bones)
        if (!bone.IsIntact())
            return false;
    for (const auto& descendants : acRig.Descendants)
        for (const auto& bone : descendants)
            if (!bone.IsIntact())
                return false;
    for (const auto& bone : acRig.Body)
        if (!bone.IsIntact())
            return false;
    for (size_t side = 0; side < 2; ++side)
    {
        if (!acRig.Attach[side].IsIntact())
            return false;
        for (const auto& bone : acRig.AttachBelow[side])
            if (!bone.IsIntact())
                return false;
        if (!acRig.Magic[side].IsIntact())
            return false;
    }
    return true;
}

// The descendant lists are a snapshot taken when the skeleton was resolved, so anything attached later is missing.
// A readied spell's art, for one, hangs off the magic node and would float where the animation left it.
// False means something was attached and the skeleton should be resolved again.
// Only call this on an intact rig: it reads through the cached pointers.
[[nodiscard]] bool RigStructureUnchanged(const Rig& acRig) noexcept
{
    for (const auto& bone : acRig.Bones)
        if (!bone.ChildrenUnchanged())
            return false;
    for (const auto& descendants : acRig.Descendants)
        for (const auto& bone : descendants)
            if (!bone.ChildrenUnchanged())
                return false;
    // Rig::Body is not checked: an arrow or effect attached anywhere would cost a new search of up to 50 ms.
    // A node missing from Rig::Body only misses the whole-body offset.
    return true;
}

/**
 * Check if an actor is in front of the player's headset, so it can be posed.
 * Posing an actor the renderer has culled can tear its skin into black strips, so only actors in front of the headset are posed.
 * A sphere around the chest is tested against a 50 degree cone, widened by the angle the sphere covers.
 * An actor close by therefore counts as visible whatever the angle.
 *
 * @param acChest The actor's chest in the game's world.
 * @param aMarginDegrees How many degrees wider the cone is, for an actor already in view.
 * @return True when it is in view; always true without the headset's node, and false when the headset's numbers are broken.
 */
bool IsInView(const glm::vec3& acChest, const float aMarginDegrees = 0.f) noexcept
{
#ifndef SKYRIMVR
    // A flat screen has no headset: the game's camera decides, with a third of the screen around its edges for the rest of the body.
    return CameraView::ShowsBody(NiPoint3(acChest), 0.3f + aMarginDegrees / 90.f);
#else
    const float cHalfAngle = (50.f + aMarginDegrees) * glm::pi<float>() / 180.f;
    constexpr float cBodyRadius = 100.f;

    // Without the headset's node every actor is posed; with broken numbers in it, none counts as in view.
    if (!VRControllers::HeadsetTransform())
        return true;
    const auto cHead = VRControllers::HeadSpaceNow();
    if (!cHead)
        return false;
    const float distance = glm::distance(acChest, cHead->Position);
    if (distance <= cBodyRadius)
        return true;

    return cHead->AngleFromGaze(acChest) < cHalfAngle + std::asin(cBodyRadius / distance);
#endif
}

// Where a live copy's chest is drawn: its root, moved by the pose's hips as PoseActor moves it, at chest height.
// Its own bones cannot tell: they hold the game's animation or our last pose, depending on whether the game animated this frame.
// Tested at its bones, a copy near the edge of the view can be in view one frame and out the next, so posed and not posed in turn.
glm::vec3 DrawnChest(void* apRoot, const RemotePose& acPose) noexcept
{
    constexpr float cChestHeight = 90.f; // spine2 of a standing human, above its root
    const NiTransform& rootWorld = At<NiTransform>(apRoot, kWorldOffset);
    glm::vec3 local{0.f, 0.f, cChestHeight};
    // A hip a body-length from the root is a bad read, as in OnFrameEnd.
    const glm::vec3& hips = acPose.HipOffset;
    if (acPose.HasHips && std::isfinite(hips.x) && std::isfinite(hips.y) && hips.x * hips.x + hips.y * hips.y < 256.f * 256.f)
    {
        local.x = hips.x;
        local.y = hips.y;
    }
    return ToGlm(rootWorld.translate) + ToGlm(rootWorld.rotate) * local;
}

// A transform the renderer can still use: a real rotation, a sane scale, no infinities.
// A skinned body with a bone that fails this is not drawn at all, while the actor stays present and can be hit.
bool IsRenderableTransform(const NiTransform& acTransform) noexcept
{
    const glm::mat3 rotation = ToGlm(acTransform.rotate);
    for (int column = 0; column < 3; ++column)
    {
        const float length = glm::length(rotation[column]);
        if (!std::isfinite(length) || length < 0.9f || length > 1.1f)
            return false;
    }
    if (!std::isfinite(acTransform.scale) || acTransform.scale < 0.05f || acTransform.scale > 20.f)
        return false;
    return IsFiniteVector(acTransform.translate);
}

// The bone IsBodyUsable found unusable, for its log line.
struct UnusableBone
{
    const char* Name = nullptr;
    NiTransform World{};
};

// Whether the root and the upper-body bones we write are still usable by the renderer.
// False means this body is, or is about to be, undrawable and must be left alone; aOut then names the first bone that is not.
bool IsBodyUsable(const Rig& acRig, UnusableBone& aOut) noexcept
{
    if (!acRig.pRoot)
        return false;
    const NiTransform& rootWorld = At<NiTransform>(acRig.pRoot, kWorldOffset);
    if (!IsRenderableTransform(rootWorld))
    {
        aOut = {"the root", rootWorld};
        return false;
    }
    for (uint32_t i = 0; i < VRPose::kUpperBoneCount; ++i)
    {
        const RigBone& bone = acRig.Bones[i];
        if ((bone.pNode || bone.pEntry) && !IsRenderableTransform(bone.World()))
        {
            aOut = {kBoneNames[i], bone.World()};
            return false;
        }
    }
    return true;
}

// The top of the tree a node hangs from.
// Two bodies drawn in the same world share it; one left in a subtree the world no longer holds does not.
void* SceneTopOf(void* apNode) noexcept
{
    void* pWalk = apNode;
    for (uint32_t depth = 0; pWalk && depth < 64; ++depth)
    {
        void* pParent = At<void*>(pWalk, kParentOffset);
        if (!pParent || !ReadableMemory::IsReadable(pParent, kNiAVObjectSize))
            break;
        pWalk = pParent;
    }
    return pWalk;
}

/**
 * Move a whole 3D tree without knowing any bone names, for a corpse being dragged elsewhere.
 * The skinned body follows the bones, not the root, so every node's world transform is shifted.
 * Used for a body VRPose::NoBones describes: a Dwemer automaton, a spider, anything the bone name search cannot read.
 * The flattened bone array is shifted too where there is one; rotations stay as the local animation has them.
 *
 * @param apRoot The tree's root; null moves nothing.
 * @param acWorldOffset How far to move it, in world units.
 */
void ShiftTree(void* apRoot, const glm::vec3& acWorldOffset) noexcept
{
    if (!apRoot)
        return;

    VisitTree(apRoot, 8192, [&acWorldOffset](void* pObject) {
        NiTransform& world = At<NiTransform>(pObject, kWorldOffset);
        world.translate = FromGlm(ToGlm(world.translate) + acWorldOffset);
    });

    // Bones that were flattened away exist only in the tree's own array and have no node to walk to.
    uint32_t count = 0;
    if (uint8_t* pArray = GetBoneArray(FindByRtti(apRoot, "BSFlattenedBoneTree"), count))
    {
        for (uint32_t i = 0; i < count && i < kMaxBones; ++i)
        {
            uint8_t* pEntry = pArray + static_cast<size_t>(i) * kBoneEntrySize;
            if (NodeOfEntry(pEntry))
                continue; // already shifted above, through its node
            NiTransform& world = At<NiTransform>(pEntry, kBoneEntryWorld);
            world.translate = FromGlm(ToGlm(world.translate) + acWorldOffset);
        }
    }
}

void PoseActor(const Rig& acRig, const RemotePose& acPose, const glm::vec3& acWorldOffset) noexcept
{
    // Body size: the skeleton root's local scale is set so that its world scale matches the sender's.
    // Only the local is written; the game carries it into every bone's world on its next update.
    // Written only when it differs, so a copy that already matches is left alone.
    if (acPose.HasScale && acRig.SkeletonRoot.pNode)
    {
        NiTransform& local = At<NiTransform>(acRig.SkeletonRoot.pNode, kLocalOffset);
        void* pParent = At<void*>(acRig.SkeletonRoot.pNode, kParentOffset);
        const float cParentWorld = pParent ? At<NiTransform>(pParent, kWorldOffset).scale : 1.f;
        const float cWanted = BodyScale::RootLocalScale(acPose.RootScale, cParentWorld, local.scale);
        if (cWanted > 0.05f && cWanted < 20.f && std::fabs(local.scale - cWanted) > 0.003f)
            local.scale = cWanted;
    }

    const glm::mat3 rootRotation = ToGlm(At<NiTransform>(acRig.pRoot, kWorldOffset).rotate);
    const bool cHasOffset = glm::dot(acWorldOffset, acWorldOffset) > 0.0001f;

    // The whole-body offset (a dragged corpse, or where the owner's body stands) is applied once to every bone, before any rotation.
    // Adding it at each posed bone would stack it down the chain, six times at the hand, and stretch the body.
    // It must reach the whole skeleton, because the waist is skinned to NPC Spine [Spn0], which is not a posed bone.
    // Rig::Body holds every node and entry once; the posed bones and their descendants are the fallback without a root.
    // The fallback dedups nodes and flattened entries separately, since a bone can be listed under several parents.
    if (cHasOffset && !acRig.Body.empty())
    {
        for (const RigBone& bone : acRig.Body)
        {
            if (bone.pNode)
            {
                NiTransform& world = At<NiTransform>(bone.pNode, kWorldOffset);
                world.translate = FromGlm(ToGlm(world.translate) + acWorldOffset);
            }
            if (bone.pEntry)
            {
                NiTransform& world = *reinterpret_cast<NiTransform*>(bone.pEntry + kBoneEntryWorld);
                world.translate = FromGlm(ToGlm(world.translate) + acWorldOffset);
            }
        }
    }
    else if (cHasOffset)
    {
        std::unordered_set<const void*> movedNodes;
        std::unordered_set<const void*> movedEntries;
        const auto shift = [&](const RigBone& acBone)
        {
            if (acBone.pNode && movedNodes.insert(acBone.pNode).second)
            {
                NiTransform& world = At<NiTransform>(acBone.pNode, kWorldOffset);
                world.translate = FromGlm(ToGlm(world.translate) + acWorldOffset);
            }
            if (acBone.pEntry && movedEntries.insert(acBone.pEntry).second)
            {
                NiTransform& world = *reinterpret_cast<NiTransform*>(acBone.pEntry + kBoneEntryWorld);
                world.translate = FromGlm(ToGlm(world.translate) + acWorldOffset);
            }
        };
        for (uint32_t i = 0; i < VRPose::kBoneCount; ++i)
        {
            shift(acRig.Bones[i]);
            for (const RigBone& below : acRig.Descendants[i])
                shift(below);
        }
    }

    // Bones are posed parents first.
    // Each bone turns about its own position and carries everything below it, so a child already holds its parents' motion.
    // World transforms are written directly because nothing recomputes them from locals before the draw.
    for (uint32_t i = 0; i < VRPose::kBoneCount; ++i)
    {
        const RigBone& bone = acRig.Bones[i];
        // Legs only when the sender's trackers drive them; otherwise the walk animation keeps them.
        // A dragged body still moves from the waist down, since the offset above reached the legs too.
        if (i >= VRPose::kUpperBoneCount && !acPose.HasLegs)
            continue;
        if (!bone.pNode && !bone.pEntry)
            continue;
        const NiTransform current = bone.World();
        const glm::mat3 currentRotation = ToGlm(current.rotate);
        const glm::mat3 wantedRotation = rootRotation * glm::mat3_cast(acPose.Bones[i]);
        const glm::mat3 delta = wantedRotation * glm::transpose(currentRotation);
        const glm::vec3 pivot = ToGlm(current.translate);

        NiTransform wanted = current;
        wanted.rotate = FromGlm(wantedRotation);
        bone.WriteWorld(wanted);

        // The local rotation is derived fresh every frame: the parent's world rotation, inverted, times the wanted one.
        // Correcting the previous frame's local instead accumulates drift until the matrix is no longer a rotation.
        // A skinned body on such a bone stops being drawn; deriving it fresh cannot drift and repairs a bone that has.
        if (bone.pNode)
        {
            NiTransform local = At<NiTransform>(bone.pNode, kLocalOffset);
            void* pParent = At<void*>(bone.pNode, kParentOffset);
            if (pParent)
                local.rotate = FromGlm(glm::transpose(ToGlm(At<NiTransform>(pParent, kWorldOffset).rotate)) * wantedRotation);
            else
                local.rotate = FromGlm(ToGlm(local.rotate) * glm::transpose(currentRotation) * wantedRotation);
            bone.WriteLocal(local);
        }

        for (const RigBone& child : acRig.Descendants[i])
        {
            NiTransform world = child.World();
            world.rotate = FromGlm(delta * ToGlm(world.rotate));
            world.translate = FromGlm(pivot + delta * (ToGlm(world.translate) - pivot));
            child.WriteWorld(world);
        }
    }

    if (acPose.HasFingers)
    {
        constexpr size_t cPerHand = VRPose::kFingersPerHand * VRPose::kBonesPerFinger;
        if (acRig.FingersFound[kLeftSide])
            WriteFingerRotations(acRig.Fingers[kLeftSide], acRig.Bones[VRPose::kLeftHand].World(), acPose.Fingers.data());
        if (acRig.FingersFound[kRightSide])
            WriteFingerRotations(acRig.Fingers[kRightSide], acRig.Bones[VRPose::kRightHand].World(), acPose.Fingers.data() + cPerHand);
    }
}

// Turns one posed bone about its joint by a world rotation and carries everything below it along.
// It is the step PoseActor takes for each bone, used for corrections after the pose is written.
void TurnBone(const Rig& acRig, const uint32_t aBone, const glm::mat3& acDelta) noexcept
{
    const RigBone& bone = acRig.Bones[aBone];
    const NiTransform current = bone.World();
    const glm::vec3 pivot = ToGlm(current.translate);
    const glm::mat3 wantedRotation = acDelta * ToGlm(current.rotate);

    NiTransform wanted = current;
    wanted.rotate = FromGlm(wantedRotation);
    bone.WriteWorld(wanted);
    if (bone.pNode)
    {
        NiTransform local = At<NiTransform>(bone.pNode, kLocalOffset);
        if (void* pParent = At<void*>(bone.pNode, kParentOffset))
        {
            local.rotate = FromGlm(glm::transpose(ToGlm(At<NiTransform>(pParent, kWorldOffset).rotate)) * wantedRotation);
            bone.WriteLocal(local);
        }
    }
    for (const RigBone& child : acRig.Descendants[aBone])
    {
        NiTransform world = child.World();
        world.rotate = FromGlm(acDelta * ToGlm(world.rotate));
        world.translate = FromGlm(pivot + acDelta * (ToGlm(world.translate) - pivot));
        child.WriteWorld(world);
    }
}

// The rotation that turns direction acFrom onto acTo (both unit length).
glm::mat3 RotationBetween(const glm::vec3& acFrom, const glm::vec3& acTo) noexcept
{
    const glm::vec3 axis = glm::cross(acFrom, acTo);
    const float sine = glm::length(axis);
    const float cosine = glm::clamp(glm::dot(acFrom, acTo), -1.f, 1.f);
    if (sine < 1e-5f)
        return glm::mat3(1.f); // already aligned, or exactly opposite (an arm never needs a half turn in one frame)
    return glm::mat3_cast(glm::angleAxis(std::atan2(sine, cosine), axis / sine));
}

// How far a rotation turns, in degrees.
float DegreesOf(const glm::mat3& acRotation) noexcept
{
    const float cosine = glm::clamp((acRotation[0][0] + acRotation[1][1] + acRotation[2][2] - 1.f) * 0.5f, -1.f, 1.f);
    return glm::degrees(std::acos(cosine));
}

/**
 * Visit what hangs now below a copy's attach nodes and magic nodes, parents before children, leaving out particle systems.
 * Walked live each time, so a weapon or a spell's art that arrived or was swapped since the rig was resolved is included.
 *
 * @param acRig The copy's rig.
 * @param aVisit Called with each object.
 */
template <class TVisit> void ForEachHeldObject(const Rig& acRig, TVisit&& aVisit) noexcept
{
    for (const RigBone* pMount : {&acRig.Attach[0], &acRig.Attach[1], &acRig.Magic[0], &acRig.Magic[1]})
    {
        if (!pMount->pNode)
            continue;
        VisitBelow(pMount->pNode, 256, [&aVisit](void* pObject) {
            if (!IsParticleSystem(pObject))
                aVisit(pObject);
            return true;
        });
    }
}

/**
 * Work out where an object is in the world from its parent's world transform and its own local one, as the game's update does.
 *
 * @param acParent The parent's world transform.
 * @param acLocal The object's local transform.
 * @return The object's world transform.
 */
NiTransform WorldFromLocal(const NiTransform& acParent, const NiTransform& acLocal) noexcept
{
    const glm::mat3 cParentRotation = ToGlm(acParent.rotate);
    NiTransform world{};
    world.rotate = FromGlm(cParentRotation * ToGlm(acLocal.rotate));
    world.translate = FromGlm(ToGlm(acParent.translate) + cParentRotation * (ToGlm(acLocal.translate) * acParent.scale));
    world.scale = acParent.scale * acLocal.scale;
    return world;
}

/**
 * Put what the copy's hands hold where its own local transforms say, under its parent as posed: the drawn weapons and a readied spell's art.
 * The pose moves the skeleton's bones, and the game does not bring a held object along until its next update, so each is placed from its parent.
 * The magic node itself is placed too, since carried with the arm it can stay off the hand for as long as the copy stays posed.
 * Called once the arms, hands and attach nodes are final for the frame.
 *
 * @param acRig The copy's rig.
 */
void PlaceHeldObjects(const Rig& acRig) noexcept
{
    for (const RigBone& magic : acRig.Magic)
        if (void* pParent = magic.pNode ? At<void*>(magic.pNode, kParentOffset) : nullptr)
            magic.WriteWorld(WorldFromLocal(At<NiTransform>(pParent, kWorldOffset), At<NiTransform>(magic.pNode, kLocalOffset)));
    ForEachHeldObject(acRig, [](void* pObject) {
        if (void* pParent = At<void*>(pObject, kParentOffset))
            At<NiTransform>(pObject, kWorldOffset) = WorldFromLocal(At<NiTransform>(pParent, kWorldOffset), At<NiTransform>(pObject, kLocalOffset));
    });
}

#ifdef SKYRIMVR
/**
 * Move one bone as part of a piece of the body that moves as one, from where the piece's first bone was to where it is now.
 *
 * @param acBone The bone; its node's and flattened bone's world transforms are both written.
 * @param acFrom The piece's first bone before the move.
 * @param acTo The same bone after it.
 */
void MoveWithPiece(const RigBone& acBone, const NiTransform& acFrom, const NiTransform& acTo) noexcept
{
    if (!acBone.pNode && !acBone.pEntry)
        return;
    const glm::mat3 cTurn = ToGlm(acTo.rotate) * glm::transpose(ToGlm(acFrom.rotate));
    const float cGrow = acFrom.scale > 0.0001f ? acTo.scale / acFrom.scale : 1.f;
    NiTransform world = acBone.World();
    // The replay gives this node back as it is left here, so rounding would add up over the frames until the node is no longer drawn with the pose.
    world.rotate = FromGlm(Rebase::Straighten(cTurn * ToGlm(world.rotate)));
    world.translate = FromGlm(ToGlm(acTo.translate) + cTurn * ((ToGlm(world.translate) - ToGlm(acFrom.translate)) * cGrow));
    world.scale *= cGrow;
    acBone.WriteWorld(world);
}

/**
 * Build a living copy's body again from its local transforms, which the animation writes, before the hip offset and the pose are written, which then start from it.
 * The pose replay writes every bone back after the game's update, so a frame end otherwise finds the last one's bones:
 * the legs would stand still in one stride, and a finger or a twist bone that once came off its hand would stay off it, as the pose only turns it along.
 * Nodes go parents first: a node of the skeleton from its parent node and its own local; any other node moves along with its parent,
 * so a skirt's or a tail's physics keeps the shape it has. Flattened bones without a node go from their parent's flattened bone.
 *
 * @param acRig The copy's rig.
 */
void RebuildStanceFromAnimation(const Rig& acRig) noexcept
{
    // Where each node was before this rebuild, for the ones that move along with their parent; the frame end runs on one thread.
    static std::vector<NiTransform> s_before;
    s_before.resize(acRig.StanceNodes.size());
    for (size_t i = 0; i < acRig.StanceNodes.size(); ++i)
    {
        const Rig::StanceBone& cStance = acRig.StanceNodes[i];
        s_before[i] = cStance.Bone.World();
        if (cStance.Animated)
        {
            if (void* pParent = At<void*>(cStance.Bone.pNode, kParentOffset))
                cStance.Bone.WriteWorld(WorldFromLocal(At<NiTransform>(pParent, kWorldOffset), At<NiTransform>(cStance.Bone.pNode, kLocalOffset)));
        }
        else if (cStance.Parent >= 0)
            MoveWithPiece(cStance.Bone, s_before[cStance.Parent], acRig.StanceNodes[cStance.Parent].Bone.World());
    }
    for (const auto& [bone, pParentEntry] : acRig.StanceEntries)
        bone.WriteWorld(WorldFromLocal(*reinterpret_cast<const NiTransform*>(pParentEntry + kBoneEntryWorld),
                                       *reinterpret_cast<const NiTransform*>(bone.pEntry + kBoneEntryLocal)));
}
#endif

//! The size a VR player sees their own drawn weapon at: full, whatever size their body is.
constexpr float kOwnWeaponScale = 1.f;

/**
 * Put the copy's attach nodes where its owner holds its weapons (VRPose::HasWeapons), once the hands are already placed; PlaceHeldObjects brings the weapons.
 * Each hand gets the attach node of the slot its owner holds there (SlotHeldBy), at the grip the owner's first-person hand has relative to its body's hand.
 * A left-handed owner's sword so moves from the copy's right forearm to its left hand, and its shield to the right one.
 * It is drawn at full size (kOwnWeaponScale), as its owner sees it, not shrunk or grown with the copy's body.
 * A grip more than 30 units from the hand means VRIK could not reach the controller; such a weapon is left where the skeleton hangs it.
 * The hand is measured from, not the attach node: the game's animation moves that node, and a shield's can hang far from its hand.
 *
 * @param acRig The copy's rig, its hands posed.
 * @param acPose The owner's pose, with the weapons last sent.
 */
void PlaceWeapons(const Rig& acRig, const RemotePose& acPose) noexcept
{
    if (!acPose.HasWeapons)
        return;

    for (size_t side = 0; side < 2; ++side)
    {
        const size_t cSlot = SlotHeldBy(side, acPose.LeftHanded);
        const RigBone& attach = acRig.Attach[cSlot];
        const RigBone& hand = acRig.Bones[side == 0 ? VRPose::kLeftHand : VRPose::kRightHand];
        if (!acPose.WeaponHeld[side] || !attach.pNode || (!hand.pNode && !hand.pEntry))
            continue;

        const NiTransform handWorld = hand.World();
        const glm::mat3 handRotation = ToGlm(handWorld.rotate);
        const glm::mat3 wantedRotation = handRotation * glm::mat3_cast(acPose.WeaponRotation[side]);
        const glm::vec3 wantedAt = ToGlm(handWorld.translate) + handRotation * (acPose.WeaponOffset[side] * handWorld.scale);
        const float cFromHand = glm::distance(wantedAt, ToGlm(handWorld.translate));
        if (!std::isfinite(cFromHand) || !std::isfinite(wantedRotation[0][0]) || cFromHand > 30.f)
            continue;

        NiTransform placed = attach.World();
        placed.scale = kOwnWeaponScale;
        placed.rotate = FromGlm(wantedRotation);
        placed.translate = FromGlm(wantedAt);
        attach.WriteWorld(placed);
    }
}

/**
 * Log where PlaceWeapons put a copy's weapon attach nodes, each against both of its hands.
 * Logged once per copy's 3D, and again when its owner's handedness changes or what their hands hold does, emptied hands included.
 * At most every kHeldLogEvery for one copy, as a grip at the edge of reach comes and goes.
 * The game rebuilds the nodes from the animation before anything else can read them, so this line is the only record of the grip as drawn.
 *
 * @param aFormId The copy.
 * @param acRig The copy's rig, its weapons placed.
 * @param acPose The owner's pose, with the weapons last sent.
 */
void LogWeaponHandsOnce(const uint32_t aFormId, const Rig& acRig, const RemotePose& acPose) noexcept
{
    if (!acPose.HasWeapons)
        return;

    struct Logged
    {
        const void* pRoot = nullptr;
        uint32_t Holding = 0;
        std::chrono::steady_clock::time_point At{};
    };
    constexpr std::chrono::seconds kHeldLogEvery{5};
    // By 3D as well as form id: the game reuses a freed form id.
    static std::unordered_map<uint32_t, Logged> s_loggedHolding;
    const auto cLast = s_loggedHolding.find(aFormId);
    if (!acPose.WeaponHeld[0] && !acPose.WeaponHeld[1])
    {
        // So that the same weapons drawn again are logged again.
        if (cLast != s_loggedHolding.end())
            cLast->second.Holding = 0;
        return;
    }
    const uint32_t cHolding = (acPose.LeftHanded ? 1u : 0u) | (acPose.WeaponHeld[0] ? 2u : 0u) | (acPose.WeaponHeld[1] ? 4u : 0u);
    const auto cNow = std::chrono::steady_clock::now();
    if (cLast != s_loggedHolding.end() && cLast->second.pRoot == acRig.SkeletonRoot.pNode && (cLast->second.Holding == cHolding || cNow - cLast->second.At < kHeldLogEvery))
        return;

    const RigBone& left = acRig.Bones[VRPose::kLeftHand];
    const RigBone& right = acRig.Bones[VRPose::kRightHand];
    if ((!left.pNode && !left.pEntry) || (!right.pNode && !right.pEntry))
        return;

    s_loggedHolding[aFormId] = {acRig.SkeletonRoot.pNode, cHolding, cNow};
    const glm::vec3 leftAt = ToGlm(left.World().translate);
    const glm::vec3 rightAt = ToGlm(right.World().translate);
    std::array<std::string, 2> slots;
    for (size_t slot = 0; slot < 2; ++slot)
    {
        const RigBone& attach = acRig.Attach[slot];
        if (!attach.pNode)
        {
            slots[slot] = fmt::format("{} not found", kAttachNames[slot]);
            continue;
        }
        const glm::vec3 at = ToGlm(attach.World().translate);
        slots[slot] = fmt::format("{} {:.1f} units from the left hand and {:.1f} from the right", kAttachNames[slot], glm::distance(at, leftAt), glm::distance(at, rightAt));
    }
    spdlog::info("VRBodySync: actor {:X} holds its weapons {}-handed: {}, {}; held: left hand {}, right hand {}", aFormId, acPose.LeftHanded ? "left" : "right", slots[1],
                 slots[0], acPose.WeaponHeld[0] ? "yes" : "no", acPose.WeaponHeld[1] ? "yes" : "no");
}

/**
 * Put the copy's hands where the owner's are; joint rotations alone leave them about 30 units off.
 * The arms differ in length, and VRIK places the owner's body relative to the root differently than the copy's animation.
 * The owner sends its hand positions relative to its root (VRPose hand offsets).
 * Shoulder and elbow are bent so each hand lands there (two-bone IK, elbow kept on the side it already bends to).
 * The hand then gets the owner's own orientation back.
 *
 * @param acRig The copy's rig.
 * @param acPose The owner's pose it was posed with.
 */
void ReachHands(const Rig& acRig, const RemotePose& acPose) noexcept
{
    if (!acPose.HasHandCheck || !acRig.pRoot)
        return;

    const NiTransform& rootWorld = At<NiTransform>(acRig.pRoot, kWorldOffset);
    const glm::mat3 rootRotation = ToGlm(rootWorld.rotate);
    const glm::vec3 rootAt = ToGlm(rootWorld.translate);

    struct Arm
    {
        uint32_t Upper, Fore, Hand;
        int Side;
    };
    for (const Arm& arm : {Arm{VRPose::kLeftUpperArm, VRPose::kLeftForearm, VRPose::kLeftHand, 0}, Arm{VRPose::kRightUpperArm, VRPose::kRightForearm, VRPose::kRightHand, 1}})
    {
        const RigBone& upper = acRig.Bones[arm.Upper];
        const RigBone& fore = acRig.Bones[arm.Fore];
        const RigBone& hand = acRig.Bones[arm.Hand];
        if ((!upper.pNode && !upper.pEntry) || (!fore.pNode && !fore.pEntry) || (!hand.pNode && !hand.pEntry))
            continue;

        const glm::vec3 ownerHand = rootAt + rootRotation * acPose.HandOffsets[arm.Side];
        const glm::vec3 shoulder = ToGlm(upper.World().translate);
        const glm::vec3 elbow = ToGlm(fore.World().translate);
        const glm::vec3 wrist = ToGlm(hand.World().translate);

        // The owner's rotations already shape the arm; what is left is arm length, and a body standing higher or lower than the owner's.
        // Only so much of a bigger gap is closed (HandCorrection).
        const glm::vec3 target = wrist + CopyRules::HandCorrection(ownerHand - wrist);
        const auto cBend = ArmReach::Solve(shoulder, elbow, wrist, target, rootRotation * glm::vec3(0.f, 0.f, -1.f));
        if (!cBend)
            continue;

        TurnBone(acRig, arm.Upper, RotationBetween(glm::normalize(elbow - shoulder), glm::normalize(cBend->Elbow - shoulder)));

        const glm::vec3 elbowNow = ToGlm(fore.World().translate);
        const glm::vec3 wristNow = ToGlm(hand.World().translate);
        if (glm::distance(wristNow, elbowNow) < 1.f || glm::distance(cBend->Wrist, elbowNow) < 1.f)
            continue;
        TurnBone(acRig, arm.Fore, RotationBetween(glm::normalize(wristNow - elbowNow), glm::normalize(cBend->Wrist - elbowNow)));

        // The owner's own hand orientation, which the two turns above carried away.
        const glm::mat3 handWanted = rootRotation * glm::mat3_cast(acPose.Bones[arm.Hand]);
        TurnBone(acRig, arm.Hand, handWanted * glm::transpose(ToGlm(hand.World().rotate)));
    }
}


// ---------------------------------------------------------------------------------------------------------------
// Weapon touch: a controller pulse when someone else's blade or hand touches yours.
//
// No other mod does this: PLANCK covers NPC bodies, parry mods only incoming attacks, HIGGS only grabbable objects.
// Only this mod knows where another player's weapon is.
//
// A weapon is a segment from the hand's attach node to the farthest node below it, measured by walking the children.
// A weapon with no child nodes gets no blade segment; its hand still counts.
struct Segment
{
    glm::vec3 A{};
    glm::vec3 B{};
    bool Valid = false;
};

// Distance between two line segments (the usual clamped-parameter solution).
// A segment that is a single point works too, because the denominators are guarded.
float SegmentDistance(const Segment& acP, const Segment& acQ) noexcept
{
    const glm::vec3 d1 = acP.B - acP.A;
    const glm::vec3 d2 = acQ.B - acQ.A;
    const glm::vec3 r = acP.A - acQ.A;
    const float a = glm::dot(d1, d1);
    const float e = glm::dot(d2, d2);
    const float f = glm::dot(d2, r);

    float s = 0.f, t = 0.f;
    constexpr float cEps = 1e-5f;

    if (a <= cEps && e <= cEps)
        return glm::length(acP.A - acQ.A);

    if (a <= cEps)
    {
        t = glm::clamp(f / e, 0.f, 1.f);
    }
    else
    {
        const float c = glm::dot(d1, r);
        if (e <= cEps)
        {
            s = glm::clamp(-c / a, 0.f, 1.f);
        }
        else
        {
            const float b = glm::dot(d1, d2);
            const float denom = a * e - b * b;
            s = denom > cEps ? glm::clamp((b * f - c * e) / denom, 0.f, 1.f) : 0.f;
            t = (b * s + f) / e;
            if (t < 0.f)
            {
                t = 0.f;
                s = glm::clamp(-c / a, 0.f, 1.f);
            }
            else if (t > 1.f)
            {
                t = 1.f;
                s = glm::clamp((b - c) / a, 0.f, 1.f);
            }
        }
    }

    return glm::length((acP.A + d1 * s) - (acQ.A + d2 * t));
}

// The world bound of the thing in this hand: how long it is and which way it points.
// A weapon mesh is usually one geometry at the grip with no child nodes, so the blade exists only in its vertices.
// The bound's centre sits down the middle of the blade, so grip and centre give the direction and, doubled, the length.
struct NiBoundRead
{
    glm::vec3 Centre{};
    float Radius = 0.f;
    bool Valid = false;
};

NiBoundRead ReadWorldBound(void* apObject, const glm::vec3& acGrip) noexcept
{
    NiBoundRead out;
    if (!apObject)
        return out;

    const glm::vec3 centre = ToGlm(At<NiPoint3>(apObject, kWorldBoundOffset));
    const float radius = At<float>(apObject, kWorldBoundOffset + 0xC);

    // Sizes a weapon can have: a dagger is about 20 units, a greatsword about 90.
    // Anything outside this is not a bound but whatever else lives at that offset.
    if (!std::isfinite(radius) || radius < 4.f || radius > 300.f)
        return out;
    if (!IsFiniteVector(centre))
        return out;
    if (glm::distance(centre, acGrip) > 400.f)
        return out;

    out.Centre = centre;
    out.Radius = radius;
    out.Valid = true;
    return out;
}

/**
 * Where a node is, as GripDiag takes it.
 *
 * @param acTransform The node's world or local transform.
 * @return The same, in glm's words.
 */
GripDiag::Frame FrameOf(const NiTransform& acTransform) noexcept
{
    return {ToGlm(acTransform.rotate), ToGlm(acTransform.translate), acTransform.scale};
}

/**
 * The weapon's own node hanging under an attach node: the first child there that is not the scabbard.
 *
 * @param apAttach The attach node, "WEAPON" or "SHIELD".
 * @return The node, or null when nothing hangs there.
 */
void* HeldWeaponNode(void* apAttach) noexcept
{
    void* pWeapon = nullptr;
    ForEachChild(apAttach,
                 [&pWeapon](void* apChild)
                 {
                     const char* pName = GetName(apChild);
                     if (!pName || std::strcmp(pName, "Scb") == 0)
                         return true;
                     pWeapon = apChild;
                     return false;
                 });
    return pWeapon;
}

/**
 * TEMPORARY (GripDiag): describe the weapon hanging under an attach node.
 *
 * @param apAttach The attach node, "WEAPON" or "SHIELD".
 * @param acHand The hand it is measured against.
 * @param aOut The weapon and the hand.
 * @return True when something hangs there.
 */
bool DescribeHeld(void* apAttach, const NiTransform& acHand, GripDiag::Held& aOut) noexcept
{
    void* pWeapon = HeldWeaponNode(apAttach);
    if (!pWeapon)
        return false;
    const NiTransform& world = At<NiTransform>(pWeapon, kWorldOffset);
    aOut.Hand = FrameOf(acHand);
    aOut.Weapon = FrameOf(world);
    aOut.WeaponOnAttach = FrameOf(At<NiTransform>(pWeapon, kLocalOffset));
    aOut.Attach = FrameOf(At<NiTransform>(apAttach, kWorldOffset));
    aOut.pName = GetName(pWeapon);
    aOut.Radius = ReadWorldBound(pWeapon, ToGlm(world.translate)).Radius;
    return true;
}

/**
 * TEMPORARY (GripDiag): log each weapon PlaceWeapons has just put in a copy's hands, in the words of its owner's own line.
 *
 * @param aFormId The copy.
 * @param acRig The copy's rig, its weapons placed.
 * @param acPose The owner's pose, with the weapons last sent.
 */
void NoteCopyGrips(const uint32_t aFormId, const Rig& acRig, const RemotePose& acPose) noexcept
{
    if (!acPose.HasWeapons)
        return;

    for (size_t side = 0; side < 2; ++side)
    {
        const RigBone& attach = acRig.Attach[SlotHeldBy(side, acPose.LeftHanded)];
        const RigBone& hand = acRig.Bones[side == 0 ? VRPose::kLeftHand : VRPose::kRightHand];
        if (!acPose.WeaponHeld[side] || !attach.pNode || (!hand.pNode && !hand.pEntry))
            continue;
        if (GripDiag::Held held; DescribeHeld(attach.pNode, hand.World(), held))
            GripDiag::NoteCopy(aFormId, side, held);
    }
}

// What one actor holds, plus the hands themselves: a hand counts as a very short weapon.
// Searching and reading are separate: the skeleton search runs at most twice a second, and its results are checked before use.
// Searching every frame would walk node trees that other threads create and free as actors stream in and out.
// Between searches only transforms are read, which is cheap and never calls into a possibly freed object.
struct HeldSide
{
    void* pAttach = nullptr;   // the WEAPON / SHIELD node, if anything is equipped
    void* pAttachVTable = nullptr;
    void* pTipNode = nullptr;  // a distinct far node (a bow limb), when the weapon has one
    void* pTipVTable = nullptr;
    void* pHand = nullptr;
    void* pHandVTable = nullptr;
    bool UseBound = false;     // never set: the per-frame path reads no bound (see ReadHeldSegments)
};

struct Holding
{
    HeldSide Right{};
    HeldSide Left{};
    Segment RightWeapon{};
    Segment LeftWeapon{};
    Segment RightHand{};
    Segment LeftHand{};
    std::chrono::steady_clock::time_point SearchAt{};
    void* pRoot = nullptr;
};

// Skyrim reuses a freed node's memory right away, so a non-null pointer may now belong to something else.
// Comparing the vtable it had when it was found is the cheapest check for that.
bool HasSameVTable(void* apNode, void* apVTable) noexcept
{
    return apNode && apVTable && *static_cast<void**>(apNode) == apVTable;
}

/**
 * Find one side's hand, weapon attach node and weapon tip in a body's 3D, with the class table each had when found.
 * The tip is the attach node's farthest descendant, within 400 units; a weapon whose farthest node is 8 units or less away has none.
 *
 * @param apRoot The body's 3D root.
 * @param acpAttachName The attach node's name for that side (WEAPON or SHIELD).
 * @param acpHandName The hand node's name for that side.
 * @param aSide Receives what was found; anything not found stays null.
 */
void FindHeldNodes(void* apRoot, const char* acpAttachName, const char* acpHandName, HeldSide& aSide) noexcept
{
    aSide = HeldSide{};

    if (void* pHand = FindShallowest(apRoot, acpHandName))
    {
        aSide.pHand = pHand;
        aSide.pHandVTable = *static_cast<void**>(pHand);
    }

    void* pAttach = FindShallowest(apRoot, acpAttachName);
    if (!pAttach)
        return;

    aSide.pAttach = pAttach;
    aSide.pAttachVTable = *static_cast<void**>(pAttach);

    // A weapon made of several nodes (a bow's limbs, a staff's head) has a far node to track, an actual position.
    // A single-mesh weapon has none, and only its bound describes the blade.
    const glm::vec3 grip = ToGlm(At<NiTransform>(pAttach, kWorldOffset).translate);
    float best = 0.f;

    VisitBelow(pAttach, 256, [&](void* pObject) {
        const float d = glm::distance(grip, ToGlm(At<NiTransform>(pObject, kWorldOffset).translate));
        if (d > best && d < 400.f)
        {
            best = d;
            aSide.pTipNode = pObject;
        }
    });

    if (aSide.pTipNode && best > 8.f)
    {
        aSide.pTipVTable = *static_cast<void**>(aSide.pTipNode);
        return;
    }

    aSide.pTipNode = nullptr;
    aSide.UseBound = false; // see ReadHeldSegments: nothing is read from a bound on the per-frame path
}

// Per frame. Nothing here searches, and nothing here makes a virtual call.
void ReadHeldSegments(const HeldSide& acSide, Segment& aWeapon, Segment& aHand) noexcept
{
    aWeapon.Valid = false;
    aHand.Valid = false;

    if (HasSameVTable(acSide.pHand, acSide.pHandVTable))
    {
        const glm::vec3 p = ToGlm(At<NiTransform>(acSide.pHand, kWorldOffset).translate);
        if (std::isfinite(p.x))
        {
            aHand.A = p;
            aHand.B = p;
            aHand.Valid = true;
        }
    }

    if (!HasSameVTable(acSide.pAttach, acSide.pAttachVTable))
        return;

    const glm::vec3 grip = ToGlm(At<NiTransform>(acSide.pAttach, kWorldOffset).translate);
    if (!std::isfinite(grip.x))
        return;

    glm::vec3 tip = grip;

    if (HasSameVTable(acSide.pTipNode, acSide.pTipVTable))
    {
        tip = ToGlm(At<NiTransform>(acSide.pTipNode, kWorldOffset).translate);
    }
    else
    {
        // No far node, so no blade segment; the hand segment still covers this side.
        // The world bound is not read here: a raw read every frame, on nodes that may be freed, is a crash risk.
        return;
    }

    if (!std::isfinite(tip.x) || glm::distance(grip, tip) > 400.f)
        return;

    aWeapon.A = grip;
    aWeapon.B = tip;
    aWeapon.Valid = true;
}

// Locks ResolveHolding's cache: actor work runs on several threads ("Actors are multi-threaded" in BehaviorVar::Patch).
// Unlocked concurrent insert and erase on an unordered_map corrupts the heap, and the crash then shows up later in game code.
// ResolveHolding returns a copy, so nothing keeps a pointer into the map after the lock is released.
std::mutex s_heldLock;

bool ResolveHolding(Actor* apActor, Holding& aOut) noexcept
{
    static std::unordered_map<uint32_t, Holding> s_held;

    if (!apActor)
        return false;
    void* pRoot = apActor->GetNiNode();
    if (!pRoot)
        return false;

    const auto now = std::chrono::steady_clock::now();

    std::lock_guard lock(s_heldLock);

    Holding& held = s_held[apActor->formID];

    // Twice a second, or whenever the 3D was rebuilt under us. Everything else is reads.
    if (held.pRoot != pRoot || now >= held.SearchAt)
    {
        held.pRoot = pRoot;
        held.SearchAt = now + std::chrono::milliseconds(500);
        FindHeldNodes(pRoot, "WEAPON", "NPC R Hand [RHnd]", held.Right);
        FindHeldNodes(pRoot, "SHIELD", "NPC L Hand [LHnd]", held.Left);
    }

    ReadHeldSegments(held.Right, held.RightWeapon, held.RightHand);
    ReadHeldSegments(held.Left, held.LeftWeapon, held.LeftHand);

    if (s_held.size() > 64)
    {
        for (auto it = s_held.begin(); it != s_held.end();)
            it = (it->second.SearchAt + std::chrono::seconds(10) < now) ? s_held.erase(it) : std::next(it);
    }

    aOut = held;
    return true;
}

// Everything the local player could touch this frame, filled on the game thread and read at the end of it.
std::mutex s_touchLock;

// What the Havok world holds for a copy (one ragdoll bone's body and its drawn weapon's body), and which layers collide.
// Read only, once per copy per session.
// Layouts from PLANCK's static_asserts and CommonLibVR-NG; the filter info offset is measured, not from a source.
constexpr uint32_t kCollisionObjectOffset = 0x40; // NiAVObject::collisionObject
constexpr uint32_t kCollisionBodyOffset = 0x20;   // bhkNiCollisionObject::body (bhkWorldObject)
constexpr uint32_t kHavokBodyOffset = 0x10;       // bhkWorldObject::hkBody (hkpRigidBody)
constexpr uint32_t kHkWorldOffset = 0x10;         // hkpWorldObject::world
constexpr uint32_t kFilterInfoOffset = 0x4C;      // hkpWorldObject::collidable.broadPhaseHandle.collisionFilterInfo
constexpr uint32_t kMotionTypeOffset = 0x160;     // hkpEntity::motion.type

// The Havok body behind a node, or null. Every pointer is checked before it is followed: this runs once per copy.
uint8_t* HavokBodyOf(void* apNode) noexcept
{
    if (!apNode || !ReadableMemory::IsReadable(static_cast<uint8_t*>(apNode) + kCollisionObjectOffset, sizeof(void*)))
        return nullptr;
    void* pCollision = At<void*>(apNode, kCollisionObjectOffset);
    if (!pCollision || !ReadableMemory::IsReadable(pCollision, 0x28))
        return nullptr;
    void* pBody = At<void*>(pCollision, kCollisionBodyOffset);
    if (!pBody || !ReadableMemory::IsReadable(pBody, 0x18))
        return nullptr;
    auto* pHavok = At<uint8_t*>(pBody, kHavokBodyOffset);
    if (!pHavok || !ReadableMemory::IsReadable(pHavok, kMotionTypeOffset + 1))
        return nullptr;
    return pHavok;
}

// The bhkRigidBody of a node known to be alive (a rig node checked by vtable every frame, or a referenced weapon node).
// It skips IsReadable, a VirtualQuery that costs milliseconds per call here and is far too slow for these per-frame paths.
// A live node holds its collision object, which holds its body.
void* BhkBodyOfLive(void* apNode) noexcept
{
    void* pCollision = apNode ? At<void*>(apNode, kCollisionObjectOffset) : nullptr;
    return pCollision ? At<void*>(pCollision, kCollisionBodyOffset) : nullptr;
}

// The Havok body of such a node, through its bhkRigidBody.
uint8_t* HavokBodyOfLive(void* apNode) noexcept
{
    void* pBody = BhkBodyOfLive(apNode);
    return pBody ? At<uint8_t*>(pBody, kHavokBodyOffset) : nullptr;
}

std::string DescribeHavokBody(const char* acpWhat, void* apNode, const uint8_t* apHavok) noexcept
{
    const uint32_t filter = At<uint32_t>(const_cast<uint8_t*>(apHavok), kFilterInfoOffset);
    const char* pName = GetName(apNode);
    return fmt::format("{} '{}': layer {}, group {}, collision {}, motion type {}, {}", acpWhat, pName && ReadableMemory::IsReadable(pName, 1) ? pName : "?", filter & 0x7F, filter >> 16,
                       (filter & (1u << 14)) ? "off" : "on", At<uint8_t>(const_cast<uint8_t*>(apHavok), kMotionTypeOffset),
                       At<void*>(const_cast<uint8_t*>(apHavok), kHkWorldOffset) ? "in the world" : "not in the world");
}

// Logs once per copy what physics bodies its ragdoll and its drawn weapon have (the rig tests read this line).
void LogPhysicsOnce(const uint32_t aFormId, const Rig& acRig) noexcept
{
    static std::unordered_set<uint32_t> s_logged;
    // A drawn weapon hangs below the attach node; wait for one.
    if (s_logged.count(aFormId) || !acRig.Attach[1].pNode || acRig.AttachBelow[1].empty())
        return;
    s_logged.insert(aFormId);

    uint8_t* pWeaponBody = nullptr;
    void* pWeaponNode = nullptr;
    for (const RigBone& below : acRig.AttachBelow[1])
        if (below.pNode && (pWeaponBody = HavokBodyOf(below.pNode)) != nullptr)
        {
            pWeaponNode = below.pNode;
            break;
        }

    uint8_t* pBoneBody = nullptr;
    void* pBoneNode = nullptr;
    for (const RigBone& bone : acRig.Body)
        if (bone.pNode && (pBoneBody = HavokBodyOf(bone.pNode)) != nullptr)
        {
            pBoneNode = bone.pNode;
            break;
        }

    spdlog::info("PhysicsProbe: actor {:X} -- {}; {}", aFormId, pBoneBody ? DescribeHavokBody("ragdoll bone", pBoneNode, pBoneBody) : std::string("no ragdoll bone with a body"),
                 pWeaponBody ? DescribeHavokBody("drawn weapon", pWeaponNode, pWeaponBody) : fmt::format("no body under the drawn weapon ({} nodes)", acRig.AttachBelow[1].size()));
}

// The other player's drawn weapon as a physical body in this game.
//
// The copy's drawn weapon already has its own rigid body, which the game keeps out of the world.
// That body is keyframed, on the biped layer 8, in the copy's own collision group, so it never hits its owner's ragdoll.
// Layer 8 collides with clutter, weapons, bipeds, props and HIGGS's hands and weapons (56), not with walls or capsules.
// While the weapon is drawn, the body is added to the world and moved each frame to where the weapon is drawn.
// HIGGS drives the player's own weapon body the same way (hand.cpp, MoveHandAndWeaponCollision).
//
// The weapon's node and its body wrapper stay referenced while the body is in the world, so neither is freed under physics.
// The body leaves the world at the first frame end where the copy was not posed or its weapon is not fully drawn.
// It also leaves when the node no longer hangs under the copy's hand, or when the copy's ragdoll is in another world.
constexpr uint32_t kBhkWorldOfHkpWorldOffset = 0x430;   // ahkpWorld::m_userData (bhkWorld)
constexpr uint32_t kWorldLockOffset = 0xC598;           // bhkWorld::worldLock
constexpr uint32_t kBodyTransformOffset = 0x170;        // hkpEntity::motion (0x150) .motionState.transform: rotation columns, then translation
constexpr uint32_t kRigidBodyTRotationOffset = 0x40;    // bhkRigidBodyT::rotation (hkQuaternion)
constexpr uint32_t kRigidBodyTTranslationOffset = 0x50; // bhkRigidBodyT::translation (hkVector4, Havok units)

constexpr uint32_t kAngularVelocityOffset = 0x240; // hkpEntity::motion (0x150) .angularVelocity; linearVelocity just before it
// The original ahkpWorld::stepDeltaTime that bhkWorld::Update calls, saved by the hook below; null until the hook is in.
using TStepDeltaTime = int(void* apHkpWorld, float aSeconds);
TStepDeltaTime* s_stepDeltaTime = nullptr;
constexpr uint32_t kBodyQuaternionOffset = 0x1E0;  // hkpEntity::motion.motionState.sweptTransform.rotation1, what the keyframe turns from
constexpr uint32_t kMaxAngularVelocityOffset = 0x21B; // hkpEntity::motion.motionState.maxAngularVelocity (hkUFloat8)

struct WeaponBody
{
    void* pNode = nullptr;     // the weapon's node, referenced
    void* pWrapper = nullptr;  // its bhkRigidBody, referenced
    uint8_t* pHavok = nullptr; // the hkpRigidBody inside it
    void* pBhkWorld = nullptr; // the world it was put in, checked (by name) when it was
    bool IsT = false;          // a bhkRigidBodyT, with its own offset from the node
    bool Seen = false;         // driven at this frame end
    bool Listening = false;    // our contact listener is on it
    uint8_t GameMaxAngularVelocity = 0; // the game's limit, put back when the body is let go
};
// Per copy and side (left, right). Touched only from the renderer's frame end and the start of a frame, both on the main thread.
std::unordered_map<uint64_t, WeaponBody> s_weaponBodies;
std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> s_weaponBodyRetryAt;

// A weapon body found at the frame end, waiting for the start of the next frame.
struct PendingWeaponBody
{
    uint64_t Key = 0;
    uint32_t FormId = 0;
    uint32_t Side = 0;
    WeaponBody Body{};
    void* pWorld = nullptr;
    alignas(16) float Position[4]{};
    alignas(16) float Rotation[4]{};
};
TiltedPhoques::Vector<PendingWeaponBody> s_pendingWeaponBodies;

// What the weapon bodies touch, from Havok's own contact callbacks on each of them.
// Havok raises them during its step, possibly on worker threads, so they only record what touched what.
// They use a lock of their own, never held while waiting for the world's; the frame end reports the contacts.
// Layout: Havok 2010's hkpContactListener (slots 0-2, as PLANCK overrides them and CommonLibVR-NG lists them) and its events.
constexpr uint32_t kEventBodiesOffset = 0x08;       // hkpCollisionEvent::bodies[2]
constexpr uint32_t kEventContactPointOffset = 0x28; // hkpContactPointEvent::contactPoint (hkContactPoint, position first)

struct WeaponContact
{
    const void* pBodies[2]{};
    uint32_t Filters[2]{};
    uint8_t MotionTypes[2]{};
    glm::vec3 Point{};          // Havok units
    glm::vec3 Velocities[2]{};  // each body's linear velocity, Havok units a second
    // Per body: 1 if it is one of HIGGS's own bodies (hands, equipped weapon), 2 if one of them holds it, else 0.
    // HiggsAt is where that HIGGS body is, in Havok units.
    uint8_t HiggsKind[2]{};
    glm::vec3 HiggsAt[2]{};
};

// A clash: the other player's weapon met one of the local player's HIGGS bodies, or something one of them holds.
// It is queued at the frame end; CharacterService takes it to play the pulse and send it.
struct PendingClash
{
    uint32_t FormId;
    uint8_t Side;
    glm::vec3 Point; // game units
    float Speed;     // game units a second
    glm::vec3 Hand;  // game units: the HIGGS body, which says which of the player's hands it was
    bool Start;      // the two started touching (a meeting); otherwise still touching
    bool Held;       // what met it is held up with HIGGS's grab, not one of HIGGS's own bodies
};
std::mutex s_clashesLock;
std::vector<PendingClash> s_clashes;
// HIGGS's layer: only the local player's hands and the body HIGGS gives the equipped weapon are on it.
constexpr uint32_t kHiggsLayer = 56;
constexpr uint32_t kBodyTranslationOffset = 0x1A0; // hkpEntity::motion.motionState.transform.translation

bool IsHiggsBody(const uint8_t* apBody) noexcept
{
    return apBody && (*reinterpret_cast<const uint32_t*>(apBody + kFilterInfoOffset) & 0x7F) == kHiggsLayer;
}

// The HIGGS body holding a dynamic body through a constraint between the two (HIGGS's physics grab), or null.
// Called inside Havok's step, or under the world's lock: constraints are not added or removed then.
// Layouts from CommonLibVR-NG (hkpEntity, hkpConstraintInstance, hkConstraintInternal).
const uint8_t* HiggsBodyHolding(const uint8_t* apBody) noexcept
{
    const auto partner = [apBody](const uint8_t* apA, const uint8_t* apB) -> const uint8_t*
    {
        const uint8_t* pOther = apA == apBody ? apB : apA;
        return pOther != apBody && IsHiggsBody(pOther) ? pOther : nullptr;
    };
    // constraintsMaster: hkSmallArray<hkConstraintInternal> (data, uint16 size), 0x40 each, entities at +0x08 and +0x10.
    const uint8_t* pMaster = *reinterpret_cast<const uint8_t* const*>(apBody + 0x100);
    const uint16_t masterCount = *reinterpret_cast<const uint16_t*>(apBody + 0x108);
    if (pMaster && masterCount <= 32)
        for (uint16_t i = 0; i < masterCount; ++i)
        {
            const uint8_t* pInternal = pMaster + i * 0x40;
            if (const uint8_t* pHand = partner(*reinterpret_cast<const uint8_t* const*>(pInternal + 0x08), *reinterpret_cast<const uint8_t* const*>(pInternal + 0x10)))
                return pHand;
        }
    // constraintsSlave: hkArray<hkpConstraintInstance*> (data, int32 size), entities at +0x28 and +0x30.
    const auto* const* ppSlaves = *reinterpret_cast<const uint8_t* const* const*>(apBody + 0x110);
    const int32_t slaveCount = *reinterpret_cast<const int32_t*>(apBody + 0x118);
    if (ppSlaves && slaveCount > 0 && slaveCount <= 32)
        for (int32_t i = 0; i < slaveCount; ++i)
            if (const uint8_t* pInstance = ppSlaves[i])
                if (const uint8_t* pHand = partner(*reinterpret_cast<const uint8_t* const*>(pInstance + 0x28), *reinterpret_cast<const uint8_t* const*>(pInstance + 0x30)))
                    return pHand;
    return nullptr;
}

std::mutex s_contactsLock;
std::array<WeaponContact, 64> s_contacts{};
size_t s_contactCount = 0;

// Recent points (Havok units) where this player's HIGGS bodies, or what they hold, touched another player's weapon body.
// IsWeaponTouchAt uses them: a hit this player lands at one of these points landed on the weapon, not on its owner.
// Guarded by s_contactsLock.
struct WeaponTouch
{
    glm::vec3 Point{};
    std::chrono::steady_clock::time_point At{};
};
std::array<WeaponTouch, 32> s_recentTouches{};
size_t s_nextRecentTouch = 0;

void OnWeaponContactPoint(void*, const uint8_t* apEvent) noexcept
{
    if (!apEvent)
        return;
    WeaponContact contact{};
    for (size_t i = 0; i < 2; ++i)
    {
        contact.pBodies[i] = *reinterpret_cast<void* const*>(apEvent + kEventBodiesOffset + i * sizeof(void*));
        if (!contact.pBodies[i])
            return;
        const auto* pBody = static_cast<const uint8_t*>(contact.pBodies[i]);
        contact.Filters[i] = *reinterpret_cast<const uint32_t*>(pBody + kFilterInfoOffset);
        contact.MotionTypes[i] = pBody[kMotionTypeOffset];
        const float* pVelocity = reinterpret_cast<const float*>(pBody + 0x230); // hkpEntity::motion.linearVelocity
        contact.Velocities[i] = glm::vec3{pVelocity[0], pVelocity[1], pVelocity[2]};
        // Motion types 1-3 and 6 are dynamic: only those can be held by HIGGS's grab constraint.
        const uint8_t motionType = contact.MotionTypes[i];
        const uint8_t* pHiggs = IsHiggsBody(pBody) ? pBody : (motionType >= 1 && motionType <= 3) || motionType == 6 ? HiggsBodyHolding(pBody) : nullptr;
        if (pHiggs)
        {
            contact.HiggsKind[i] = pHiggs == pBody ? 1 : 2;
            const float* pAt = reinterpret_cast<const float*>(pHiggs + kBodyTranslationOffset);
            contact.HiggsAt[i] = glm::vec3{pAt[0], pAt[1], pAt[2]};
        }
    }
    if (const float* pPoint = *reinterpret_cast<const float* const*>(apEvent + kEventContactPointOffset))
        contact.Point = {pPoint[0], pPoint[1], pPoint[2]};

    std::lock_guard lock(s_contactsLock);
    if (contact.HiggsKind[0] != 0 || contact.HiggsKind[1] != 0)
        s_recentTouches[s_nextRecentTouch++ % s_recentTouches.size()] = {contact.Point, std::chrono::steady_clock::now()};
    for (size_t i = 0; i < s_contactCount; ++i)
        if (s_contacts[i].pBodies[0] == contact.pBodies[0] && s_contacts[i].pBodies[1] == contact.pBodies[1])
        {
            s_contacts[i].Point = contact.Point;
            return;
        }
    if (s_contactCount < s_contacts.size())
        s_contacts[s_contactCount++] = contact;
}

void IgnoreContactEvent(void*, const void*) noexcept
{
}

// Slot 0 contactPointCallback, 1 collisionAddedCallback, 2 collisionRemovedCallback; the rest are never wanted here.
void* s_contactListenerVTable[8] = {reinterpret_cast<void*>(&OnWeaponContactPoint), reinterpret_cast<void*>(&IgnoreContactEvent), reinterpret_cast<void*>(&IgnoreContactEvent),
                                    reinterpret_cast<void*>(&IgnoreContactEvent),   reinterpret_cast<void*>(&IgnoreContactEvent), reinterpret_cast<void*>(&IgnoreContactEvent),
                                    reinterpret_cast<void*>(&IgnoreContactEvent),   reinterpret_cast<void*>(&IgnoreContactEvent)};
struct ContactListenerObject
{
    void** pVTable;
};
ContactListenerObject s_contactListener{s_contactListenerVTable};

// Where each weapon body should be: set at the frame end, read right before each Havok step, possibly on another thread.
// ReleaseWeaponBody removes a body from this list before taking it out of the world.
// The release and the step's drive both hold the world's write lock, so the drive never touches a body being released.
struct WeaponTarget
{
    alignas(16) float Position[4];
    alignas(16) float Rotation[4];
    // Where the last step was to leave it: where it should be when the next step begins.
    alignas(16) float StepPosition[4];
    alignas(16) float StepRotation[4];
    bool HasStep;
    uint8_t* pHavok;
    void* pBhkWorld; // checked when the body was added; the step's own world is matched against it
};
std::mutex s_targetsLock;
std::vector<WeaponTarget> s_targets;

void SetWeaponTarget(uint8_t* apHavok, void* apBhkWorld, const float* apPosition, const float* apRotation) noexcept
{
    std::lock_guard lock(s_targetsLock);
    auto it = std::find_if(s_targets.begin(), s_targets.end(), [apHavok](const WeaponTarget& acTarget) { return acTarget.pHavok == apHavok; });
    if (it == s_targets.end())
    {
        s_targets.push_back({});
        it = s_targets.end() - 1;
        it->pHavok = apHavok;
        it->HasStep = false;
    }
    it->pBhkWorld = apBhkWorld;
    std::copy_n(apPosition, 4, it->Position);
    std::copy_n(apRotation, 4, it->Rotation);
}

void ForgetWeaponTarget(const uint8_t* apHavok) noexcept
{
    std::lock_guard lock(s_targetsLock);
    s_targets.erase(std::remove_if(s_targets.begin(), s_targets.end(), [apHavok](const WeaponTarget& acTarget) { return acTarget.pHavok == apHavok; }), s_targets.end());
}

const char* RttiNameOf(void* apObject) noexcept
{
    if (!apObject || !ReadableMemory::IsReadable(apObject, sizeof(void*)))
        return nullptr;
    auto** ppVTable = *static_cast<void***>(apObject);
    if (!ppVTable || !ReadableMemory::IsReadable(ppVTable + kVTableGetRttiSlot, sizeof(void*)))
        return nullptr;
    using TGetRtti = const char**(__fastcall*)(void*);
    const char** ppRtti = static_cast<TGetRtti>(ppVTable[kVTableGetRttiSlot])(apObject);
    return ppRtti && ReadableMemory::IsReadable(ppRtti, sizeof(void*)) && ppRtti[0] && ReadableMemory::IsReadable(ppRtti[0], 1) ? ppRtti[0] : nullptr;
}

// A bhkWorld's RTTI name starts so; bhkWorldM's too.
constexpr char kBhkWorldRttiName[] = "bhkWorld";

/**
 * Find a bhkWorld's own lock, which guards its Havok world.
 *
 * @param apBhkWorld The bhkWorld.
 * @return Its lock, which lies inside it.
 */
BSReadWriteLock* WorldLockOf(void* apBhkWorld) noexcept
{
    return reinterpret_cast<BSReadWriteLock*>(static_cast<uint8_t*>(apBhkWorld) + kWorldLockOffset);
}

/**
 * Check if a world lock is taken by a thread other than this one, so taking it here would wait.
 * A lock this thread holds for writing does not count: the game lets its writer take it again.
 *
 * @param acWorldLock The lock, read as it is now.
 * @return True when another thread holds it, for reading or writing.
 */
bool IsHeldByAnotherThread(const volatile BSReadWriteLock& acWorldLock) noexcept
{
    return acWorldLock.uiWriterThread != GetCurrentThreadId() && acWorldLock.uiLock != 0;
}

/**
 * Find the bhkWorld that owns a Havok world, checked by its RTTI name because the caller takes its lock.
 *
 * @param apHkpWorld The Havok world, or null.
 * @return The bhkWorld, or null when the link to it or its lock cannot be read, or it is not a bhkWorld.
 */
void* BhkWorldOf(void* apHkpWorld) noexcept
{
    if (!apHkpWorld || !ReadableMemory::IsReadable(static_cast<uint8_t*>(apHkpWorld) + kBhkWorldOfHkpWorldOffset, sizeof(void*)))
        return nullptr;
    void* pWorld = At<void*>(apHkpWorld, kBhkWorldOfHkpWorldOffset);
    const char* pName = RttiNameOf(pWorld);
    const bool cIsBhkWorld = pName && std::strncmp(pName, kBhkWorldRttiName, std::size(kBhkWorldRttiName) - 1) == 0;
    if (!cIsBhkWorld || !ReadableMemory::IsReadable(WorldLockOf(pWorld), sizeof(BSReadWriteLock)))
        return nullptr;
    return pWorld;
}

/**
 * A bhkWorld's world lock held for writing for as long as this lives, so the game's Havok threads keep out of the world meanwhile.
 */
class WorldWriteLock
{
public:
    /**
     * Take a bhkWorld's world lock for writing, waiting for it if another thread holds it.
     *
     * @param apBhkWorld The bhkWorld (BhkWorldOf), or null, which takes nothing.
     */
    explicit WorldWriteLock(void* apBhkWorld) noexcept
    {
        if (!apBhkWorld)
            return;
        m_pWorldLock = WorldLockOf(apBhkWorld);
        m_pWorldLock->LockForWrite();
    }

    /**
     * Give the world lock back, when one was taken.
     */
    ~WorldWriteLock() noexcept
    {
        if (m_pWorldLock)
            m_pWorldLock->UnlockForWrite();
    }

    WorldWriteLock(const WorldWriteLock&) = delete;
    WorldWriteLock& operator=(const WorldWriteLock&) = delete;

    /**
     * Check if the world lock was taken.
     *
     * @return False when the constructor was given no bhkWorld.
     */
    [[nodiscard]] bool Held() const noexcept { return m_pWorldLock != nullptr; }

private:
    BSReadWriteLock* m_pWorldLock = nullptr; // the bhkWorld's lock this holds, or null
};

// Where the body must be for the weapon to sit where it is drawn, in Havok units.
// That is the node's world transform, times the body's own offset for a bhkRigidBodyT (as in HIGGS's GetRigidBodyTLocalTransform).
void WeaponBodyTarget(const WeaponBody& acBody, const float aHavokScale, float* apPosition, float* apRotation) noexcept
{
    const NiTransform& node = At<NiTransform>(acBody.pNode, kWorldOffset);
    glm::mat3 rotation = ToGlm(node.rotate);
    glm::vec3 position = ToGlm(node.translate);
    if (acBody.IsT)
    {
        const float* pLocalRotation = reinterpret_cast<const float*>(static_cast<uint8_t*>(acBody.pWrapper) + kRigidBodyTRotationOffset);
        const float* pLocalTranslation = reinterpret_cast<const float*>(static_cast<uint8_t*>(acBody.pWrapper) + kRigidBodyTTranslationOffset);
        const glm::quat localRotation{pLocalRotation[3], pLocalRotation[0], pLocalRotation[1], pLocalRotation[2]};
        const glm::vec3 localTranslation = glm::vec3{pLocalTranslation[0], pLocalTranslation[1], pLocalTranslation[2]} / aHavokScale;
        position += rotation * (localTranslation * node.scale);
        rotation = rotation * glm::mat3_cast(localRotation);
    }
    const glm::quat quaternion = glm::normalize(glm::quat_cast(rotation));
    position *= aHavokScale;
    apPosition[0] = position.x;
    apPosition[1] = position.y;
    apPosition[2] = position.z;
    apPosition[3] = 0.f;
    apRotation[0] = quaternion.x;
    apRotation[1] = quaternion.y;
    apRotation[2] = quaternion.z;
    apRotation[3] = quaternion.w;
}

// hkMotionState::transform's rotation: three hkVector4 columns.
glm::quat BodyRotation(const uint8_t* apHavok) noexcept
{
    const float* pColumns = reinterpret_cast<const float*>(apHavok + kBodyTransformOffset);
    const glm::mat3 rotation{glm::vec3{pColumns[0], pColumns[1], pColumns[2]}, glm::vec3{pColumns[4], pColumns[5], pColumns[6]}, glm::vec3{pColumns[8], pColumns[9], pColumns[10]}};
    return glm::normalize(glm::quat_cast(rotation));
}

float DegreesBetween(const glm::quat& acA, const glm::quat& acB) noexcept
{
    const float cosHalf = std::min(1.f, std::fabs(glm::dot(acA, acB)));
    return glm::degrees(2.f * std::acos(cosHalf));
}

glm::vec3 BodyPosition(const uint8_t* apHavok, const float aHavokScale) noexcept
{
    const float* pTranslation = reinterpret_cast<const float*>(apHavok + kBodyTransformOffset + 0x30);
    return glm::vec3{pTranslation[0], pTranslation[1], pTranslation[2]} / aHavokScale;
}

// Whether to log a weapon body going in or out of the world: at most every ten seconds per weapon and direction.
// A body that flickers between usable and not would otherwise log two lines a frame.
bool ShouldLogWeaponBody(const uint64_t aKey, const bool aIn) noexcept
{
    static std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> s_quietUntil;
    const auto cNow = std::chrono::steady_clock::now();
    auto& quietUntil = s_quietUntil[aKey << 1 | (aIn ? 1 : 0)];
    if (cNow < quietUntil)
        return false;
    quietUntil = cNow + std::chrono::seconds(10);
    return true;
}

// False when the body is still in a world afterwards (its world was busy): the record is kept, to be tried again next frame.
// Dropping the record then would leave the body in the world with our listener, and the next frame takes it for someone else's.
bool ReleaseWeaponBody(const uint64_t aKey, WeaponBody& aBody, const char* acpWhy) noexcept
{
    if (!aBody.pHavok)
        return true;
    ForgetWeaponTarget(aBody.pHavok);
    HavokCalls::TRemoveEntity* pRemoveEntity = HavokCalls::RemoveEntity();
    HavokCalls::TContactListener* pRemoveContactListener = HavokCalls::RemoveContactListener();
    void* pHkpWorld = At<void*>(aBody.pHavok, kHkWorldOffset);
    if (pHkpWorld && pRemoveEntity)
    {
        WorldWriteLock lock(BhkWorldOf(pHkpWorld));
        // Read again under the lock: the game may have taken it out (a cell unloading) in the meantime.
        if (lock.Held() && At<void*>(aBody.pHavok, kHkWorldOffset) == pHkpWorld)
        {
            if (aBody.Listening && pRemoveContactListener)
                pRemoveContactListener(aBody.pHavok, &s_contactListener);
            aBody.Listening = false;
            aBody.pHavok[kMaxAngularVelocityOffset] = aBody.GameMaxAngularVelocity;
            bool removed = false;
            pRemoveEntity(pHkpWorld, &removed, aBody.pHavok);
        }
    }
    if (At<void*>(aBody.pHavok, kHkWorldOffset))
    {
        static std::unordered_set<uint64_t> s_saidWaiting;
        if (s_saidWaiting.insert(aKey).second)
            spdlog::info("VRWeaponBody: actor {:X} {} weapon body could not be taken out yet ({}; its world was busy); tried again next frame",
                         static_cast<uint32_t>(aKey >> 1), (aKey & 1) ? "right" : "left", acpWhy);
        return false;
    }
    // Out of every world already: nothing simulates it, so the listener comes off without a lock.
    if (aBody.Listening && pRemoveContactListener)
        pRemoveContactListener(aBody.pHavok, &s_contactListener);
    aBody.Listening = false;
    aBody.pHavok[kMaxAngularVelocityOffset] = aBody.GameMaxAngularVelocity;
    if (ShouldLogWeaponBody(aKey, false))
        spdlog::info("VRWeaponBody: actor {:X} {} weapon body out of the world ({})", static_cast<uint32_t>(aKey >> 1), (aKey & 1) ? "right" : "left", acpWhy);
    static_cast<NiRefObject*>(aBody.pWrapper)->DecRef();
    static_cast<NiRefObject*>(aBody.pNode)->DecRef();
    aBody = {};
    return true;
}

// Whether a node hangs below another, up to six levels up.
// A drawn weapon's node sits two or three levels below the hand's "WEAPON" node; a sheathed one hangs off the sheath.
bool HangsUnder(void* apNode, void* apAncestor) noexcept
{
    void* pNode = apNode;
    for (int depth = 0; pNode && depth < 6; ++depth)
    {
        pNode = At<void*>(pNode, kParentOffset);
        if (pNode == apAncestor)
            return true;
    }
    return false;
}

// Adds the copy's drawn weapons to the Havok world and sets where the step drives them. Called right after the copy is posed.
void UpdateWeaponBodies(const uint32_t aFormId, Actor* apActor, const Rig& acRig) noexcept
{
    const float havokScale = HavokCalls::WorldScale();
    const bool cHasAddEntity = HavokCalls::AddEntity() != nullptr;
    const bool cHasSetPositionAndRotation = HavokCalls::SetPositionAndRotation() != nullptr;
    if (!s_stepDeltaTime || !(havokScale > 0.f) || !cHasAddEntity || !cHasSetPositionAndRotation)
    {
        static bool s_said = false;
        if (!s_said)
        {
            s_said = true;
            spdlog::error("VRWeaponBody: a Havok address did not resolve (step hook {}, scale {}, addEntity {}, setPositionAndRotation {}); weapons stay out of the world",
                          s_stepDeltaTime != nullptr, havokScale > 0.f, cHasAddEntity, cHasSetPositionAndRotation);
        }
        return;
    }

    // The copy's ragdoll says which world it is in; nothing is added without one.
    void* pCopyWorld = nullptr;
    for (const RigBone& bone : acRig.Body)
        if (uint8_t* pBone = bone.pNode ? HavokBodyOfLive(bone.pNode) : nullptr)
            if ((pCopyWorld = At<void*>(pBone, kHkWorldOffset)) != nullptr)
                break;

    // Out means weapon state 3 (drawn), 4 (asked to sheathe) or 5 (sheathing); the node hanging under the hand decides.
    // State 4 counts: a copy's own AI asks to sheathe, but its graph only follows its owner's actions and may never do it.
    const bool cOut = apActor->actorState.IsWeaponInHand();
    for (uint32_t side = 0; side < 2; ++side)
    {
        const uint64_t key = (static_cast<uint64_t>(aFormId) << 1) | side;
        void* pAttach = acRig.Attach[side].pNode;

        // The weapon's node and body as the rig has them now.
        void* pNode = nullptr;
        uint8_t* pHavok = nullptr;
        if (pAttach)
            for (const RigBone& below : acRig.AttachBelow[side])
                if (below.pNode && (pHavok = HavokBodyOfLive(below.pNode)) != nullptr)
                {
                    pNode = below.pNode;
                    break;
                }
        const bool cInHand = pNode && HangsUnder(pNode, pAttach);
        if (!cOut || !cInHand)
        {
            pNode = nullptr;
            pHavok = nullptr;
        }

        auto it = s_weaponBodies.find(key);
        if (it != s_weaponBodies.end())
        {
            WeaponBody& body = it->second;
            void* pBodyWorld = At<void*>(body.pHavok, kHkWorldOffset);
            const char* pWhy = !cOut                               ? "the weapon is not out"
                               : body.pHavok != pHavok             ? "another weapon or none in the hand"
                               : !pCopyWorld || pBodyWorld != pCopyWorld ? "the copy is in another world, or the game took the body out"
                                                                   : nullptr;
            if (pWhy)
            {
                if (!ReleaseWeaponBody(key, body, pWhy))
                    continue;
                s_weaponBodies.erase(it);
                it = s_weaponBodies.end();
            }
        }
        if (!pHavok || !pCopyWorld)
            continue;

        alignas(16) float position[4];
        alignas(16) float rotation[4];
        if (it == s_weaponBodies.end())
        {
            static std::unordered_set<uint64_t> s_saidBusy;
            if (At<void*>(pHavok, kHkWorldOffset) != nullptr)
            {
                // Someone else put it in a world; it is theirs.
                if (s_saidBusy.insert(key).second)
                    spdlog::info("VRWeaponBody: actor {:X} {} weapon body is already in a world; left alone", aFormId, side ? "right" : "left");
                continue;
            }
            // A failed add is tried again after five seconds, not every frame: the checks below are slow ones.
            const auto cNowAdd = std::chrono::steady_clock::now();
            if (const auto retry = s_weaponBodyRetryAt.find(key); retry != s_weaponBodyRetryAt.end() && cNowAdd < retry->second)
                continue;
            s_weaponBodyRetryAt[key] = cNowAdd + std::chrono::seconds(5);
            void* pBhkWorld = BhkWorldOf(pCopyWorld);
            if (!pBhkWorld)
            {
                if (s_saidBusy.insert(key).second)
                    spdlog::warn("VRWeaponBody: actor {:X}: the world its ragdoll is in has no bhkWorld behind it; its weapon stays out", aFormId);
                continue;
            }

            WeaponBody body;
            body.pNode = pNode;
            body.pWrapper = At<void*>(At<void*>(pNode, kCollisionObjectOffset), kCollisionBodyOffset);
            body.pHavok = pHavok;
            body.pBhkWorld = pBhkWorld;
            const char* pWrapperClass = RttiNameOf(body.pWrapper);
            body.IsT = pWrapperClass && std::strcmp(pWrapperClass, "bhkRigidBodyT") == 0;
            if (!pWrapperClass || (std::strcmp(pWrapperClass, "bhkRigidBody") != 0 && !body.IsT) || !ReadableMemory::IsReadable(pHavok, kBodyQuaternionOffset + 0x10))
            {
                if (s_saidBusy.insert(key).second)
                    spdlog::warn("VRWeaponBody: actor {:X} {} weapon's body is a {}, not a rigid body; left out", aFormId, side ? "right" : "left", pWrapperClass ? pWrapperClass : "?");
                continue;
            }
            WeaponBodyTarget(body, havokScale, position, rotation);
            PendingWeaponBody pending{};
            pending.Key = key;
            pending.FormId = aFormId;
            pending.Side = side;
            pending.Body = body;
            pending.pWorld = pCopyWorld;
            std::copy_n(position, 4, pending.Position);
            std::copy_n(rotation, 4, pending.Rotation);
            static_cast<NiRefObject*>(body.pNode)->IncRef();
            static_cast<NiRefObject*>(body.pWrapper)->IncRef();
            s_pendingWeaponBodies.push_back(pending);
            continue;
        }

        // Only the target is set here; DriveWeaponBodiesBeforeStep drives the body right before Havok's step, as HIGGS does.
        // A velocity set here at the frame end is not the one Havok integrates, so the body would never settle.
        WeaponBody& body = it->second;
        body.Seen = true;
        WeaponBodyTarget(body, havokScale, position, rotation);
        SetWeaponTarget(body.pHavok, body.pBhkWorld, position, rotation);

        // Every 5 s: how far the body is from where the weapon is drawn, and where its centre of mass is held.
        // The rig tests read this line, and live-check aims its swings at that centre.
        static std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> s_nextGapLog;
        const auto cNow = std::chrono::steady_clock::now();
        if (auto& nextGapLog = s_nextGapLog[key]; cNow >= nextGapLog)
        {
            nextGapLog = cNow + std::chrono::seconds(5);
            const glm::vec3 wanted = glm::vec3{position[0], position[1], position[2]} / havokScale;
            const glm::quat target{rotation[3], rotation[0], rotation[1], rotation[2]};
            // Computed from the target: between steps the game moves the body to where its animation holds the sword.
            const float* pCentreLocal = reinterpret_cast<const float*>(body.pHavok + kBodyTransformOffset + 0x80);
            const glm::vec3 centre = wanted + glm::mat3_cast(target) * (glm::vec3{pCentreLocal[0], pCentreLocal[1], pCentreLocal[2]} / havokScale);
            spdlog::info("VRWeaponBody: actor {:X} {} weapon body {:.1f} units from where the weapon is drawn; its centre of mass at ({:.1f})", aFormId,
                         side ? "right" : "left", glm::length(BodyPosition(body.pHavok, havokScale) - wanted), centre);
        }
    }
}

// Puts the weapon bodies of the last frame in the world, at the start of a frame, when no job is running.
// PLANCK answers an add with an SKSE task, and adding at the frame end could not get its lock: a running task that reads the world waits for this thread's world lock.
// A job can change the weapon after the frame end, so each is looked at again here, and the references taken then are the ones the body keeps.
void AddPendingBodies() noexcept
{
    if (s_pendingWeaponBodies.empty())
        return;

    // UpdateWeaponBodies queues a body only once the scale, addEntity and setPositionAndRotation resolved.
    HavokCalls::TAddEntity* pAddEntity = HavokCalls::AddEntity();
    HavokCalls::TSetPositionAndRotation* pSetPositionAndRotation = HavokCalls::SetPositionAndRotation();
    HavokCalls::TContactListener* pAddContactListener = HavokCalls::AddContactListener();
    HavokCalls::TRealToUFloat8* pToUFloat8 = HavokCalls::RealToUFloat8();
    const float havokScale = HavokCalls::WorldScale();

    for (PendingWeaponBody& pending : s_pendingWeaponBodies)
    {
        WeaponBody& body = pending.Body;
        uint8_t* pHavok = body.pHavok;
        void* pCollision = At<void*>(body.pNode, kCollisionObjectOffset);
        const bool cSameBody = pCollision && At<void*>(pCollision, kCollisionBodyOffset) == body.pWrapper;
        bool added = false;
        if (cSameBody && BhkWorldOf(pending.pWorld) == body.pBhkWorld)
        {
            WorldWriteLock lock(body.pBhkWorld);
            if (!lock.Held() || At<void*>(pHavok, kHkWorldOffset) != nullptr)
            {
                static_cast<NiRefObject*>(body.pWrapper)->DecRef();
                static_cast<NiRefObject*>(body.pNode)->DecRef();
                continue;
            }
            pSetPositionAndRotation(pHavok, pending.Position, pending.Rotation);
            // The game caps its weapon body at 31.6 rad/s, slower than a swung sword, so the keyframe never catches up.
            // HIGGS gives its own weapon bodies 500 rad/s; so does this while the body is ours.
            body.GameMaxAngularVelocity = pHavok[kMaxAngularVelocityOffset];
            if (pToUFloat8)
            {
                constexpr float cMaxAngularVelocity = 500.f;
                pToUFloat8(pHavok[kMaxAngularVelocityOffset], cMaxAngularVelocity);
            }
            pAddEntity(pending.pWorld, pHavok, 1); // HK_ENTITY_ACTIVATION_DO_ACTIVATE
            if (pAddContactListener)
            {
                pAddContactListener(pHavok, &s_contactListener);
                body.Listening = true;
            }
            added = true;
        }
        if (!added)
        {
            static_cast<NiRefObject*>(body.pWrapper)->DecRef();
            static_cast<NiRefObject*>(body.pNode)->DecRef();
            continue;
        }
        body.Seen = true;
        s_weaponBodies[pending.Key] = body;
        s_weaponBodyRetryAt.erase(pending.Key);
        const uint32_t filter = At<uint32_t>(pHavok, kFilterInfoOffset);
        const char* pName = GetName(body.pNode);
        const char* pClass = RttiNameOf(body.pWrapper);
        // Read back from where Havok keeps it: 0 here says the transform is read at the right offset.
        const float placedOff = glm::length(BodyPosition(pHavok, havokScale) - glm::vec3{pending.Position[0], pending.Position[1], pending.Position[2]} / havokScale);
        if (ShouldLogWeaponBody(pending.Key, true))
            spdlog::info("VRWeaponBody: actor {:X} {} weapon '{}' ({}) is a body in the world now: layer {}, group {}, motion type {}; placed, it reads {:.1f} units from where it was put; "
                         "hkpRigidBody at {}",
                         pending.FormId, pending.Side ? "right" : "left", pName && ReadableMemory::IsReadable(pName, 1) ? pName : "?", pClass ? pClass : "?", filter & 0x7F, filter >> 16,
                         At<uint8_t>(pHavok, kMotionTypeOffset), placedOff, fmt::ptr(pHavok));
    }
    s_pendingWeaponBodies.clear();
}

// Right before Havok steps a world, wakes every weapon body in it and keyframes it to where its weapon was last drawn.
// The keyframe covers exactly the time of this step. Called from inside bhkWorld::Update.
// The write lock is taken only if free or already held by this thread: waiting could deadlock on this thread's own read lock.
// Otherwise this step goes undriven.
void DriveWeaponBodiesBeforeStep(void* apHkpWorld, const float aSeconds) noexcept
{
    if (!(aSeconds > 0.f))
        return;
    {
        std::lock_guard lock(s_targetsLock);
        if (s_targets.empty())
            return;
    }
    HavokCalls::TSetPositionAndRotation* pSetPositionAndRotation = HavokCalls::SetPositionAndRotation();
    HavokCalls::TActivate* pActivate = HavokCalls::Activate();
    const float havokScale = HavokCalls::WorldScale();
    if (!pSetPositionAndRotation || !pActivate || !(havokScale > 0.f))
        return;

    // The world being stepped is alive; its bhkWorld is trusted only if one of our bodies was added to it (checked then).
    void* pBhkWorld = At<void*>(apHkpWorld, kBhkWorldOfHkpWorldOffset);
    {
        std::lock_guard targetsLock(s_targetsLock);
        if (!pBhkWorld || std::none_of(s_targets.begin(), s_targets.end(), [pBhkWorld](const WeaponTarget& acTarget) { return acTarget.pBhkWorld == pBhkWorld; }))
            return;
    }
    if (IsHeldByAnotherThread(*WorldLockOf(pBhkWorld)))
        return;
    WorldWriteLock lock(pBhkWorld);
    if (!lock.Held())
        return;

    std::array<WeaponTarget, 8> targets;
    size_t count = 0;
    {
        std::lock_guard targetsLock(s_targetsLock);
        for (const WeaponTarget& target : s_targets)
            if (count < targets.size() && target.pBhkWorld == pBhkWorld && At<void*>(target.pHavok, kHkWorldOffset) == apHkpWorld)
                targets[count++] = target;
    }

    for (size_t i = 0; i < count; ++i)
    {
        WeaponTarget& target = targets[i];
        uint8_t* pHavok = target.pHavok;
        // Awake, as HIGGS keeps its own weapon bodies: a sleeping body ignores the velocity a keyframe gives it.
        pActivate(pHavok);
        const glm::mat3 targetRotation = glm::mat3_cast(glm::quat{target.Rotation[3], target.Rotation[0], target.Rotation[1], target.Rotation[2]});
        const glm::vec3 targetPosition{target.Position[0], target.Position[1], target.Position[2]};
        const float* pColumns = reinterpret_cast<const float*>(pHavok + kBodyTransformOffset);
        const glm::mat3 bodyRotation{glm::vec3{pColumns[0], pColumns[1], pColumns[2]}, glm::vec3{pColumns[4], pColumns[5], pColumns[6]},
                                     glm::vec3{pColumns[8], pColumns[9], pColumns[10]}};
        const glm::vec3 bodyPosition{pColumns[12], pColumns[13], pColumns[14]};

        // Further than a sword's length from the target is a jump (a teleport, a load), not a swing: placed, not swept.
        if (!target.HasStep || glm::length(bodyPosition - targetPosition) / havokScale > 100.f)
        {
            pSetPositionAndRotation(pHavok, target.Position, target.Rotation);
            float* pLinear = reinterpret_cast<float*>(pHavok + kAngularVelocityOffset - 0x10);
            float* pAngular = reinterpret_cast<float*>(pHavok + kAngularVelocityOffset);
            std::fill_n(pLinear, 4, 0.f);
            std::fill_n(pAngular, 4, 0.f);
        }
        else
        {
            // The step starts from where the last step left the body.
            // Between steps the game moves the body to where its animation holds the sword (bhkRigidBody setters, worker thread).
            // Swept from there, it would cut through everything nearby, so it is put back with no speed first.
            // Then it moves only as far as the drawn sword moved.
            const glm::mat3 startRotation = glm::mat3_cast(glm::quat{target.StepRotation[3], target.StepRotation[0], target.StepRotation[1], target.StepRotation[2]});
            const glm::vec3 startPosition{target.StepPosition[0], target.StepPosition[1], target.StepPosition[2]};
            glm::quat moved = glm::normalize(glm::quat_cast(bodyRotation * glm::transpose(startRotation)));
            const float movedDegrees = glm::degrees(glm::angle(moved.w < 0.f ? -moved : moved));
            const float movedUnits = glm::length(bodyPosition - startPosition) / havokScale;
            if (movedUnits > 1.f || movedDegrees > 3.f)
                pSetPositionAndRotation(pHavok, target.StepPosition, target.StepRotation);

            // The velocities that take it from there to the target over this step, computed from rotation matrices.
            // Passing the quaternion to applyHardKeyFrame instead leaves the body about 145 degrees off around one axis.
            glm::quat turn = glm::normalize(glm::quat_cast(targetRotation * glm::transpose(startRotation)));
            if (turn.w < 0.f)
                turn = -turn;
            const float angle = glm::angle(turn);
            const glm::vec3 spin = angle > 1e-5f ? glm::axis(turn) * (angle / aSeconds) : glm::vec3{};
            const float* pCentreLocal = reinterpret_cast<const float*>(pHavok + kBodyTransformOffset + 0x80);
            const glm::vec3 centreLocal{pCentreLocal[0], pCentreLocal[1], pCentreLocal[2]};
            const glm::vec3 linear = ((targetPosition + targetRotation * centreLocal) - (startPosition + startRotation * centreLocal)) / aSeconds;
            float* pLinear = reinterpret_cast<float*>(pHavok + kAngularVelocityOffset - 0x10);
            float* pAngular = reinterpret_cast<float*>(pHavok + kAngularVelocityOffset);
            pLinear[0] = linear.x, pLinear[1] = linear.y, pLinear[2] = linear.z, pLinear[3] = 0.f;
            pAngular[0] = spin.x, pAngular[1] = spin.y, pAngular[2] = spin.z, pAngular[3] = 0.f;
        }

        // This step leaves it at the target.
        {
            std::lock_guard targetsLock(s_targetsLock);
            for (WeaponTarget& stored : s_targets)
                if (stored.pHavok == pHavok)
                {
                    std::copy_n(target.Position, 4, stored.StepPosition);
                    std::copy_n(target.Rotation, 4, stored.StepRotation);
                    stored.HasStep = true;
                }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Living actors in this player's HIGGS hands, so that the others see what a hand does to them.
// HIGGS holds what it grabs with a constraint between one of its hand bodies and the grabbed body (HiggsBodyHolding).
// The constraints are read right before Havok's step, under the world lock, as the weapon bodies are driven there.
// Read from a game thread instead, they once corrupted Havok's contacts and crashed the game.
// The actors near the player and their bodies are picked at the frame end on the game's main thread, and a reference keeps each body alive for the step.

// When one of this player's hands closed on an actor, and when one was last seen holding it.
struct ActorHold
{
    std::chrono::steady_clock::time_point Since{};
    std::chrono::steady_clock::time_point SeenAt{};
    bool LetGoSaid = false;
};
// Written at the frame end and read by the game's services on other threads, so behind a lock of its own.
std::mutex s_holdsLock;
std::unordered_map<uint32_t, ActorHold> s_holds;
// Holds are looked for this often.
constexpr auto cHoldLookEvery = std::chrono::milliseconds(30);
// A hold not seen again within this has ended; a look is skipped while another thread has the world.
constexpr auto cHoldGap = std::chrono::milliseconds(250);
// No hand of the player's reaches the body of an actor farther than this from the player.
constexpr float cHoldReach = 300.f;
// The most actors near the player looked at in one look.
constexpr size_t cHoldCandidates = 16;
// The most of their bodies looked at in one look: a humanoid's ragdoll has about twenty.
constexpr size_t cHoldBodies = 512;

// An actor a hand of this player's was seen holding at a look.
struct SeenHold
{
    uint32_t FormId = 0;
    glm::vec3 HandBody{}; // where the HIGGS body holding it is, in game units
};

// One body of an actor near the player, kept alive with its node by a reference on each until the next look's bodies replace it.
// The node too, as for the weapon bodies: Havok's contact code goes from a body still in its world to its node.
struct HoldBody
{
    uint32_t FormId = 0;
    void* pNode = nullptr;
    void* pWrapper = nullptr; // the node's bhkRigidBody, which holds the Havok body
};

// What the frame end gives Havok's step to look at, and what the step saw there.
// The step takes it only under the world's lock; the frame end never holds it while it waits for that lock.
struct HoldLook
{
    std::vector<HoldBody> Bodies;
    void* pHkpWorld = nullptr; // the world the bodies are in
    void* pBhkWorld = nullptr; // its bhkWorld, checked by its class at the frame end (CachedBhkWorldOf)
    std::array<SeenHold, cHoldCandidates> Seen{};
    size_t SeenCount = 0;
    bool Answered = false; // the step has looked at these bodies, or there were none to look at
};
std::mutex s_holdLookLock;
HoldLook s_holdLook;

/**
 * Find which of this player's hands is nearer a point, as every HIGGS body belongs to one of the two.
 *
 * @param acAt The point, in game units.
 * @param aDistance Set to how far that hand is from it; left as it was when neither hand is found.
 * @return 0 left, 1 right, 2 when neither hand can be found.
 */
uint8_t NearerLocalHand(const glm::vec3& acAt, float& aDistance) noexcept
{
    uint8_t nearer = 2;
    float nearest = std::numeric_limits<float>::max();
    for (uint8_t side = 0; side < 2; ++side)
    {
        glm::vec3 hand{};
        if (!VRBodySync::LocalHandPosition(side, hand))
            continue;
        const float cDistance = glm::length(hand - acAt);
        if (cDistance < nearest)
        {
            nearest = cDistance;
            nearer = side;
        }
    }
    if (nearer != 2)
        aDistance = nearest;
    return nearer;
}

/**
 * Check whether an actor could be in one of this player's HIGGS hands, so that its bodies are worth reading.
 *
 * @param apActor The actor, or null.
 * @param apPlayer The local player.
 * @return True for a living actor with 3D within cHoldReach of the player, neither the player nor another player's copy.
 */
bool CouldBeHeld(Actor* apActor, PlayerCharacter* apPlayer) noexcept
{
    // Its own state, not Actor::IsDead: that goes through a Papyrus native, which the first frames can reach before the game has recorded any.
    if (!apActor || apActor == apPlayer || apActor->actorState.IsDeadOrDying() || !apActor->GetNiNode())
        return false;
    const ActorExtension* pExtension = apActor->GetExtension();
    if (!pExtension || pExtension->IsRemotePlayer())
        return false;
    return glm::distance(glm::vec3(apActor->position), glm::vec3(apPlayer->position)) <= cHoldReach;
}

/**
 * Collect the Havok bodies of an actor near the player that are in a world, each kept alive with its node by a reference on both.
 * On the game's main thread, where the actor's 3D is changed.
 *
 * @param apActor The actor, with 3D.
 * @param aBodies Where its bodies are added, up to cHoldBodies in all.
 * @param apHkpWorld Set to the world of the first body added, when still null.
 */
void CollectHoldBodies(Actor* apActor, std::vector<HoldBody>& aBodies, void*& apHkpWorld) noexcept
{
    // A live tree: only null checks, as PlaceCorpse walks it.
    VisitTree(apActor->GetNiNode(), 1024,
              [&](void*, void* apNode)
              {
                  void* pWrapper = apNode ? BhkBodyOfLive(apNode) : nullptr;
                  uint8_t* pHavok = pWrapper ? At<uint8_t*>(pWrapper, kHavokBodyOffset) : nullptr;
                  void* pWorld = pHavok ? At<void*>(pHavok, kHkWorldOffset) : nullptr;
                  if (!pWorld)
                      return true;
                  if (!apHkpWorld)
                      apHkpWorld = pWorld;
                  static_cast<NiRefObject*>(apNode)->IncRef();
                  static_cast<NiRefObject*>(pWrapper)->IncRef();
                  aBodies.push_back({apActor->formID, apNode, pWrapper});
                  return aBodies.size() < cHoldBodies;
              });
}

/**
 * Give back the references CollectHoldBodies took, and empty the list.
 * Never under s_holdLookLock: a body freed here leaves its world, which takes the world's lock.
 *
 * @param aBodies The bodies.
 */
void ReleaseHoldBodies(std::vector<HoldBody>& aBodies) noexcept
{
    // TEMPORARY: whether the game takes an actor's bodies out of their world when its 3D goes, or leaves that to the last reference, which can be this one.
    size_t lastReferences = 0;
    size_t stillInWorld = 0;
    uint32_t lastFormId = 0;
    for (const HoldBody& body : aBodies)
    {
        auto* pNode = static_cast<NiRefObject*>(body.pNode);
        auto* pWrapper = static_cast<NiRefObject*>(body.pWrapper);
        if (pNode->refCount == 1 || pWrapper->refCount == 1)
        {
            ++lastReferences;
            lastFormId = body.FormId;
            uint8_t* pHavok = At<uint8_t*>(body.pWrapper, kHavokBodyOffset);
            stillInWorld += pHavok && At<void*>(pHavok, kHkWorldOffset) ? 1 : 0;
        }
        pWrapper->DecRef();
        pNode->DecRef();
    }
    if (lastReferences > 0)
        spdlog::info("HeldActor: TEMPORARY this game gave back the last reference to {} bodies (the last of {:X}), {} of them still in a world", lastReferences, lastFormId,
                     stillInWorld);
    aBodies.clear();
}

/**
 * Keep which actors this player's hands held at a look, and log a hand closing on one and letting it go.
 *
 * @param acSeen The actors held at the look.
 * @param aCount How many of acSeen are filled.
 * @param aNow The time of the look.
 */
void NoteHolds(const std::array<SeenHold, cHoldCandidates>& acSeen, const size_t aCount, const std::chrono::steady_clock::time_point aNow) noexcept
{
    std::lock_guard lock(s_holdsLock);
    for (size_t i = 0; i < aCount; ++i)
    {
        const uint32_t cFormId = acSeen[i].FormId;
        ActorHold& hold = s_holds[cFormId];
        if (aNow - hold.SeenAt > cHoldGap)
        {
            hold.Since = aNow;
            float handDistance = 0.f;
            const uint8_t cSide = NearerLocalHand(acSeen[i].HandBody, handDistance);
            const Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
            const auto* pNpc = pActor ? Cast<TESNPC>(pActor->baseForm) : nullptr;
            spdlog::info("HeldActor: {:X} ({}) is in this player's {} hand", cFormId, pNpc ? pNpc->fullName.value.AsAscii() : "?",
                         cSide == 0 ? "left" : cSide == 1 ? "right" : "unknown");
        }
        hold.SeenAt = aNow;
        hold.LetGoSaid = false;
    }

    for (auto it = s_holds.begin(); it != s_holds.end();)
    {
        ActorHold& hold = it->second;
        const auto cUnseenFor = aNow - hold.SeenAt;
        if (cUnseenFor > cHoldGap && !hold.LetGoSaid)
        {
            hold.LetGoSaid = true;
            spdlog::info("HeldActor: {:X} is out of this player's hands after {} ms", it->first,
                         std::chrono::duration_cast<std::chrono::milliseconds>(hold.SeenAt - hold.Since).count());
        }
        it = cUnseenFor > std::chrono::seconds(30) ? s_holds.erase(it) : std::next(it);
    }
}

#ifdef SKYRIMVR
/**
 * Find the bhkWorld of a Havok world, kept from the last time: BhkWorldOf asks whether memory is readable, far too slow for every look.
 * Main thread only.
 *
 * @param apHkpWorld The Havok world, alive: one of the bodies just collected is in it.
 * @return Its bhkWorld (BhkWorldOf), or null when it has none.
 */
void* CachedBhkWorldOf(void* apHkpWorld) noexcept
{
    static void* s_hkpWorld = nullptr;
    static void* s_link = nullptr;
    static void* s_bhkWorld = nullptr;
    // A world freed and another made at its address links to another bhkWorld, so the link is compared too; none found is looked for again.
    void* pLink = At<void*>(apHkpWorld, kBhkWorldOfHkpWorldOffset);
    if (apHkpWorld != s_hkpWorld || pLink != s_link || !s_bhkWorld)
    {
        s_hkpWorld = apHkpWorld;
        s_link = pLink;
        s_bhkWorld = BhkWorldOf(apHkpWorld);
    }
    return s_bhkWorld;
}

/**
 * At the frame end, note the actors this player's HIGGS hands held at the last look, and give Havok's step the bodies of the actors near the player for the next.
 * At most every cHoldLookEvery, and only on the game's main thread, where cells load and unload: the actors and their 3D are read here, HIGGS's constraints in the step.
 */
void FindHeldActors() noexcept
{
    static std::chrono::steady_clock::time_point s_nextLook{};
    const auto cNow = std::chrono::steady_clock::now();
    // Before the main loop's first frame no thread is known yet, and nothing is held either; a loading screen's frames never get here (OnFrameEnd).
    if (cNow < s_nextLook || GameMainThreadId() == 0)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    ProcessLists* pLists = ProcessLists::Get();
    if (!pPlayer || !pLists)
        return;
    s_nextLook = cNow + cHoldLookEvery;

    // The bodies of the loaded actors near the player: usually none, and then the step reads nothing.
    static std::vector<HoldBody> s_bodies;
    void* pHkpWorld = nullptr;
    size_t candidateCount = 0;
    for (uint32_t i = 0; i < pLists->highActorHandleArray.length && candidateCount < cHoldCandidates; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!CouldBeHeld(pActor, pPlayer))
            continue;
        ++candidateCount;
        CollectHoldBodies(pActor, s_bodies, pHkpWorld);
    }
    // The actors this near the player are in the player's world; bodies in no bhkWorld are held by no hand.
    void* pBhkWorld = pHkpWorld ? CachedBhkWorldOf(pHkpWorld) : nullptr;
    if (!pBhkWorld)
        ReleaseHoldBodies(s_bodies);

    std::array<SeenHold, cHoldCandidates> seen{};
    size_t seenCount = 0;
    bool answered = false;
    {
        std::lock_guard lock(s_holdLookLock);
        answered = s_holdLook.Answered;
        seen = s_holdLook.Seen;
        seenCount = s_holdLook.SeenCount;
        std::swap(s_holdLook.Bodies, s_bodies);
        s_holdLook.pHkpWorld = pHkpWorld;
        s_holdLook.pBhkWorld = pBhkWorld;
        s_holdLook.SeenCount = 0;
        s_holdLook.Answered = s_holdLook.Bodies.empty();
    }
    // The last look's bodies, which the step no longer reads.
    ReleaseHoldBodies(s_bodies);
    // A look no step answered, as while the game is paused, says nothing of the holds.
    if (answered)
        NoteHolds(seen, seenCount, cNow);

    // TEMPORARY: what a look with actors near costs the main thread, the slowest of every 30 s.
    static double s_slowestMs = 0.0;
    static size_t s_looksNear = 0;
    static std::chrono::steady_clock::time_point s_windowStart = cNow;
    if (candidateCount > 0)
    {
        s_slowestMs = std::max(s_slowestMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cNow).count());
        ++s_looksNear;
    }
    if (cNow - s_windowStart >= std::chrono::seconds(30))
    {
        if (s_looksNear > 0)
            spdlog::info("HeldActor: TEMPORARY the slowest of {} looks with actors near took {:.3f} ms", s_looksNear, s_slowestMs);
        s_slowestMs = 0.0;
        s_looksNear = 0;
        s_windowStart = cNow;
    }
}
#endif

/**
 * Read, right before Havok steps a world, which of the bodies the frame end gave (FindHeldActors) one of this player's HIGGS hands holds.
 * Only while no other thread has the world, whose lock is held while the constraints are read; the bodies' references keep them alive meanwhile.
 *
 * @param apHkpWorld The Havok world about to be stepped.
 */
void ReadHoldsBeforeStep(void* apHkpWorld) noexcept
{
    void* pBhkWorld = nullptr;
    {
        std::lock_guard lock(s_holdLookLock);
        if (s_holdLook.Answered || s_holdLook.pHkpWorld != apHkpWorld)
            return;
        pBhkWorld = s_holdLook.pBhkWorld;
    }
    // The world being stepped is alive; the bhkWorld found for it at the frame end is trusted while the world still links to it.
    const float cHavokScale = HavokCalls::WorldScale();
    if (!(cHavokScale > 0.f) || At<void*>(apHkpWorld, kBhkWorldOfHkpWorldOffset) != pBhkWorld || IsHeldByAnotherThread(*WorldLockOf(pBhkWorld)))
        return;
    WorldWriteLock worldLock(pBhkWorld);
    std::lock_guard lock(s_holdLookLock);
    // The frame end may have given other bodies meanwhile.
    if (s_holdLook.Answered || s_holdLook.pHkpWorld != apHkpWorld)
        return;
    for (const HoldBody& body : s_holdLook.Bodies)
    {
        // An actor's bodies come one after the other: once a hand holds one, the rest are not read.
        const bool cSeenAlready = s_holdLook.SeenCount > 0 && s_holdLook.Seen[s_holdLook.SeenCount - 1].FormId == body.FormId;
        // Read from the wrapper, which holds it, rather than kept from the frame end.
        uint8_t* pHavok = At<uint8_t*>(body.pWrapper, kHavokBodyOffset);
        if (cSeenAlready || !pHavok || At<void*>(pHavok, kHkWorldOffset) != apHkpWorld)
            continue;
        if (const uint8_t* pHand = HiggsBodyHolding(pHavok))
        {
            const float* pAt = reinterpret_cast<const float*>(pHand + kBodyTranslationOffset);
            s_holdLook.Seen[s_holdLook.SeenCount++] = SeenHold{body.FormId, glm::vec3{pAt[0], pAt[1], pAt[2]} / cHavokScale};
            if (s_holdLook.SeenCount == s_holdLook.Seen.size())
                break;
        }
    }
    s_holdLook.Answered = true;
}

// Replaces the call to hkpWorld::stepDeltaTime in bhkWorld::Update, VR 0xDFB722, only if that instruction is a call.
// HIGGS hooks the same call (src/hooks.cpp, prePhysicsStepHookLoc); whichever patches second calls the other.
int HookStepDeltaTime(void* apHkpWorld, float aSeconds)
{
    ReadHoldsBeforeStep(apHkpWorld);
    DriveWeaponBodiesBeforeStep(apHkpWorld, aSeconds);
    return s_stepDeltaTime(apHkpWorld, aSeconds);
}

#ifdef SKYRIMVR
TiltedPhoques::Initializer s_stepHook(
    []()
    {
        VersionDbPtr<uint8_t> callSite(9000009);
        uint8_t* pCall = callSite.Get();
        if (!PatchCheck::IsRelativeCall(pCall))
        {
            spdlog::error("VRWeaponBody: the call to Havok's step is not where it was expected; weapons stay out of the world");
            return;
        }
        TiltedPhoques::SwapCall(pCall, s_stepDeltaTime, &HookStepDeltaTime);
    });
#endif

// Drives a remote player's copy's ragdoll toward its drawn pose instead of its animation.
// The ragdoll bodies are what everything collides with, and the animation pose keeps them far from the drawn hands.
// The graph hands the ragdoll driver its pose in the generator output's pose track, just before hkbRagdollDriver::driveToPose.
// PLANCK hooks the same call to steer its active ragdolls; this hook writes the copy's last drawn pose into that track.
//
// The frame end records the drawn world transform of every animation bone that has a node of the same name.
// The hook turns those into the track's parent-relative transforms, parents first; bones with no node keep the animation's.
// Units are measured once per copy (the track's model-to-world against the copy's position), never assumed.
// If anything is unexpected, the track is left as the game made it.
constexpr uint32_t kDriverCharacterOffset = 0x80;     // hkbRagdollDriver::character (PLANCK's static_assert)
constexpr uint32_t kCharacterSetupOffset = 0x50;      // hkbCharacter::setup
constexpr uint32_t kCharacterWorldFromModel = 0x88;   // hkbCharacter::worldFromModel (hkQsTransform*)
constexpr uint32_t kSetupAnimationSkeleton = 0x20;    // hkbCharacterSetup::m_animationSkeleton
constexpr uint32_t kSkeletonParents = 0x18;           // hkaSkeleton::parentIndices (hkArray<int16>: data, size)
constexpr uint32_t kSkeletonBones = 0x28;             // hkaSkeleton::bones (hkArray<hkaBone>, 0x10 each, name first)
constexpr uint32_t kQsTransformSize = 0x30;           // hkQsTransform: translation, rotation (x, y, z, w), scale

struct DrawnPose
{
    std::vector<NiTransform> World;  // by animation bone
    std::vector<uint8_t> Has;        // 1 where the bone has a drawn node
    glm::vec3 ActorAt{};             // the copy's own position (the game's), for the units
    uint32_t FormId = 0;
    std::chrono::steady_clock::time_point At{};
};
std::mutex s_drawnPosesLock;
std::unordered_map<const void*, DrawnPose> s_drawnPoses; // by hkbCharacter
std::atomic<uint32_t> s_drawnPoseCount{0};
// The original target of the hooked hkbRagdollDriver::postPhysics call, saved by HookPostPhysicsOnce; null until then.
using TPostPhysics = bool(void* apDriver, const void* apContext, void* apInOut);
TPostPhysics* s_postPhysicsNext = nullptr;

// Per copy, on the frame-end thread only: which hkbCharacter is its, and the node of each of its animation bones.
struct CharacterLink
{
    void* pRoot = nullptr;
    void* pCharacter = nullptr;
    std::vector<void*> BoneNodes;
};
std::unordered_map<uint32_t, CharacterLink> s_characterLinks;

void* CharacterOf(Actor* apActor) noexcept
{
    BSAnimationGraphManager* pManager = nullptr;
    void* pCharacter = nullptr;
    if (apActor->animationGraphHolder.GetBSAnimationGraph(&pManager) && pManager)
    {
        const uint32_t index = pManager->ResolveGraphIndex();
        if (index < pManager->animationGraphs.size)
            if (BShkbAnimationGraph* pGraph = pManager->animationGraphs.Get(index))
                pCharacter = &pGraph->character;
    }
    if (pManager)
        pManager->Release();
    return pCharacter;
}

void HookPostPhysicsOnce() noexcept;

void RecordDrawnPose(const uint32_t aFormId, Actor* apActor, const Rig& acRig) noexcept
{
#ifdef SKYRIMVR
    HookPostPhysicsOnce();
    if (!s_postPhysicsNext)
        return;
#else
    return;
#endif
    CharacterLink& link = s_characterLinks[aFormId];
    if (link.pRoot != acRig.pRoot || !link.pCharacter)
    {
        // Once per 3D load: the lookups search the skeleton for each bone, too slow for every frame.
        link = {};
        link.pRoot = acRig.pRoot;
        link.pCharacter = CharacterOf(apActor);
        void* pSetup = link.pCharacter ? At<void*>(link.pCharacter, kCharacterSetupOffset) : nullptr;
        void* pSkeleton = pSetup ? At<void*>(pSetup, kSetupAnimationSkeleton) : nullptr;
        if (!pSkeleton || !ReadableMemory::IsReadable(static_cast<uint8_t*>(pSkeleton) + kSkeletonBones, 0x10))
        {
            link.pCharacter = nullptr;
            return;
        }
        const int32_t count = At<int32_t>(pSkeleton, kSkeletonBones + 0x8);
        const uint8_t* pBones = At<uint8_t*>(pSkeleton, kSkeletonBones);
        if (count <= 0 || count > 512 || !pBones || !ReadableMemory::IsReadable(pBones, static_cast<size_t>(count) * 0x10))
        {
            link.pCharacter = nullptr;
            return;
        }
        link.BoneNodes.assign(count, nullptr);
        for (int32_t i = 0; i < count; ++i)
        {
            const auto* pName = reinterpret_cast<const char*>(*reinterpret_cast<const uintptr_t*>(pBones + i * 0x10) & ~uintptr_t{1});
            if (pName && ReadableMemory::IsReadable(pName, 2))
                link.BoneNodes[i] = FindShallowest(acRig.pRoot, pName);
        }
    }

    DrawnPose pose;
    pose.World.resize(link.BoneNodes.size());
    pose.Has.resize(link.BoneNodes.size());
    for (size_t i = 0; i < link.BoneNodes.size(); ++i)
        if (void* pNode = link.BoneNodes[i])
        {
            pose.World[i] = At<NiTransform>(pNode, kWorldOffset);
            pose.Has[i] = 1;
        }
    pose.ActorAt = glm::vec3{apActor->position.x, apActor->position.y, apActor->position.z};
    pose.FormId = aFormId;
    const auto cNow = std::chrono::steady_clock::now();
    pose.At = cNow;

    std::lock_guard lock(s_drawnPosesLock);
    s_drawnPoses[link.pCharacter] = std::move(pose);
    // Drops entries older than 2 s, left by copies no longer posed.
    for (auto it = s_drawnPoses.begin(); it != s_drawnPoses.end();)
        it = cNow - it->second.At > std::chrono::seconds(2) ? s_drawnPoses.erase(it) : std::next(it);
    s_drawnPoseCount = static_cast<uint32_t>(s_drawnPoses.size());
}

struct QsPose
{
    glm::quat Rotation{1.f, 0.f, 0.f, 0.f};
    glm::vec3 Translation{};
    float Scale = 1.f;
};

QsPose Compose(const QsPose& acParent, const QsPose& acLocal) noexcept
{
    return QsPose{acParent.Rotation * acLocal.Rotation, acParent.Translation + acParent.Rotation * (acLocal.Translation * acParent.Scale), acParent.Scale * acLocal.Scale};
}

QsPose Inverse(const QsPose& acPose) noexcept
{
    const glm::quat inverse = glm::inverse(acPose.Rotation);
    const float inverseScale = acPose.Scale != 0.f ? 1.f / acPose.Scale : 1.f;
    return QsPose{inverse, inverse * (-acPose.Translation) * inverseScale, inverseScale};
}

QsPose ReadQs(const float* apQs) noexcept
{
    return QsPose{glm::normalize(glm::quat{apQs[7], apQs[4], apQs[5], apQs[6]}), glm::vec3{apQs[0], apQs[1], apQs[2]}, apQs[8]};
}

// The generator output's pose track (track 2) when it is dense hkQsTransforms, one per bone; null otherwise.
float* PoseTrackOf(void* apGeneratorOutput, int16_t& aCount) noexcept
{
    aCount = 0;
    auto* pTracks = apGeneratorOutput ? At<uint8_t*>(apGeneratorOutput, 0) : nullptr;
    if (!pTracks || At<int32_t>(pTracks, 0x4) <= 2)
        return nullptr;
    const uint8_t* pHeader = pTracks + 0x10 + 2 * 0x10;
    const int16_t numData = *reinterpret_cast<const int16_t*>(pHeader + 0x2);
    const int16_t dataOffset = *reinterpret_cast<const int16_t*>(pHeader + 0x4);
    const int16_t elementSize = *reinterpret_cast<const int16_t*>(pHeader + 0x6);
    const int8_t flags = *reinterpret_cast<const int8_t*>(pHeader + 0xC);
    const int8_t type = *reinterpret_cast<const int8_t*>(pHeader + 0xD);
    if (type != 1 || (flags & 0x6) || elementSize != kQsTransformSize || numData <= 0 || numData > 512)
        return nullptr;
    aCount = numData;
    return reinterpret_cast<float*>(pTracks + dataOffset);
}

// Whether this ragdoll driver's character is a copy whose drawn pose is being fed to its ragdoll.
bool IsDrivenCharacter(const void* apDriver) noexcept
{
    if (s_drawnPoseCount == 0 || !apDriver)
        return false;
    const void* pCharacter = At<void*>(const_cast<void*>(apDriver), kDriverCharacterOffset);
    std::lock_guard lock(s_drawnPosesLock);
    const auto it = s_drawnPoses.find(pCharacter);
    return it != s_drawnPoses.end() && std::chrono::steady_clock::now() - it->second.At <= std::chrono::milliseconds(250);
}

// Puts the drawn pose in the track; what was there before goes into aSaved, to be put back once the ragdoll is driven.
bool PutDrawnPoseIntoTrack(void* apDriver, void* apGeneratorOutput, std::vector<uint8_t>& aSaved) noexcept
{
    if (s_drawnPoseCount == 0 || !apDriver || !apGeneratorOutput)
        return false;
    void* pCharacter = At<void*>(apDriver, kDriverCharacterOffset);
    if (!pCharacter)
        return false;
    DrawnPose drawn;
    {
        std::lock_guard lock(s_drawnPosesLock);
        const auto it = s_drawnPoses.find(pCharacter);
        if (it == s_drawnPoses.end() || std::chrono::steady_clock::now() - it->second.At > std::chrono::milliseconds(250))
            return false;
        drawn = it->second;
    }

    // The tracks: the pose (2) must be dense hkQsTransforms, one per animation bone; model-to-world (0) as well.
    auto* pTracks = At<uint8_t*>(apGeneratorOutput, 0);
    if (!pTracks || At<int32_t>(pTracks, 0x4) <= 2)
        return false;
    const auto header = [pTracks](const int aTrack) { return pTracks + 0x10 + aTrack * 0x10; };
    const uint8_t* pPoseHeader = header(2);
    const int16_t numData = *reinterpret_cast<const int16_t*>(pPoseHeader + 0x2);
    const int16_t dataOffset = *reinterpret_cast<const int16_t*>(pPoseHeader + 0x4);
    const int16_t elementSize = *reinterpret_cast<const int16_t*>(pPoseHeader + 0x6);
    const float onFraction = *reinterpret_cast<const float*>(pPoseHeader + 0x8);
    const int8_t flags = *reinterpret_cast<const int8_t*>(pPoseHeader + 0xC);
    const int8_t type = *reinterpret_cast<const int8_t*>(pPoseHeader + 0xD);
    void* pSetup = At<void*>(pCharacter, kCharacterSetupOffset);
    void* pSkeleton = pSetup ? At<void*>(pSetup, kSetupAnimationSkeleton) : nullptr;
    if (!pSkeleton || type != 1 || (flags & 0x6) || elementSize != kQsTransformSize || !(onFraction > 0.f) || numData != static_cast<int16_t>(drawn.World.size()) ||
        At<int32_t>(pSkeleton, kSkeletonParents + 0x8) != numData)
        return false;
    auto* pPose = reinterpret_cast<float*>(pTracks + dataOffset);
    const auto* pParents = At<const int16_t*>(pSkeleton, kSkeletonParents);

    const uint8_t* pWorldHeader = header(0);
    const float* pWorldFromModel = nullptr;
    if (*reinterpret_cast<const int8_t*>(pWorldHeader + 0xD) == 1 && *reinterpret_cast<const float*>(pWorldHeader + 0x8) > 0.f)
        pWorldFromModel = reinterpret_cast<const float*>(pTracks + *reinterpret_cast<const int16_t*>(pWorldHeader + 0x4));
    else
        pWorldFromModel = At<const float*>(pCharacter, kCharacterWorldFromModel);
    if (!pWorldFromModel || !pParents)
        return false;
    const QsPose worldFromModel = ReadQs(pWorldFromModel);

    // The track's units (game or Havok), found by comparing where it has the copy with where the game does.
    const float havokScale = HavokCalls::WorldScale();
    float scale = 0.f;
    if (glm::length(worldFromModel.Translation - drawn.ActorAt) < 64.f)
        scale = 1.f;
    else if (havokScale > 0.f && glm::length(worldFromModel.Translation / havokScale - drawn.ActorAt) < 64.f)
        scale = havokScale;
    static std::unordered_set<uint32_t> s_saidUnits;
    if (scale == 0.f)
    {
        if (s_saidUnits.insert(drawn.FormId).second)
            spdlog::warn("VRRagdoll: actor {:X}: its ragdoll's model-to-world ({:.1f}) is not where the copy is ({:.1f}) in either unit; "
                         "left to its animation",
                         drawn.FormId, worldFromModel.Translation, drawn.ActorAt);
        return false;
    }

    aSaved.assign(reinterpret_cast<const uint8_t*>(pPose), reinterpret_cast<const uint8_t*>(pPose) + static_cast<size_t>(numData) * kQsTransformSize);
    const QsPose modelFromWorld = Inverse(worldFromModel);
    std::vector<QsPose> model(numData);
    for (int16_t i = 0; i < numData; ++i)
    {
        float* pLocal = pPose + i * (kQsTransformSize / sizeof(float));
        const int16_t parent = pParents[i];
        const QsPose parentModel = parent >= 0 && parent < i ? model[parent] : QsPose{};
        if (!drawn.Has[i])
        {
            model[i] = Compose(parentModel, ReadQs(pLocal));
            continue;
        }
        const NiTransform& world = drawn.World[i];
        QsPose drawnWorld{glm::normalize(glm::quat_cast(ToGlm(world.rotate))), ToGlm(world.translate) * scale, world.scale};
        QsPose target = Compose(modelFromWorld, drawnWorld);
        const QsPose local = Compose(Inverse(parentModel), target);
        if (!IsFiniteVector(local.Translation) || !std::isfinite(local.Rotation.w))
        {
            model[i] = Compose(parentModel, ReadQs(pLocal));
            continue;
        }
        pLocal[0] = local.Translation.x, pLocal[1] = local.Translation.y, pLocal[2] = local.Translation.z;
        pLocal[4] = local.Rotation.x, pLocal[5] = local.Rotation.y, pLocal[6] = local.Rotation.z, pLocal[7] = local.Rotation.w;
        // Scale stays the animation's.
        target.Scale = parentModel.Scale * pLocal[8];
        model[i] = target;
    }
    return true;
}

// The call to hkbRagdollDriver::driveToPose, VR 0xB266AB (PLANCK's driveToPoseHookLoc).
// PLANCK hooks the same call; whichever of the two patches second calls the other. Replaced only if it is a call.
using TDriveToPose = void(void* apDriver, float aDeltaTime, const void* apContext, void* apGeneratorOutput);
TDriveToPose* s_driveToPose = nullptr;

// The track is also what the game poses the copy's skeleton from, so it holds the drawn pose only while the ragdoll is driven.
// Left in, the drawn pose would feed into itself and push the copy's hands off its owner's (live-weapon-grip).
void HookDriveToPose(void* apDriver, float aDeltaTime, const void* apContext, void* apGeneratorOutput)
{
    thread_local std::vector<uint8_t> t_saved;
    const bool cWrote = PutDrawnPoseIntoTrack(apDriver, apGeneratorOutput, t_saved);
    s_driveToPose(apDriver, aDeltaTime, apContext, apGeneratorOutput);
    if (cWrote)
    {
        int16_t count = 0;
        if (float* pPose = PoseTrackOf(apGeneratorOutput, count); pPose && static_cast<size_t>(count) * kQsTransformSize == t_saved.size())
            std::memcpy(pPose, t_saved.data(), t_saved.size());
    }
}

// After the step the game writes the ragdoll's pose back into the animation, and PLANCK blends it in.
// For a driven copy the animation is put back as it was, so the ragdoll never moves what is drawn.
// This hook wraps PLANCK's on that call (installed once the game runs), so PLANCK's blend is undone too.

bool HookPostPhysicsOutside(void* apDriver, const void* apContext, void* apInOut)
{
    if (!IsDrivenCharacter(apDriver))
        return s_postPhysicsNext(apDriver, apContext, apInOut);
    thread_local std::vector<uint8_t> t_saved;
    int16_t count = 0;
    float* pPose = PoseTrackOf(apInOut, count);
    if (pPose)
        t_saved.assign(reinterpret_cast<const uint8_t*>(pPose), reinterpret_cast<const uint8_t*>(pPose) + static_cast<size_t>(count) * kQsTransformSize);
    const bool cResult = s_postPhysicsNext(apDriver, apContext, apInOut);
    int16_t countAfter = 0;
    if (pPose && PoseTrackOf(apInOut, countAfter) == pPose && countAfter == count)
        std::memcpy(pPose, t_saved.data(), t_saved.size());
    return cResult;
}

// Once the game runs (every plugin loaded), routes the call to hkbRagdollDriver::postPhysics through the hook above.
// VR 0xB268DC (PLANCK's postPhysicsHookLoc). Only if it is a call.
void HookPostPhysicsOnce() noexcept
{
    static bool s_done = false;
    if (s_done)
        return;
    s_done = true;
    VersionDbPtr<uint8_t> callSite(9000012);
    uint8_t* pCall = callSite.Get();
    if (!PatchCheck::IsRelativeCall(pCall))
    {
        spdlog::error("VRRagdoll: the call to postPhysics is not where it was expected; the drawn pose is not fed to ragdolls");
        s_drawnPoseCount = 0;
        return;
    }
    s_postPhysicsNext = TiltedPhoques::GetCall<TPostPhysics*>(pCall);
    TiltedPhoques::PutCall(pCall, &HookPostPhysicsOutside);
}

#ifdef SKYRIMVR
// Installed before the plugins, so PLANCK's hook on the same call wraps ours: ours writes the drawn pose after PLANCK's work.
// The other way round, PLANCK copies the animation pose over the track and the ragdoll hands end up far from the drawn ones.
TiltedPhoques::Initializer s_driveToPoseHook(
    []()
    {
        VersionDbPtr<uint8_t> callSite(9000011);
        uint8_t* pCall = callSite.Get();
        if (!PatchCheck::IsRelativeCall(pCall))
        {
            spdlog::error("VRRagdoll: the call to driveToPose is not where it was expected; ragdolls follow their animation");
            return;
        }
        TiltedPhoques::SwapCall(pCall, s_driveToPose, &HookDriveToPose);
    });
#endif

// Handles what the weapon bodies touched since the last frame end: queues clashes, and logs each touched body once per ten seconds.
void ProcessWeaponContacts() noexcept
{
    std::array<WeaponContact, 64> contacts;
    size_t count = 0;
    {
        std::lock_guard lock(s_contactsLock);
        count = s_contactCount;
        std::copy_n(s_contacts.begin(), count, contacts.begin());
        s_contactCount = 0;
    }
    if (count == 0)
        return;

    const float havokScale = HavokCalls::WorldScale();
    static std::unordered_map<const void*, std::chrono::steady_clock::time_point> s_lastSaid; // by the other body
    static uint64_t s_total = 0;
    const auto cNow = std::chrono::steady_clock::now();
    for (size_t i = 0; i < count; ++i)
    {
        const WeaponContact& contact = contacts[i];
        // Which of the two is the weapon: the listener is only on weapon bodies, but both could be.
        uint64_t key = 0;
        size_t ours = 2;
        for (const auto& [bodyKey, body] : s_weaponBodies)
            for (size_t side = 0; side < 2 && ours == 2; ++side)
                if (contact.pBodies[side] == body.pHavok)
                {
                    key = bodyKey;
                    ours = side;
                }
        if (ours == 2)
            continue;
        ++s_total;
        const size_t other = 1 - ours;
        // Touched by one of the local player's HIGGS bodies, or by something one holds.
        // A clash needs a quarter second with nothing of the player's on this weapon before it, and comes at most once a quarter second.
        // Counted per weapon, not per pair of bodies, so a hand resting on the blade or briefly lifting off does not clash again.
        if (contact.HiggsKind[other] != 0 && havokScale > 0.f)
        {
            static std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> s_lastTouch;
            static std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> s_nextClash;
            auto& lastTouch = s_lastTouch[key];
            const bool cStarts = cNow - lastTouch >= std::chrono::milliseconds(250);
            lastTouch = cNow;
            auto& nextClash = s_nextClash[key];
            // A clash must also be fast enough to be a blow; a slower meeting is a touch.
            // A resting hand brushes a blade at 0-5 units a second, while real blows are almost all faster than 20.
            constexpr float cMeetingSpeed = 10.f;
            const float speed = glm::length(contact.Velocities[0] - contact.Velocities[1]) / havokScale;
            if (cStarts && speed >= cMeetingSpeed && cNow >= nextClash)
            {
                nextClash = cNow + std::chrono::milliseconds(250);
                std::lock_guard clashesLock(s_clashesLock);
                if (s_clashes.size() < 16)
                    s_clashes.push_back({static_cast<uint32_t>(key >> 1), static_cast<uint8_t>(key & 1), contact.Point / havokScale, speed, contact.HiggsAt[other] / havokScale, true,
                                         contact.HiggsKind[other] == 2});
            }
            else
            {
                // Still touching: a blade resting on the other one blocks it all the same (the defender's rule).
                // Queued every tenth of a second, with no pulse, no sound and no network message.
                static std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> s_nextTouch;
                auto& nextTouch = s_nextTouch[key];
                if (cNow >= nextTouch)
                {
                    nextTouch = cNow + std::chrono::milliseconds(100);
                    std::lock_guard clashesLock(s_clashesLock);
                    if (s_clashes.size() < 16)
                        s_clashes.push_back({static_cast<uint32_t>(key >> 1), static_cast<uint8_t>(key & 1), contact.Point / havokScale, 0.f, contact.HiggsAt[other] / havokScale, false,
                                             contact.HiggsKind[other] == 2});
                }
            }
        }
        auto& lastSaid = s_lastSaid[contact.pBodies[other]];
        if (cNow - lastSaid < std::chrono::seconds(10))
            continue;
        lastSaid = cNow;
        const glm::vec3 point = havokScale > 0.f ? contact.Point / havokScale : glm::vec3{};
        spdlog::info("VRWeaponBody: actor {:X} {} weapon touches a body on layer {} (group {}, motion type {}{}) at ({:.1f}); {} contacts so far",
                     static_cast<uint32_t>(key >> 1), (key & 1) ? "right" : "left", contact.Filters[other] & 0x7F, contact.Filters[other] >> 16, contact.MotionTypes[other],
                     contact.HiggsKind[other] == 1 ? ", one of the player's HIGGS bodies" : contact.HiggsKind[other] == 2 ? ", held by the player's HIGGS hand" : "", point, s_total);
    }
}

// Bodies of copies not posed at this frame end leave the world.
void ReleaseUnseenWeaponBodies() noexcept
{
    ProcessWeaponContacts();
    for (auto it = s_weaponBodies.begin(); it != s_weaponBodies.end();)
    {
        if (!it->second.Seen)
        {
            if (ReleaseWeaponBody(it->first, it->second, "its copy was not posed"))
            {
                it = s_weaponBodies.erase(it);
                continue;
            }
        }
        it->second.Seen = false;
        ++it;
    }
}

TiltedPhoques::Vector<uint32_t> s_touchCandidates;

// When the owner's bones last moved a dead body here (ApplyRemotePoses). See IsRemoteBodyGrabbedHere.
// Written at the frame's end and read from the world's update, which can be different threads.
std::mutex s_bodyPosedLock;
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_bodyPosedByOwnerAt;

std::optional<std::chrono::steady_clock::time_point> BodyPosedAt(const uint32_t aFormId) noexcept
{
    std::scoped_lock lock(s_bodyPosedLock);
    const auto cPosed = s_bodyPosedByOwnerAt.find(aFormId);
    return cPosed != s_bodyPosedByOwnerAt.end() ? std::optional(cPosed->second) : std::nullopt;
}

// Where PlaceCorpse last put each copy's body, and how its moves went.
struct PlacedCorpse
{
    std::chrono::steady_clock::time_point NextAt{};
    std::chrono::steady_clock::time_point MovedAt{};
    bool SayAfter = false;
    glm::vec3 WantedAt{};
    float ApartBeforeMove = -1.f; // how far it lay when last moved for this place; -1: not moved yet
    uint32_t Fruitless = 0;
    uint32_t Streak = 0; // moves in a row
    bool LiftedUp = false; // it had fallen under the ground and was put back once for this place
    bool SaidInView = false;
    std::chrono::steady_clock::time_point PosedAt{}; // the end of the owner's last drag this has seen
    // TEMPORARY, for the CorpseFall line: when this body was first measured, how far below its owner's corpse it was then, and whether its fall was logged.
    std::chrono::steady_clock::time_point FirstSeenAt{};
    float FirstDepth = 0.f;
    bool SaidFallen = false;
    bool SaidUnderGround = false; // CorpseBelowGround was logged for it
};
std::unordered_map<uint32_t, PlacedCorpse> s_placedCorpses;

/**
 * An ask for the land's height under the place a body's owner has it.
 */
struct LandHeightAsk
{
    glm::vec2 Place{}; // seen from above, in game units
    CorpseGround::LandAnswer State = CorpseGround::LandAnswer::Waiting;
    float Height = 0.f; // the land's height there when found, in game units
    std::chrono::steady_clock::time_point AskedAt{}; // when the land under this place was first asked for
};

// The asks of PlaceCorpse, which runs on the game's job threads.
// They are answered at the frame's end on the main thread, the only thread that loads and unloads cells, so the land read is never one being freed.
std::mutex s_landAsksLock;
std::unordered_map<uint32_t, LandHeightAsk> s_landAsks;

/**
 * Get what the frame end found of the land under the place a body's owner has it, and ask for it when that place was not asked yet.
 * A height read more than kSameLandDistance from the place, seen from above, says nothing of it, so the place is asked anew.
 * So a place that keeps moving further than that between looks keeps the body waiting where it rests until the place settles.
 * A found height is kept, as land does not change; no land is true only when it was read (a cell may attach later), so it is asked again for the next look.
 *
 * @param aFormId The body's copy.
 * @param acWanted Where its owner has it.
 * @return The ask: Waiting until a frame end has looked, then NoLand or Found with the land's height, and when it was first asked.
 */
LandHeightAsk LandHeightUnder(const uint32_t aFormId, const glm::vec3& acWanted) noexcept
{
    const LandHeightAsk cNewAsk{glm::vec2{acWanted.x, acWanted.y}, CorpseGround::LandAnswer::Waiting, 0.f, std::chrono::steady_clock::now()};
    std::scoped_lock lock(s_landAsksLock);
    auto [it, cNew] = s_landAsks.try_emplace(aFormId, cNewAsk);
    if (!cNew && glm::distance(it->second.Place, cNewAsk.Place) > CorpseGround::kSameLandDistance)
        it->second = cNewAsk;
    const LandHeightAsk cAnswer = it->second;
    if (cAnswer.State == CorpseGround::LandAnswer::NoLand)
        it->second.State = CorpseGround::LandAnswer::Waiting;
    return cAnswer;
}

/**
 * Answer the asks for the land's height that are still waiting, from the cells loaded now, at the frame's end.
 * Only on the game's main thread, where cells load and unload: a loading screen's frames, which end on another, leave the asks waiting (OnFrameEnd).
 */
void AnswerLandHeightAsks() noexcept
{
#ifdef SKYRIMVR
    // Before the main loop's first frame no thread is known yet, and no corpse is placed either.
    if (GameMainThreadId() == 0)
        return;
#endif
    TES* pTes = TES::Get();
    std::scoped_lock lock(s_landAsksLock);
    for (auto& [formId, ask] : s_landAsks)
    {
        if (ask.State != CorpseGround::LandAnswer::Waiting)
            continue;
        float height = 0.f;
        const bool cFound = pTes && pTes->GetLandHeight(NiPoint3(glm::vec3{ask.Place, 0.f}), height);
        ask.State = cFound ? CorpseGround::LandAnswer::Found : CorpseGround::LandAnswer::NoLand;
        ask.Height = height;
    }
}

/**
 * Tell whether a body's owner has its corpse far under this game's land, where moving this game's body after it would drop it into the void.
 * The owner's body fell through the world there; this game's body stays where it rests (live-corpse-owner-sinks).
 * Only a move down outdoors asks for the land (CorpseGround::DecideMove); until the land is read, the body waits where it rests, and the next frame looks again.
 * A refusal is logged once per body.
 *
 * @param apActor The body's copy.
 * @param aPlaced What PlaceCorpse knows of the body; that it was logged is noted, and a wait lets the next frame look again.
 * @param acWanted Where its owner has it.
 * @param acRagdollRoot Where its ragdoll's root is now.
 * @return True when the body must not be moved there now: far under the land, or waiting for the land there to be read.
 */
bool IsWantedUnderGround(const Actor* apActor, PlacedCorpse& aPlaced, const glm::vec3& acWanted, const glm::vec3& acRagdollRoot) noexcept
{
    CorpseGround::MoveFacts facts;
    facts.WantedHeight = acWanted.z;
    facts.BodyHeight = acRagdollRoot.z;
    facts.Outdoors = apActor->parentCell && apActor->parentCell->worldspace;
    // A body resting, lifted, settling a few units, or indoors, never asks for the land.
    if (CorpseGround::NeedsLand(facts.Outdoors, facts.WantedHeight, facts.BodyHeight))
    {
        const LandHeightAsk cLand = LandHeightUnder(apActor->formID, acWanted);
        facts.Land = cLand.State;
        facts.LandHeight = cLand.Height;
        facts.SecondsWaitingForLand = std::chrono::duration<float>(std::chrono::steady_clock::now() - cLand.AskedAt).count();
    }

    switch (CorpseGround::DecideMove(facts))
    {
    case CorpseGround::CorpseMove::WaitForLand:
        // The land is read at this frame's end: the next frame looks again, not half a second later.
        aPlaced.NextAt = {};
        return true;
    case CorpseGround::CorpseMove::Refuse:
        if (!aPlaced.SaidUnderGround)
            spdlog::info("CorpseBelowGround: {:X}'s owner has its corpse {:.0f} units under this game's land there; its body stays where it rests, at ({:.0f})",
                         apActor->formID, facts.LandHeight - acWanted.z, acRagdollRoot);
        aPlaced.SaidUnderGround = true;
        return true;
    case CorpseGround::CorpseMove::Follow:
    default:
        return false;
    }
}

/**
 * Measure how close the nearer of a player's hands is to any node of a body.
 * Every node counts, not only the root: a dragon is dragged by a wing or the tail, far from its root.
 *
 * @param apBodyRoot The body's 3D root.
 * @param apPlayer The player: this one, or another player's copy.
 * @return The distance in units; very large when the body or the hands are not known.
 */
float NearestHandToBody(void* apBodyRoot, Actor* apPlayer) noexcept
{
    Holding held;
    if (!apBodyRoot || !apPlayer || !ResolveHolding(apPlayer, held) || (!held.RightHand.Valid && !held.LeftHand.Valid))
        return 1e9f;

    float nearest = 1e9f;
    VisitTree(apBodyRoot, 1024, [&](void*, void* pNode) {
        if (!pNode)
            return;
        const glm::vec3 at = ToGlm(At<NiTransform>(pNode, kWorldOffset).translate);
        const Segment point{at, at, true};
        for (const Segment* pHand : {&held.RightHand, &held.LeftHand})
            if (pHand->Valid)
                nearest = std::min(nearest, SegmentDistance(*pHand, point));
    });
    return nearest;
}

// ---------------------------------------------------------------------------------------------------------------
// Blades as segments, for the blade stop (StopLocalBlades).
// A blade runs along its node's +Y, where its bound and its body's centre of mass lie, from the grip to the bound's far edge.
// An iron sword's bound is 31.9 units around a point 21.9 along +Y, so its blade is 53.8 long.
struct Blade
{
    glm::vec3 Grip{};
    glm::vec3 Axis{}; // unit length
    float Length = 0.f;
};

// How far a weapon's blade reaches along its node's +Y.
// MeasureBlade reads it from the node's bound, which only matches a node nothing of ours has moved: the local player's own.
// A copy's weapon is posed elsewhere than where the game computed its bound, so its length comes from the form (MeasureCopyBlades).
struct BladeExtent
{
    void* pNode = nullptr; // the weapon's own node, hanging under WEAPON or SHIELD
    float Length = 0.f;
    float Radius = 0.f;
    float Along = 0.f;
    float Scale = 1.f; // the size the lengths above are at: the node's when measured, 1 for a length from the form
};

// False for what is not held at one end and long along +Y: no bound, or one centred off that axis (a shield).
bool MeasureBlade(void* apNode, BladeExtent& aOut) noexcept
{
    const NiTransform& world = At<NiTransform>(apNode, kWorldOffset);
    const glm::vec3 grip = ToGlm(world.translate);
    const NiBoundRead bound = ReadWorldBound(apNode, grip);
    const glm::vec3 axis = ToGlm(world.rotate)[1];
    const float axisLength = glm::length(axis);
    if (!bound.Valid || bound.Radius < 8.f || bound.Radius > 150.f || !(axisLength > 0.5f))
        return false;
    const float along = glm::dot(bound.Centre - grip, axis / axisLength);
    if (!(along >= 0.4f * bound.Radius))
        return false;
    aOut = BladeExtent{apNode, along + bound.Radius, bound.Radius, along, world.scale};
    return true;
}

Blade BladeAt(const BladeExtent& acExtent) noexcept
{
    const NiTransform& world = At<NiTransform>(acExtent.pNode, kWorldOffset);
    // A copy's weapon is measured at its body's size and then drawn at full size: the blade reaches as far as it is drawn.
    const float cGrown = acExtent.Scale > 0.f ? world.scale / acExtent.Scale : 1.f;
    return Blade{ToGlm(world.translate), glm::normalize(ToGlm(world.rotate)[1]), acExtent.Length * cGrown};
}

// Which side of his blade ours is on: the sign of our blade's direction against the plane through our grip and his blade.
// The plane's unit normal goes in aNormal. The sign flips when our blade or our grip passes through his blade's line.
// Returns 0 when the plane is not defined (our grip on his line).
float SideOf(const Blade& acOurs, const Blade& acHis, glm::vec3& aNormal) noexcept
{
    const glm::vec3 normal = glm::cross(acHis.Grip - acOurs.Grip, acHis.Axis);
    const float length = glm::length(normal);
    if (!(length > 1.f))
        return 0.f;
    aNormal = normal / length;
    return glm::dot(acOurs.Axis, aNormal);
}

// Where two lines come closest: aT along the first (from acA along acU) and aV along the second (from acB along acW).
// Both directions are unit length. False when the lines are within about 10 degrees of parallel.
bool ClosestPointsOnLines(const glm::vec3& acA, const glm::vec3& acU, const glm::vec3& acB, const glm::vec3& acW, float& aT, float& aV) noexcept
{
    const float b = glm::dot(acU, acW);
    const float denominator = 1.f - b * b;
    if (!(denominator >= 0.03f))
        return false;
    const glm::vec3 r = acA - acB;
    const float d = glm::dot(acU, r);
    const float e = glm::dot(acW, r);
    aT = (b * e - d) / denominator;
    aV = (e - b * d) / denominator;
    return std::isfinite(aT) && std::isfinite(aV);
}

float DistanceToBlade(const glm::vec3& acPoint, const Blade& acBlade) noexcept
{
    const float t = glm::clamp(glm::dot(acPoint - acBlade.Grip, acBlade.Axis), 0.f, acBlade.Length);
    return glm::distance(acPoint, acBlade.Grip + acBlade.Axis * t);
}

// The copies' drawn blades at this frame end, once they are posed (RecordCopyBlades). Frame end only.
struct CopyBlade
{
    uint64_t Key = 0; // form id << 1 | side (0 left, 1 right)
    Blade Segment{};
};
std::vector<CopyBlade> s_copyBlades;
} // namespace

namespace VRBodySync
{
void AddPendingWeaponBodies() noexcept
{
    AddPendingBodies();
}

bool BodyPelvisHeight(Actor* apActor, float& aHeight, glm::vec3& aPelvis) noexcept
{
    // A body a hand is on, in this game or its owner's, is held up, not standing.
    constexpr auto cPosedLately = std::chrono::seconds(5);
    constexpr float cHandReach = 150.f;
    if (const auto cPosedAt = BodyPosedAt(apActor->formID); cPosedAt && std::chrono::steady_clock::now() - *cPosedAt < cPosedLately)
        return false;

    void* pRoot = apActor->GetNiNode();
    void* pPelvis = pRoot ? FindShallowest(pRoot, "NPC Pelvis [Pelv]") : nullptr;
    void* pLeft = pPelvis ? FindShallowest(pRoot, "NPC L Foot [Lft ]") : nullptr;
    void* pRight = pPelvis ? FindShallowest(pRoot, "NPC R Foot [Rft ]") : nullptr;
    if (!pLeft || !pRight)
        return false;

    const NiPoint3& pelvis = At<NiTransform>(pPelvis, kWorldOffset).translate;
    aPelvis = glm::vec3{pelvis.x, pelvis.y, pelvis.z};
    for (uint8_t side = 0; side < 2; ++side)
        if (glm::vec3 hand{}; LocalHandPosition(side, hand) && glm::distance(hand, aPelvis) < cHandReach)
            return false;

    aHeight = pelvis.z - std::min(At<NiTransform>(pLeft, kWorldOffset).translate.z, At<NiTransform>(pRight, kWorldOffset).translate.z);
    return true;
}

// The blade stop, after HandParries below; OnFrameEnd calls these.
std::array<BladeExtent, 2> MeasureCopyBlades(const Actor* apActor, const Rig& acRig) noexcept;
void RecordCopyBlades(uint32_t aFormId, Actor* apActor, const std::array<BladeExtent, 2>& acExtents) noexcept;
void StopLocalBlades(std::chrono::steady_clock::time_point aNow) noexcept;

// Runs on the game thread, where the actor list is safe to walk, not at the renderer's frame end like the body sync.
// A frame-old transform does not matter for a haptic pulse.
void BeginWeaponTouch() noexcept
{
    std::lock_guard lock(s_touchLock);
    s_touchCandidates.clear();
}

void ConsiderForWeaponTouch(Actor* apActor) noexcept
{
    if (!apActor)
        return;

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || apActor == pPlayer)
        return;

    // Only actors within reach: a blade is under two metres and an arm less, so 300 units is generous.
    // This keeps the per-frame work to the two or three actors next to the player.
    const glm::vec3 delta = static_cast<glm::vec3>(apActor->position) - static_cast<glm::vec3>(pPlayer->position);
    if (glm::dot(delta, delta) > 300.f * 300.f)
        return;

    std::lock_guard lock(s_touchLock);
    if (s_touchCandidates.size() < 16)
        s_touchCandidates.push_back(apActor->formID);
}

void EndWeaponTouch() noexcept
{
    TiltedPhoques::Vector<uint32_t> candidates;
    {
        std::lock_guard lock(s_touchLock);
        candidates = s_touchCandidates;
    }
    if (candidates.empty())
        return;

    // One thread at a time through the whole pass; if another thread is already in it, this one skips the frame.
    static std::mutex s_passLock;
    std::unique_lock pass(s_passLock, std::try_to_lock);
    if (!pass.owns_lock())
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    // Not while dying or bleeding out: through death and respawn the 3D is torn down and rebuilt, and reading it then can crash.
    if (pPlayer->actorState.IsDeadOrDying() || pPlayer->actorState.IsBleedingOut())
        return;

    Holding mine;
    if (!ResolveHolding(pPlayer, mine))
        return;

    // How close counts as contact: each segment runs down the middle of a blade, and blades have width.
    // 10 units is about 14 cm, a touch rather than a near miss.
    constexpr float cTouch = 10.f;

    struct Side
    {
        const Segment* pWeapon;
        const Segment* pHand;
        bool RightHand;
    };
    const Side sides[2] = {{&mine.RightWeapon, &mine.RightHand, true}, {&mine.LeftWeapon, &mine.LeftHand, false}};

    // Safe only because the pass above is serialised.
    static float s_lastDistance[2] = {1e9f, 1e9f};

    for (const Side& side : sides)
    {
        if (!side.pWeapon->Valid && !side.pHand->Valid)
            continue;

        float nearest = 1e9f;

        for (const uint32_t formId : candidates)
        {
            Actor* pOther = Cast<Actor>(TESForm::GetById(formId));
            if (!pOther)
                continue;
            Holding theirs;
            if (!ResolveHolding(pOther, theirs))
                continue;

            for (const Segment* pTheir : {&theirs.RightWeapon, &theirs.LeftWeapon, &theirs.RightHand, &theirs.LeftHand})
            {
                if (!pTheir->Valid)
                    continue;
                for (const Segment* pMineSide : {side.pWeapon, side.pHand})
                {
                    if (!pMineSide->Valid)
                        continue;
                    const float d = SegmentDistance(*pMineSide, *pTheir);
                    nearest = std::min(nearest, d);
                }
            }
        }

        const int slot = side.RightHand ? 0 : 1;
        const float previous = s_lastDistance[slot];
        s_lastDistance[slot] = nearest;

        if (nearest > cTouch)
            continue;

        // Strength from how fast the gap is closing plus how deep the overlap is.
        // A blade resting against another still buzzes faintly: it is a touch, not a hit.
        const float closing = glm::max(0.f, previous - nearest);
        const float depth = (cTouch - nearest) / cTouch;
        const float strength = glm::clamp(0.25f + depth * 0.45f + closing * 0.08f, 0.f, 1.f);

        VRHaptics::Pulse(side.RightHand, static_cast<uint16_t>(strength * 3999.f));
    }
}

// Copies with an arrow on their bow string or in a hand (NotifyArrowNocked).
// The game attaches the arrow to the hand bone as a third-person draw holds it, which points anywhere on a hand posed from VR.
// PlaceNockedArrows lays it from the string hand to the bow hand, or where the owner holds it, once the hands are posed.
std::mutex s_nockedLock;
struct CopyArrow
{
    // The "Arrow:0" nodes the copy had before the arrow was attached; only a node not in this list is its arrow.
    // The quiver model's root is also named "Arrow:0", and the arrow is made a moment after AttachArrow returns.
    std::vector<void*> Before;
    // Held in a hand, not on the string.
    ArrowHold Hold;
};
std::unordered_map<uint32_t, CopyArrow> s_nocked;

/**
 * List the "Arrow:0" nodes in a character's 3D, the root included.
 *
 * @param apRoot The character's 3D root.
 * @return The nodes, breadth first.
 */
std::vector<void*> ArrowNodesOf(void* apRoot) noexcept
{
    std::vector<void*> out;
    VisitTree(apRoot, 4096, [&out](void* pObject) {
        if (const char* pName = GetName(pObject); pName && std::strcmp(pName, "Arrow:0") == 0)
            out.push_back(pObject);
    });
    return out;
}

// The arrow model's length axis in its own frame, pointing from the nock to the head.
// The model's origin is the arrowhead; the nock lies about 64 units back along -y (the vanilla iron arrow mesh).
constexpr glm::vec3 kArrowForward{0.f, 1.f, 0.f};
constexpr float kArrowNockDistance = 64.f;

/**
 * Place each copy's nocked arrow as its owner has it, and draw its bow string back.
 * An arrow held in a hand goes where the owner holds it against that hand; any other lies on the string, along the line from the string hand to the bow hand.
 * With the arrow on the string and the hands within a draw's reach, the bow's string bone is moved to the string hand.
 * A copy whose arrow or hands cannot be found is left as the game has it.
 */
void PlaceNockedArrows() noexcept
{
    std::vector<std::pair<uint32_t, CopyArrow>> ids;
    {
        std::scoped_lock lock(s_nockedLock);
        ids.assign(s_nocked.begin(), s_nocked.end());
    }
    for (const auto& [cFormId, cArrow] : ids)
    {
        const std::vector<void*>& cBefore = cArrow.Before;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        void* pRoot = pActor ? pActor->GetNiNode() : nullptr;
        if (!pRoot)
            continue;

        // One walk finds the two hands and the nocked arrow: an "Arrow:0" that was not there before it was attached.
        struct Item
        {
            void* pObject;
            int Parent;
        };
        // Its own walk, not VisitTree: each item keeps its parent's index, which the placing below walks up.
        std::vector<Item> items{{pRoot, -1}};
        void* pHands[2]{};
        int arrow = -1;
        for (size_t head = 0; head < items.size() && head < 4096; ++head)
        {
            void* pObject = items[head].pObject;
            if (const char* pName = GetName(pObject))
            {
                if (std::strcmp(pName, kHandNames[0]) == 0)
                    pHands[0] = pObject;
                else if (std::strcmp(pName, kHandNames[1]) == 0)
                    pHands[1] = pObject;
                else if (std::strcmp(pName, "Arrow:0") == 0 && std::find(cBefore.begin(), cBefore.end(), pObject) == cBefore.end())
                    arrow = static_cast<int>(head);
            }
            if (void* pNode = AsNode(pObject))
                ForEachChild(pNode, [&items, head](void* pChild) { items.push_back({pChild, static_cast<int>(head)}); });
        }
        if (arrow < 0 || !pHands[0] || !pHands[1])
            continue;

        // The bow is in the hand the owner holds a weapon in; the left when that is not known (the usual way).
        size_t bowSide = 0;
        {
            std::shared_lock lock(s_posesLock);
            if (const auto it = s_poses.find(cFormId); it != s_poses.end() && it->second.HasWeapons && it->second.WeaponHeld[1] && !it->second.WeaponHeld[0])
                bowSide = 1;
        }
        const glm::vec3 cStringAt = ToGlm(At<NiTransform>(pHands[1 - bowSide], kWorldOffset).translate);
        const glm::vec3 cBowAt = ToGlm(At<NiTransform>(pHands[bowSide], kWorldOffset).translate);
        const glm::vec3 cAlong = cBowAt - cStringAt;
        void* pArrow = items[arrow].pObject;
        NiTransform current = At<NiTransform>(pArrow, kWorldOffset);
        glm::mat3 wanted{};
        glm::vec3 wantedAt{};
        if (cArrow.Hold.InHand)
        {
            // Where the owner holds it against the hand's third-person bone, which this copy's hand is posed from.
            const NiTransform& hand = At<NiTransform>(pHands[cArrow.Hold.Side & 1], kWorldOffset);
            const glm::mat3 cHandRotation = ToGlm(hand.rotate);
            wanted = cHandRotation * glm::mat3_cast(cArrow.Hold.Rotation);
            wantedAt = ToGlm(hand.translate) + cHandRotation * (cArrow.Hold.Offset * hand.scale);
            if (!std::isfinite(wantedAt.x) || !std::isfinite(wanted[0][0]))
                continue;
        }
        else
        {
            if (!(glm::length(cAlong) > 1.f))
                continue;
            const glm::vec3 cForward = glm::normalize(cAlong);
            glm::vec3 up{0.f, 0.f, 1.f};
            if (std::abs(glm::dot(up, cForward)) > 0.95f)
                up = glm::vec3{1.f, 0.f, 0.f};
            const glm::vec3 cRight = glm::normalize(glm::cross(cForward, up));
            const glm::vec3 cUp = glm::cross(cRight, cForward);
            // Columns are where the arrow's own x, y and z axes go: y along the shot (kArrowForward).
            wanted = glm::mat3(cRight, cForward, cUp);
            // The origin is the head, so it goes one arrow length ahead of the string hand and the nock lands on the string.
            wantedAt = cStringAt + cForward * (kArrowNockDistance * current.scale);
        }

        const glm::vec3 pivot = ToGlm(current.translate);
        const glm::mat3 delta = wanted * glm::transpose(ToGlm(current.rotate));
        NiTransform placed = current;
        placed.rotate = FromGlm(wanted);
        placed.translate = FromGlm(wantedAt);
        At<NiTransform>(pArrow, kWorldOffset) = placed;
        // Everything below the arrow node moves with it.
        for (size_t i = static_cast<size_t>(arrow) + 1; i < items.size(); ++i)
        {
            bool below = false;
            for (int up2 = items[i].Parent; up2 >= 0 && !below; up2 = items[up2].Parent)
                below = up2 == arrow;
            if (!below)
                continue;
            NiTransform& world = At<NiTransform>(items[i].pObject, kWorldOffset);
            world.rotate = FromGlm(delta * ToGlm(world.rotate));
            world.translate = FromGlm(ToGlm(placed.translate) + delta * (ToGlm(world.translate) - pivot));
        }

        // Draws the string back: the string's middle bone (Bow_StringBone2) and the bones below it move to the string hand.
        // The third-person draw animation does this, but a VR owner draws by hand and the copy has no animation for that.
        // Only within a draw's reach of the bow hand, so a pose that is not a draw leaves the string alone.
        float stringMoved = -1.f;
        for (size_t i = 0; i < items.size() && !cArrow.Hold.InHand; ++i)
        {
            const char* pName = GetName(items[i].pObject);
            if (!pName || std::strcmp(pName, "Bow_StringBone2") != 0)
                continue;
            NiTransform& bone = At<NiTransform>(items[i].pObject, kWorldOffset);
            const glm::vec3 from = ToGlm(bone.translate);
            if (glm::distance(cStringAt, cBowAt) > 90.f || glm::distance(from, cBowAt) > 90.f)
                break;
            const glm::vec3 shift = cStringAt - from;
            bone.translate = FromGlm(cStringAt);
            for (size_t j = i + 1; j < items.size(); ++j)
            {
                bool below = false;
                for (int up2 = items[j].Parent; up2 >= 0 && !below; up2 = items[up2].Parent)
                    below = up2 == static_cast<int>(i);
                if (below)
                    At<NiTransform>(items[j].pObject, kWorldOffset).translate = FromGlm(ToGlm(At<NiTransform>(items[j].pObject, kWorldOffset).translate) + shift);
            }
            stringMoved = glm::length(shift);
            break;
        }

        // Once every 10 s, and at once when the arrow goes from the hand to the string or back.
        static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextSaid;
        static std::unordered_map<uint32_t, bool> s_saidInHand;
        auto& next = s_nextSaid[cFormId];
        const auto cSaid = s_saidInHand.find(cFormId);
        if (const auto cNow = std::chrono::steady_clock::now(); cNow >= next || cSaid == s_saidInHand.end() || cSaid->second != cArrow.Hold.InHand)
        {
            next = cNow + std::chrono::seconds(10);
            s_saidInHand[cFormId] = cArrow.Hold.InHand;
            if (cArrow.Hold.InHand)
                spdlog::info("ArrowNocked: {:X} arrow held in the {} hand as its owner holds it, its head {:.0f} units from the hand (hand scale {:.2f}), turned {:.0f} degrees from "
                             "where the game had it",
                             cFormId, cArrow.Hold.Side ? "right" : "left", glm::distance(wantedAt, ToGlm(At<NiTransform>(pHands[cArrow.Hold.Side & 1], kWorldOffset).translate)),
                             At<NiTransform>(pHands[cArrow.Hold.Side & 1], kWorldOffset).scale, DegreesOf(delta));
            else
                spdlog::info("ArrowNocked: {:X} arrow laid from the {} hand to the bow, {:.0f} units, turned {:.0f} degrees from where the game had it; string {}", cFormId,
                             bowSide ? "left" : "right", glm::length(cAlong), DegreesOf(delta),
                             stringMoved >= 0.f ? fmt::format("drawn back {:.0f} units to the hand", stringMoved) : std::string("left alone (no string bone, or not a draw's reach)"));
        }
    }
}

void SetArrowNocked(uint32_t aFormId, bool aNocked, const ArrowHold& acHold) noexcept
{
    const bool cWanted = aNocked || acHold.InHand;
    {
        // An arrow already there only changes how it is held: the nodes from before it was attached still tell it apart.
        std::scoped_lock lock(s_nockedLock);
        if (const auto it = s_nocked.find(aFormId); it != s_nocked.end() && cWanted)
        {
            it->second.Hold = aNocked ? ArrowHold{} : acHold;
            return;
        }
    }
    std::vector<void*> before;
    if (cWanted)
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId)); pActor && pActor->GetNiNode())
            before = ArrowNodesOf(pActor->GetNiNode());
    std::scoped_lock lock(s_nockedLock);
    if (cWanted)
        s_nocked[aFormId] = CopyArrow{std::move(before), aNocked ? ArrowHold{} : acHold};
    else
        s_nocked.erase(aFormId);
}

bool HasCopyArrow(uint32_t aFormId) noexcept
{
    std::scoped_lock lock(s_nockedLock);
    return s_nocked.contains(aFormId);
}

/**
 * Express a world position in a copy's 3D root's own space: where it is on the body, wherever the body stands.
 *
 * @param apRoot The copy's 3D root.
 * @param acWorld The position in the world.
 * @return The position relative to the root, in its rotation and scale.
 */
glm::vec3 OnRoot(void* apRoot, const NiPoint3& acWorld) noexcept
{
    const NiTransform& cRoot = At<NiTransform>(apRoot, kWorldOffset);
    const float cScale = cRoot.scale > 0.0001f ? cRoot.scale : 1.f;
    return glm::transpose(ToGlm(cRoot.rotate)) * (ToGlm(acWorld) - ToGlm(cRoot.translate)) / cScale;
}

/**
 * Log, every 5 s per posed copy, where its body is drawn against its actor: how far across, the heights, and how high its head is.
 * A body left behind, floating, sinking or at the wrong size shows here.
 *
 * @param aFormId The copy's form id.
 * @param apActor The copy.
 * @param apRoot The copy's 3D root.
 * @param acRig The copy's rig.
 * @param aNow This frame's time.
 */
void LogBodyPlace(const uint32_t aFormId, const Actor* apActor, void* apRoot, const Rig& acRig, const std::chrono::steady_clock::time_point aNow) noexcept
{
    static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextLog;
    auto& nextLog = s_nextLog[aFormId];
    if (aNow < nextLog)
        return;
    nextLog = aNow + std::chrono::seconds(5);
    const glm::vec3 cRootAt = ToGlm(At<NiTransform>(apRoot, kWorldOffset).translate);
    const RigBone& cHead = acRig.Bones[VRPose::kHead];
    spdlog::info("VRBodySync: actor {:X} body -- reference z {:.0f}, 3D root z {:.0f}, root {:.0f} from the reference across, head {:.0f} above the root, knock state {}", aFormId,
                 apActor->position.z, cRootAt.z, glm::length(glm::vec2(cRootAt.x - apActor->position.x, cRootAt.y - apActor->position.y)),
                 cHead.pNode || cHead.pEntry ? ToGlm(cHead.World().translate).z - cRootAt.z : 0.f, (apActor->actorState.flags1 >> 25) & 0x7);
}

#ifdef SKYRIMVR
namespace
{
/**
 * Log, every 5 s per copy, where a readied spell's art is drawn against the hand and the magic node it hangs from; nothing when no art hangs there.
 *
 * @param aFormId The copy's form id.
 * @param acRig The copy's rig.
 * @param aNow This frame's time.
 */
void LogSpellArt(const uint32_t aFormId, const Rig& acRig, const std::chrono::steady_clock::time_point aNow) noexcept
{
    static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextLog;
    auto& nextLog = s_nextLog[aFormId];
    if (aNow < nextLog)
        return;
    nextLog = aNow + std::chrono::seconds(5);

    for (size_t side = 0; side < 2; ++side)
    {
        void* pMagic = acRig.Magic[side].pNode;
        const RigBone& hand = acRig.Bones[side ? VRPose::kRightHand : VRPose::kLeftHand];
        if (!pMagic || (!hand.pNode && !hand.pEntry))
            continue;
        const glm::vec3 cMagicAt = ToGlm(At<NiTransform>(pMagic, kWorldOffset).translate);
        std::string children;
        size_t count = 0;
        ForEachChild(pMagic, [&](void* pChild) {
            if (++count > 4)
                return;
            const char* pName = GetName(pChild);
            const float cOff = glm::length(ToGlm(At<NiTransform>(pChild, kWorldOffset).translate) - cMagicAt);
            const NiTransform& cLocal = At<NiTransform>(pChild, kLocalOffset);
            // A spell's light hangs here too, and a light is no node: it has no children to count.
            size_t below = 0;
            if (void* pChildNode = AsNode(pChild))
                ForEachChild(pChildNode, [&below](void*) { ++below; });
            children += fmt::format("{}'{}' {:.0f} from it, local ({:.1f}) scale {:.2f}, {} below", children.empty() ? "" : ", ", pName ? pName : "", cOff, cLocal.translate,
                                    cLocal.scale, below);
        });
        // Where the magic node's own local transform puts it under its parent as drawn now; far from where it is drawn means its offset from the hand went stale.
        void* pParent = At<void*>(pMagic, kParentOffset);
        const glm::vec3 cLocalSays = pParent ? ToGlm(WorldFromLocal(At<NiTransform>(pParent, kWorldOffset), At<NiTransform>(pMagic, kLocalOffset)).translate) : cMagicAt;
        if (count > 0)
            spdlog::info("SpellArtDiag: copy {:X} {} magic node {:.0f} from the hand ({:.0f} from where its local puts it); {} below it: {}", aFormId,
                         side ? "right" : "left", glm::length(cMagicAt - ToGlm(hand.World().translate)), glm::length(cMagicAt - cLocalSays), count, children);
    }
}

/**
 * TEMPORARY (WeaponNodeDiag): log, every 5 s per copy, its weapon state, the weapons it holds, and what hangs below each node a weapon is drawn or sheathed on.
 * Says where a weapon equipped on a copy hangs: in a hand, in a sheath, or nowhere.
 *
 * @param aFormId The copy's form id.
 * @param apActor The copy.
 * @param apRoot The copy's 3D root.
 * @param aNow This frame's time.
 */
void LogWeaponNodes(const uint32_t aFormId, Actor* apActor, void* apRoot, const std::chrono::steady_clock::time_point aNow) noexcept
{
    static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextLog;
    auto& nextLog = s_nextLog[aFormId];
    if (aNow < nextLog)
        return;
    nextLog = aNow + std::chrono::seconds(5);

    constexpr std::array<const char*, 9> cNodeNames{"WEAPON", "SHIELD", "WeaponSword", "WeaponDagger", "WeaponAxe", "WeaponMace", "WeaponBack", "WeaponBow", "WeaponStaff"};
    std::string nodes;
    for (const char* pNodeName : cNodeNames)
    {
        void* pNode = FindShallowest(apRoot, pNodeName);
        if (!pNode || !AsNode(pNode))
            continue;
        std::string below;
        ForEachChild(pNode, [&below](void* pChild) {
            const char* pName = GetName(pChild);
            below += fmt::format("{}'{}'", below.empty() ? "" : " ", pName ? pName : "");
        });
        if (!below.empty())
            nodes += fmt::format("{}{}: {}", nodes.empty() ? "" : "; ", pNodeName, below);
    }
    const TESForm* pLeft = apActor->GetEquippedWeapon(0);
    const TESForm* pRight = apActor->GetEquippedWeapon(1);
    spdlog::info("WeaponNodeDiag: copy {:X} weapon state {}, left {:X}, right {:X}; {}", aFormId, ActorState::WeaponStateName(apActor->actorState.GetWeaponState()),
                 pLeft ? pLeft->formID : 0, pRight ? pRight->formID : 0, nodes.empty() ? "nothing below its weapon nodes" : nodes);
}

/**
 * A posed copy's transforms as the frame end leaves them: every bone of the skeleton and the weapons below their attach nodes, each once,
 * and the 3D root only when the frame end placed it itself (a body its owner moves); otherwise the root is the game's to place.
 *
 * @param acRig The copy's rig.
 * @param apRoot The copy's 3D root.
 * @param aKeepRoot True to keep the 3D root's transform too.
 * @return The transforms, each with the check that its memory is still the same bone's.
 */
PoseReplay::Writes KeepPosedTransforms(const Rig& acRig, void* apRoot, const bool aKeepRoot) noexcept
{
    PoseReplay::Writes writes;
    writes.reserve(2 * acRig.Body.size() + 16);
    std::unordered_set<const void*> seen;
    seen.reserve(acRig.Body.size() + 16);
    void* const* pArraySlot = acRig.pBoneTree && acRig.pBoneArray ? &At<void*>(acRig.pBoneTree, kTreeBoneArray) : nullptr;
    const auto keep = [&writes, &seen, pArraySlot, &acRig](const RigBone& acBone)
    {
        if (seen.insert(acBone.pNode ? acBone.pNode : static_cast<const void*>(acBone.pEntry)).second)
            acBone.KeepWorld(writes, pArraySlot, acRig.pBoneArray);
    };
    if (aKeepRoot)
        keep(MakeRigBone(apRoot, nullptr));
    for (const RigBone& bone : acRig.Body)
        keep(bone);
    for (const RigBone& bone : acRig.Bones)
        keep(bone);
    for (size_t side = 0; side < acRig.Attach.size(); ++side)
    {
        keep(acRig.Attach[side]);
        for (const RigBone& below : acRig.AttachBelow[side])
            keep(below);
    }
    ForEachHeldObject(acRig, [&keep](void* pObject) { keep(MakeRigBone(pObject, nullptr)); });
    return writes;
}
} // namespace
#endif

namespace
{
/**
 * Where one bone of a copy is now.
 *
 * @param acBone The bone.
 * @return Its world position, or nothing when the skeleton lacks it.
 */
std::optional<glm::vec3> PlaceOf(const RigBone& acBone) noexcept
{
    return acBone.pNode || acBone.pEntry ? std::optional<glm::vec3>(ToGlm(acBone.World().translate)) : std::nullopt;
}

/**
 * Tell the sync audit where the last frame drew a player's copy, with the moment of the pose it was given then (BodyAudit::NoteCopy).
 *
 * @param aFormId The copy.
 * @param acRig Its skeleton, intact, before this frame end writes it.
 */
void TellAuditOfDrawnCopy(const uint32_t aFormId, const Rig& acRig) noexcept
{
    constexpr std::array<VRPose::Bone, BodyMark::kJointCount> cBoneOfJoint{VRPose::kNeck,   VRPose::kLeftHand, VRPose::kRightHand,
                                                                           VRPose::kPelvis, VRPose::kLeftFoot, VRPose::kRightFoot};
    BodyMark::Frame drawn{acRig.PosedTick, {}};
    for (size_t joint = 0; joint < cBoneOfJoint.size(); ++joint)
    {
        const std::optional<glm::vec3> cPlace = PlaceOf(acRig.Bones[cBoneOfJoint[joint]]);
        if (!cPlace)
            return;
        drawn.Joints[joint] = *cPlace;
    }
    BodyAudit::NoteCopy(aFormId, drawn, acRig.PosedLegs);
}

/**
 * Keep the farther of a distance measured before and a new one.
 *
 * @param aFarthest The distance so far, in units; empty when nothing was measured.
 * @param aDistance The new one; one that is not a number counts as infinitely far.
 */
void KeepFarthest(std::optional<float>& aFarthest, const float aDistance) noexcept
{
    const float cDistance = std::isfinite(aDistance) ? aDistance : std::numeric_limits<float>::infinity();
    aFarthest = std::max(aFarthest.value_or(0.f), cDistance);
}

//! What a bone collapsed into its joint is measured as: 0 would read as a bone the skeleton lacks.
constexpr float kLeastBoneLength = 0.01f;

/**
 * Measure the shape of a copy's body as posed: how far its bones are from where the game has it, and how long they are.
 *
 * @param aMeasures Farthest and Lengths are set.
 * @param acRig The copy's rig.
 * @param acActorAt Where the game has the copy.
 */
void MeasureCopyShape(CopyRules::Measures& aMeasures, const Rig& acRig, const glm::vec3& acActorAt) noexcept
{
    std::optional<float> farthest;
    for (const RigBone& bone : acRig.Bones)
        if (const auto cAt = PlaceOf(bone))
            KeepFarthest(farthest, glm::distance(*cAt, acActorAt));
    aMeasures.Farthest = farthest.value_or(0.f);

    for (size_t i = 0; i < CopyRules::kSegments.size(); ++i)
    {
        const RigBone& from = acRig.Bones[CopyRules::kSegments[i].first];
        const auto cFrom = PlaceOf(from);
        const auto cTo = PlaceOf(acRig.Bones[CopyRules::kSegments[i].second]);
        const float cScale = cFrom ? from.World().scale : 0.f;
        if (cFrom && cTo && cScale > 0.f)
            aMeasures.Lengths[i] = std::max(glm::distance(*cFrom, *cTo) / cScale, kLeastBoneLength);
    }
}

/**
 * Give the referee the bone lengths a copy must keep, read as the game animates it, before the first pose is written to its 3D.
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root.
 * @param acRig Its rig.
 * @param acActorAt Where the game has the copy.
 * @param aNow The time of this frame end.
 * @param aBody True for a dead NPC's body: its lengths are taken as its ragdoll lies.
 */
void KeepShapeBeforePosing(const uint32_t aFormId, const void* apRoot, const Rig& acRig, const glm::vec3& acActorAt, const std::chrono::steady_clock::time_point aNow,
                           const bool aBody) noexcept
{
    if (!CopyReferee::NeedsRest(aFormId, apRoot))
        return;
    CopyRules::Measures measures;
    MeasureCopyShape(measures, acRig, acActorAt);
    CopyReferee::KeepRest(aFormId, apRoot, measures.Lengths, aNow, aBody);
}

/**
 * Measure how far a copy's hands are from where its owner has them.
 *
 * @param aMeasures HandError is set when the owner sent where its hands are.
 * @param acRig The copy's rig.
 * @param acPose The owner's pose it was posed with.
 * @param apRoot The copy's 3D root.
 */
void MeasureCopyHands(CopyRules::Measures& aMeasures, const Rig& acRig, const RemotePose& acPose, void* apRoot) noexcept
{
    if (!acPose.HasHandCheck)
        return;
    const NiTransform& rootWorld = At<NiTransform>(apRoot, kWorldOffset);
    const glm::mat3 inverseRoot = glm::transpose(ToGlm(rootWorld.rotate));
    const glm::vec3 rootAt = ToGlm(rootWorld.translate);

    // Without leg trackers the copy stands as its own animation does, so its owner's crouch or seat lowers only the owner's hips.
    const auto cHips = PlaceOf(acRig.Bones[VRPose::kPelvis]);
    const float cHipsBelow = !acPose.HasLegs && acPose.HasHips && cHips ? (inverseRoot * (*cHips - rootAt)).z - acPose.HipOffset.z : 0.f;

    for (size_t side = 0; side < 2; ++side)
        if (const auto cHand = PlaceOf(acRig.Bones[side == 0 ? VRPose::kLeftHand : VRPose::kRightHand]))
            KeepFarthest(aMeasures.HandError, CopyRules::HandErrorOf(inverseRoot * (*cHand - rootAt), acPose.HandOffsets[side], cHipsBelow));
}

/**
 * Measure how far a copy's readied spells are from the hands they are in: the magic node and the spell's art hung on it.
 *
 * @param aMeasures SpellFromHand is set for a hand with something hung on its magic node.
 * @param acRig The copy's rig.
 */
void MeasureCopySpells(CopyRules::Measures& aMeasures, const Rig& acRig) noexcept
{
    for (size_t side = 0; side < 2; ++side)
    {
        void* pMagic = acRig.Magic[side].pNode;
        const auto cHand = PlaceOf(acRig.Bones[side == 0 ? VRPose::kLeftHand : VRPose::kRightHand]);
        if (!pMagic || !cHand || (ChildFingerprintOf(AsNode(pMagic)) & 0xFFFF) == 0)
            continue;
        KeepFarthest(aMeasures.SpellFromHand, glm::distance(ToGlm(At<NiTransform>(pMagic, kWorldOffset).translate), *cHand));
        ForEachChild(pMagic, [&aMeasures, &cHand](void* pArt) {
            if (!IsParticleSystem(pArt))
                KeepFarthest(aMeasures.SpellFromHand, glm::distance(ToGlm(At<NiTransform>(pArt, kWorldOffset).translate), *cHand));
        });
    }
}

/**
 * Measure how far what a copy's weapon hands hold is drawn from where its own parent holds it, 30 units up from the grip so a turned blade counts too.
 *
 * @param aMeasures WeaponLoose is set for an attach node with something below it.
 * @param acRig The copy's rig.
 */
void MeasureCopyWeaponMounts(CopyRules::Measures& aMeasures, const Rig& acRig) noexcept
{
    const auto cUpTheBlade = [](const NiTransform& acWorld) { return ToGlm(acWorld.translate) + ToGlm(acWorld.rotate) * glm::vec3(0.f, 30.f * acWorld.scale, 0.f); };
    for (const RigBone& attach : acRig.Attach)
    {
        if (!attach.pNode)
            continue;
        VisitBelow(attach.pNode, 256, [&aMeasures, &cUpTheBlade](void* pObject) {
            void* pParent = At<void*>(pObject, kParentOffset);
            if (pParent && !IsParticleSystem(pObject))
                KeepFarthest(aMeasures.WeaponLoose, glm::distance(cUpTheBlade(At<NiTransform>(pObject, kWorldOffset)),
                                                                  cUpTheBlade(WorldFromLocal(At<NiTransform>(pParent, kWorldOffset), At<NiTransform>(pObject, kLocalOffset)))));
            return true;
        });
    }
}

/**
 * Measure a copy's weapons against what its owner holds: whether each hand the owner holds something in shows something, how far it is from the hand,
 * and whether the copy's game has the weapon drawn.
 *
 * @param aMeasures Missing and WeaponFromHand are set for the hands the owner holds something in, NotDrawn for the right slot's hand.
 * @param acRig The copy's rig.
 * @param acPose The owner's pose it was posed with.
 * @param aDrawn Whether the copy's own state has its weapon drawn.
 */
void MeasureCopyWeapons(CopyRules::Measures& aMeasures, const Rig& acRig, const RemotePose& acPose, const bool aDrawn) noexcept
{
    if (!acPose.HasWeapons)
        return;
    for (size_t side = 0; side < 2; ++side)
    {
        const size_t cSlot = SlotHeldBy(side, acPose.LeftHanded);
        // A torch is in the left slot's hand with nothing drawn, so only the right slot's hand says the owner has drawn.
        constexpr size_t cRightSlot = 1;
        if (cSlot == cRightSlot)
            aMeasures.NotDrawn = acPose.WeaponHeld[side] && !aDrawn;
        const RigBone& attach = acRig.Attach[cSlot];
        const auto cHand = PlaceOf(acRig.Bones[side == 0 ? VRPose::kLeftHand : VRPose::kRightHand]);
        if (!acPose.WeaponHeld[side] || !attach.pNode || !cHand)
            continue;
        const bool cEmpty = (ChildFingerprintOf(AsNode(attach.pNode)) & 0xFFFF) == 0;
        aMeasures.Missing = aMeasures.Missing.value_or(false) || cEmpty;
        if (!cEmpty)
            KeepFarthest(aMeasures.WeaponFromHand, glm::distance(ToGlm(attach.World().translate), *cHand));
    }
}

/**
 * Measure a remote player's copy as this frame end draws it, and have the referee judge it (CopyReferee::Judge).
 * A copy knocked into its ragdoll is the physics' and is not judged.
 *
 * @param aFormId The copy.
 * @param apActor The copy.
 * @param apRoot Its 3D root.
 * @param acRig Its rig.
 * @param acPose The owner's pose it was posed with.
 * @param aNow The time of this frame end.
 */
void JudgeDrawnCopy(const uint32_t aFormId, Actor* apActor, void* apRoot, const Rig& acRig, const RemotePose& acPose, const std::chrono::steady_clock::time_point aNow) noexcept
{
    if (apActor->actorState.IsInKnockRagdoll())
        return;
    CopyRules::Measures measures;
    MeasureCopyShape(measures, acRig, glm::vec3(apActor->position.x, apActor->position.y, apActor->position.z));
    MeasureCopyHands(measures, acRig, acPose, apRoot);
    MeasureCopySpells(measures, acRig);
    MeasureCopyWeapons(measures, acRig, acPose, apActor->actorState.IsWeaponFullyDrawn());
    MeasureCopyWeaponMounts(measures, acRig);
    if (acPose.HasScale && acRig.SkeletonRoot.pNode && acPose.RootScale > 0.f)
        measures.SizeRatio = At<NiTransform>(acRig.SkeletonRoot.pNode, kWorldOffset).scale / acPose.RootScale;
    CopyReferee::Judge(aFormId, apRoot, measures, aNow);
}

/**
 * Have the referee judge a copy that is not posed because a bone of it cannot be drawn: it is invisible or torn.
 *
 * @param aFormId The copy.
 * @param apRoot Its 3D root.
 * @param aNow The time of this frame end.
 * @param aBody True for a dead NPC's body.
 */
void JudgeUndrawableCopy(const uint32_t aFormId, void* apRoot, const std::chrono::steady_clock::time_point aNow, const bool aBody) noexcept
{
    CopyRules::Measures measures;
    measures.Farthest = std::numeric_limits<float>::infinity();
    CopyReferee::Judge(aFormId, apRoot, measures, aNow, aBody);
}

/**
 * Judge a dead NPC's body that another game is moving, as this frame end draws it: in one piece, where its owner has it, its bones their length.
 *
 * @param aFormId The body.
 * @param apActor The body.
 * @param apRoot Its 3D root.
 * @param acRig Its rig.
 * @param acPose The owner's pose it was posed with.
 * @param aNow The time of this frame end.
 */
void JudgeDrawnBody(const uint32_t aFormId, const Actor* apActor, void* apRoot, const Rig& acRig, const RemotePose& acPose,
                    const std::chrono::steady_clock::time_point aNow) noexcept
{
    const bool cOwnerSaysWhere = acPose.HasRootPosition && IsFiniteVector(acPose.RootPosition);
    const glm::vec3 cOwnerAt = cOwnerSaysWhere ? acPose.RootPosition : glm::vec3(apActor->position.x, apActor->position.y, apActor->position.z);
    CopyRules::Measures measures;
    MeasureCopyShape(measures, acRig, cOwnerAt);
    CopyReferee::Judge(aFormId, apRoot, measures, aNow, true);
}

/**
 * Check whether this frame ends on the game's main thread, the one that updates and draws the world.
 * A loading screen's frames end on another thread while the main thread loads, and frees 3D, cells and forms the frame end would touch.
 * Before the main loop's first frame no thread is known yet, and the frame end runs as it always did.
 *
 * @return False on another thread than the main one, once that one is known.
 */
bool IsMainThreadFrameEnd() noexcept
{
#ifdef SKYRIMVR
    // TEMPORARY (SkippedFrameEnds): the frame ends skipped, logged at the next one on the main thread, at most once a second.
    // Every such line must follow a loading screen; one in play means frames end elsewhere there too, and the copies are not posed at those.
    static std::atomic<uint32_t> s_skipped{0};
    static std::atomic<uint32_t> s_skippedOn{0};
    static std::atomic<std::chrono::steady_clock::rep> s_firstSkippedAt{0};
    static std::chrono::steady_clock::time_point s_nextSkipLine{};

    const uint32_t cMainThread = GameMainThreadId();
    const uint32_t cThread = GetCurrentThreadId();
    if (cMainThread == 0 || cThread == cMainThread)
    {
        const auto cNow = std::chrono::steady_clock::now();
        if (s_skipped.load() > 0 && cNow >= s_nextSkipLine)
        {
            s_nextSkipLine = cNow + std::chrono::seconds(1);
            const uint32_t cSkipped = s_skipped.exchange(0);
            const auto cFirst = std::chrono::steady_clock::time_point(std::chrono::steady_clock::duration(s_firstSkippedAt.load()));
            spdlog::info("VRBodySync: TEMPORARY {} frame ends skipped on thread {} in the {:.1f} s up to this one on the main thread", cSkipped, s_skippedOn.load(),
                         std::chrono::duration<float>(cNow - cFirst).count());
        }
        return true;
    }
    if (s_skipped.fetch_add(1) == 0)
    {
        s_skippedOn = cThread;
        s_firstSkippedAt = std::chrono::steady_clock::now().time_since_epoch().count();
    }
    static std::atomic<bool> s_said{false};
    if (!s_said.exchange(true))
        spdlog::info("VRBodySync: a frame ended on thread {}, not the game's main thread {} (a loading screen); such frames leave the world and the copies alone",
                     GetCurrentThreadId(), cMainThread);
    return false;
#else
    return true;
#endif
}
} // namespace

void OnFrameEnd() noexcept
{
    // Nothing of the world is drawn under a loading screen, and the main thread may be freeing what this would read and write.
    // The poses kept for the game's updates are forgotten too, as the load may free the 3D they were taken from.
    if (!IsMainThreadFrameEnd())
    {
        PoseReplay::ForgetAll();
        return;
    }
    // The places the interpolation kept so far are this frame end's; one kept while it runs waits for the next (PosedCopyPlacement).
    PosedCopyPlacement::StartFrameEnd();
    // The poses written below are kept for the game's update that would otherwise undo them while the next frame is drawn.
    PoseReplay::StartFrameEnd();
#ifdef SKYRIMVR
    // PlaceCorpse's asks for the land under a corpse, read here on the main thread, where cells load and unload.
    AnswerLandHeightAsks();
    FindHeldActors();
#endif

    /**
     * On the way out whichever way this returns: gives the places taken for copies not posed in this frame, and forgets their kept poses.
     */
    struct FrameEndLast
    {
        /**
         * Give the places left (PosedCopyPlacement::FinishFrameEnd) and forget the poses not kept again (PoseReplay::FinishFrameEnd).
         */
        ~FrameEndLast()
        {
            PosedCopyPlacement::FinishFrameEnd();
            PoseReplay::FinishFrameEnd();
        }
    } frameEndLast;

#ifdef SKYRIMVR
    /**
     * Keeps, on the way out after the nocked arrows, the transforms of every copy posed in this frame, bow strings drawn.
     */
    struct PosesKeptLast
    {
        //! The copies posed in this frame, with the 3D root each was posed on, and whether its pose follows that root (PoseReplay::Keep).
        std::vector<std::tuple<uint32_t, void*, bool>> Posed;

        /**
         * Keep each posed copy's transforms as drawn (PoseReplay::Keep).
         */
        ~PosesKeptLast()
        {
            for (const auto& [formId, pRoot, followRoot] : Posed)
                if (const auto cIt = s_rigs.find(formId); cIt != s_rigs.end())
                    PoseReplay::Keep(formId, pRoot, KeepPosedTransforms(cIt->second, pRoot, !followRoot), followRoot);
        }
    } posesKeptLast;

    // The nocked arrows go last, once every hand is where it ends up this frame, whichever way this returns.
    struct ArrowsLast
    {
        ~ArrowsLast() { PlaceNockedArrows(); }
    } arrowsLast;
#endif

    TiltedPhoques::Vector<std::pair<uint32_t, RemotePose>> poses;
    {
        std::shared_lock lock(s_posesLock);
        for (const auto& [formId, pose] : s_poses)
            poses.emplace_back(formId, pose);
    }

    // Skeletons of players who left.
    for (auto it = s_rigs.begin(); it != s_rigs.end();)
    {
        const uint32_t formId = it->first;
        const bool stillPosed = std::any_of(poses.begin(), poses.end(), [formId](const auto& acEntry) { return acEntry.first == formId; });
        it = stillPosed ? std::next(it) : s_rigs.erase(it);
    }

    s_copyBlades.clear();
    if (poses.empty())
    {
#ifdef SKYRIMVR
        StopLocalBlades(std::chrono::steady_clock::now());
        ReleaseUnseenWeaponBodies();
#endif
        return;
    }

    PerfCounterScope perfScope(PerfCounter::kVRPoseApply);
    const auto now = std::chrono::steady_clock::now();

    // TEMPORARY, see WatchPoseSteps: for each remote player's copy, the frame ends it was posed at, and why not at the others.
    // Logged every 10 s for a copy posed at some frame ends and not at others.
    struct FrameEndCount
    {
        uint32_t Frames = 0;
        uint32_t Posed = 0;
        uint32_t NoBody = 0;
        uint32_t Down = 0;
        uint32_t Skeleton = 0;
        uint32_t OutOfView = 0;
        uint32_t Unusable = 0;
        // How often it went from posed to not posed or back, and at how many frame ends the view check at its bones would have decided otherwise.
        uint32_t Switches = 0;
        uint32_t BonesViewDiffers = 0;
        bool WasPosed = false;
        std::chrono::steady_clock::time_point NextLog{};
    };
    // TEMPORARY: counts a switch whichever way the frame end below leaves the copy.
    struct SwitchCount
    {
        FrameEndCount* pCount = nullptr;
        bool Posed = false;
        ~SwitchCount()
        {
            if (!pCount)
                return;
            if (pCount->Frames > 1 && Posed != pCount->WasPosed)
                ++pCount->Switches;
            pCount->WasPosed = Posed;
        }
    };
    static std::unordered_map<uint32_t, FrameEndCount> s_frameEndCounts;
    // TEMPORARY (PoseKeepDiag): this frame end's number, so a copy is compared only with the frame end right before.
    static uint64_t s_frameEndNumber = 0;
    ++s_frameEndNumber;

    for (const auto& [formId, pose] : poses)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        FrameEndCount* pCount = nullptr;
        if (pActor && pActor->GetExtension() && pActor->GetExtension()->IsRemotePlayer())
        {
            pCount = &s_frameEndCounts[formId];
            if (pCount->NextLog == std::chrono::steady_clock::time_point{})
                pCount->NextLog = now + std::chrono::seconds(10);
            else if (now >= pCount->NextLog)
            {
                if (pCount->Posed && pCount->Posed < pCount->Frames)
                    spdlog::info("PoseFlipDiag: copy {:X} posed at {} of {} frame ends in 10 s; not posed: no 3D {}, dead or down {}, skeleton not matched {}, out of view {}, "
                                 "a bone the renderer cannot use {}; switched between posed and not {} times; the view check at its bones would have decided otherwise at {}",
                                 formId, pCount->Posed, pCount->Frames, pCount->NoBody, pCount->Down, pCount->Skeleton, pCount->OutOfView, pCount->Unusable, pCount->Switches,
                                 pCount->BonesViewDiffers);
                const bool cWasPosed = pCount->WasPosed;
                *pCount = FrameEndCount{};
                pCount->WasPosed = cWasPosed;
                pCount->NextLog = now + std::chrono::seconds(10);
            }
            ++pCount->Frames;
        }
        SwitchCount switchCount{pCount};
        void* pRoot = pActor ? pActor->GetNiNode() : nullptr;
        if (!pRoot)
        {
            if (pCount)
                ++pCount->NoBody;
            continue;
        }

        // A dead or downed player copy belongs to its ragdoll: posing it fights the death animation and stands it in the air.
        // A dead NPC's owner sends bones only while moving it (dragged, thrown, shoved), so those bones are applied.
        // isBody marks a dead body moved by its owner; for one, each reason the pose is skipped below is logged.
        bool isBody = false;
        const auto whyNotPosed = [&isBody, &now, formId](const char* acpWhy, const float aValue = 0.f)
        {
            if (!isBody)
                return;
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextWhy;
            auto& next = s_nextWhy[formId];
            if (now < next)
                return;
            next = now + std::chrono::seconds(5);
            spdlog::info("VRBodySync: body {:X} not posed this time: {} ({:.0f})", formId, acpWhy, aValue);
        };

        // An NPC knocked into its ragdoll is a body too while its owner carries it (AnimationSystem::SerializeMovement).
        const ActorExtension* pBodyExtension = pActor->GetExtension();
        const bool cKnockedNpc = pBodyExtension && !pBodyExtension->IsRemotePlayer() && !pBodyExtension->IsLocalPlayer() && pActor->actorState.IsInKnockRagdoll() &&
                                 !pActor->actorState.IsBleedingOut();
#ifndef SKYRIMVR
        // On flat only remote players are posed: an NPC's body sent by its owner is placed through VR's physics (PlaceCorpse), which flat lacks.
        if (!pBodyExtension || !pBodyExtension->IsRemotePlayer())
            continue;
#endif
        if (pActor->actorState.IsDeadOrDying() || pActor->actorState.IsBleedingOut() || cKnockedNpc)
        {
            if (pCount)
                ++pCount->Down;
            if (!pBodyExtension || pBodyExtension->IsRemotePlayer() || pBodyExtension->IsLocalPlayer())
                continue;

            // Only a properly dead body or one lying in its ragdoll: a downed one gets back up, and a dying one is playing its death animation.
            // Writing bones into either fights the game. The sender does not send for those, and this refuses them from an older client.
            if (!pActor->actorState.IsDead() && !cKnockedNpc)
                continue;
            isBody = true;
            {
                std::scoped_lock lock(s_bodyPosedLock);
                s_bodyPosedByOwnerAt[formId] = now;
            }

            // The other half of the sender's line, so one log shows the whole chain.
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextSaid;
            auto& next = s_nextSaid[formId];
            if (now >= next)
            {
                next = now + std::chrono::seconds(5);
                spdlog::info("VRBodySync: posing body {:X} from its owner's bones (someone is moving it over there)", formId);
            }
        }
        else if (pBodyExtension && !pBodyExtension->IsRemotePlayer() && !pBodyExtension->IsLocalPlayer())
        {
            // A living NPC whose owner sends its bones is in a hand in that game (CaptureHeldPose); the other half of the sender's line.
            static std::unordered_map<uint32_t, Throttle> s_heldSaid;
            if (s_heldSaid.try_emplace(formId, std::chrono::seconds(5)).first->second.TakeTurn(now))
                spdlog::info("VRBodySync: posing NPC {:X} from its owner's bones (a hand holds it over there)", formId);
        }

        Rig& rig = s_rigs[formId];
        const bool cGone = rig.pRoot != pRoot || !rig.Valid || !RigIntact(rig);
        // Only worth asking once the rig is known good, and not more than a few times a second.
        const bool cRestructured = !cGone && now >= rig.RestructureAt && !RigStructureUnchanged(rig);

        // A body with no readable skeleton is sent as a position only, and needs no rig.
        // The whole tree is shifted by however far the owner has it from where this side does.
        if (pose.NoBones)
        {
            if (!pose.HasRootPosition)
                continue;

            const glm::vec3 wanted{pose.RootPosition[0], pose.RootPosition[1], pose.RootPosition[2]};
            if (!IsFiniteVector(wanted))
                continue;

            const glm::vec3 offset = wanted - ToGlm(At<NiTransform>(pRoot, kWorldOffset).translate);
            // Half a cell apart is a desync, not a drag.
            if (glm::dot(offset, offset) > 2048.f * 2048.f || glm::dot(offset, offset) < 0.0001f)
                continue;

            ShiftTree(pRoot, offset);

            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextBoneless;
            auto& nextBoneless = s_nextBoneless[formId];
            if (now >= nextBoneless)
            {
                nextBoneless = now + std::chrono::seconds(5);
                spdlog::info("VRBodySync: body {:X} has no humanoid skeleton; moved its whole tree {:.1f} units to where its owner has it", formId, glm::length(offset));
            }
            continue;
        }

        if (cGone || cRestructured)
        {
            if (cGone && rig.pRoot == pRoot && now < rig.RetryAt)
            {
                if (pCount)
                    ++pCount->Skeleton;
                continue;
            }
            if (!ResolveRig(pRoot, rig, cGone))
            {
                if (pCount)
                    ++pCount->Skeleton;
                rig.RetryAt = now + std::chrono::seconds(1);
                whyNotPosed("its skeleton could not be matched to the bones being sent");
                continue;
            }
            rig.RestructureAt = now + std::chrono::milliseconds(200);
        }

        // A body being moved over there is checked for view where its owner has it, not at its own bones.
        // Its bones are still where its ragdoll left it here, so it would vanish whenever that old spot is out of view.
        // A live copy is checked where it is drawn (DrawnChest).
        const glm::vec3 cBonesChest = ToGlm(rig.Bones[VRPose::kSpine2].World().translate);
        glm::vec3 viewPoint = isBody ? cBonesChest : DrawnChest(pRoot, pose);
        if (isBody && pose.HasRootPosition && IsFiniteVector(pose.RootPosition))
            viewPoint += pose.RootPosition - ToGlm(At<NiTransform>(pRoot, kWorldOffset).translate);
        // Once in view, a copy stays posed until it is 10 degrees past the cone's edge.
        // Without that margin, a copy at the edge is posed and let go at each small turn of the head.
        constexpr float cLeaveMarginDegrees = 10.f;
        const bool cInView = IsInView(viewPoint, rig.InView ? cLeaveMarginDegrees : 0.f);
        // TEMPORARY, see FrameEndCount: what the check at the copy's bones, with no margin, would have said.
        if (pCount && !isBody && IsInView(cBonesChest) != cInView)
            ++pCount->BonesViewDiffers;
        rig.InView = cInView;
        if (!cInView)
        {
#ifdef SKYRIMVR
            // Its weapon body stays in the world out of view too, where the game's animation has it.
            // Taking it out and back in each time the copy leaves view would be churn for nothing.
            UpdateWeaponBodies(formId, pActor, rig);
#endif
            whyNotPosed("out of view");
            if (pCount)
                ++pCount->OutOfView;
            continue;
        }

        // A body whose bones are no longer usable is not drawn, and writing our transforms into it keeps it that way.
        // So it is let go: the game's animation rewrites those bones within a frame and the body comes back.
        // Logged once every ten seconds per actor.
        UnusableBone unusable;
        if (!IsBodyUsable(rig, unusable))
        {
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextComplaint;
            auto& next = s_nextComplaint[formId];
            if (now >= next)
            {
                next = now + std::chrono::seconds(10);
                const auto& world = unusable.World;
                const glm::mat3 rotation = ToGlm(world.rotate);
                // A real rotation's columns are all 1 long.
                const glm::vec3 columnLengths(glm::length(rotation[0]), glm::length(rotation[1]), glm::length(rotation[2]));
                const char* boneName = unusable.Name ? unusable.Name : "none";

                spdlog::warn("VRBodySync: actor {:X} has a bone the renderer cannot use "
                             "({}: scale {:.3f}, "
                             "rotation column lengths ({:.4f}), "
                             "at ({:.1f})); "
                             "not posing it until the game puts it right",
                             formId,
                             boneName, world.scale,
                             columnLengths,
                             world.translate);
            }
            whyNotPosed("a bone the renderer cannot use");
            if (pCount)
                ++pCount->Unusable;
            // A copy knocked into its ragdoll is the physics' and is not judged (JudgeDrawnCopy).
            if (isBody || (pCount && !pActor->actorState.IsInKnockRagdoll()))
                JudgeUndrawableCopy(formId, pRoot, now, isBody);
            continue;
        }

        // TEMPORARY (PoseKeepDiag): whether the bones are still where the last frame end put them, on the body: measured from the copy's 3D root,
        // so the body moving as the game places it is not counted, and the animation's stance coming back is.
        // A pelvis that moved less than this since the last frame end was left alone.
        constexpr float cLeftAloneWithin = 0.5f;
        const RigBone& keptPelvis = rig.Bones[VRPose::kPelvis];
        const bool cWatchKeep = pCount && !isBody && (keptPelvis.pNode || keptPelvis.pEntry);
        const bool cPosedJustBefore = cWatchKeep && rig.PelvisLeftAt != 0 && rig.PelvisLeftAt + 1 == s_frameEndNumber;
        const bool cStillWhereLeft = cPosedJustBefore && glm::distance(OnRoot(pRoot, keptPelvis.World().translate), rig.PelvisLeft) < cLeftAloneWithin;

        // The bones hold what the last frame drew of the pose the last frame end wrote, until this one writes the next.
        if (pCount && !isBody && rig.PosedAt != 0 && rig.PosedAt + 1 == s_frameEndNumber)
            TellAuditOfDrawnCopy(formId, rig);

        // TEMPORARY (LegLocalDiag): whether the walk animation still moves the legs underneath the replay, read before the pose is written.
        if (pCount && !isBody)
        {
            const RigBone& calf = rig.Bones[VRPose::kLeftCalf];
            if (calf.pNode || calf.pEntry)
                LegLocalDiag::Note(pActor, calf.pNode ? &At<NiTransform>(calf.pNode, kLocalOffset) : nullptr,
                                   calf.pEntry ? reinterpret_cast<const NiTransform*>(calf.pEntry + kBoneEntryLocal) : nullptr, pActor->position.x, pActor->position.y);
        }

        // A player copy knocked into its ragdoll keeps lengths that are not the ones it stands with; a dead body keeps its ragdoll's.
        const bool cStandingCopy = !pActor->actorState.IsInKnockRagdoll() && pActor->GetExtension() && pActor->GetExtension()->IsRemotePlayer();
        if (isBody || cStandingCopy)
            KeepShapeBeforePosing(formId, pRoot, rig, glm::vec3(pActor->position.x, pActor->position.y, pActor->position.z), now, isBody);

        // Its place for this frame, kept by the interpolation, is given now, so the pose below is the last thing written to it before it is drawn.
        PosedCopyPlacement::GiveKeptPlace(pActor);

#ifdef SKYRIMVR
        // A living copy's pose goes onto its animation, not onto the last frame's pose.
        // A body its owner moves is placed whole below, and a copy knocked into its ragdoll is left to the ragdoll's physics.
        if (!isBody && !pose.HasRootPosition && !pActor->actorState.IsInKnockRagdoll())
            RebuildStanceFromAnimation(rig);
#endif

        // The root is placed first, so the bone world transforms below are built on the right origin.
        // Like the bones, it is written at the renderer's frame end, after the local ragdoll's turn, so the ragdoll cannot drag it back.
        // worldOffset is how far the whole body moves to be where its owner has it.
        // PoseActor applies it to every bone, because the renderer follows the bones and not the root.
        glm::vec3 worldOffset{};
        if (pose.HasRootPosition)
        {
            const glm::vec3& wanted = pose.RootPosition;
            if (IsFiniteVector(wanted))
            {
                NiTransform& rootWorld = At<NiTransform>(pRoot, kWorldOffset);
                worldOffset = wanted - ToGlm(rootWorld.translate);
                // A body half a cell away is a desync, not a drag; hauling the skeleton that far would look worse than leaving it.
                if (glm::dot(worldOffset, worldOffset) > 2048.f * 2048.f)
                {
                    // Bent but not moved. Each side's ragdoll drops a corpse on its own, and the two can land far apart.
                    whyNotPosed("more than 2048 units from where its owner has it, so bent in place and not moved; units apart",
                                glm::length(worldOffset));
                    worldOffset = glm::vec3{};
                }
                else
                    rootWorld.translate = wanted; // NiPoint3 derives from glm::vec3
            }
        }

        // Hips. The pose is rotations, so a crouch or a lean, which moves the body against its root, needs this offset too.
        // Moving every bone puts the hip joint where the sender's is, and the leg rotations then swing the feet from there.
        // The whole body moves: the spine hangs off NPC COM beside the pelvis, so moving only the pelvis would pull the legs off the torso.
        if (pose.HasHips)
        {
            const RigBone& pelvis = rig.Bones[VRPose::kPelvis];
            if (pelvis.pNode || pelvis.pEntry)
            {
                const NiTransform& rootWorld = At<NiTransform>(pRoot, kWorldOffset);
                const glm::vec3 wanted = ToGlm(rootWorld.translate) + ToGlm(rootWorld.rotate) * pose.HipOffset;
                glm::vec3 delta = wanted - ToGlm(pelvis.World().translate);
                // Without leg trackers, only where the body stands is used, not its height.
                // The legs are this copy's walk animation, so lowering it to the owner's crouch would sink the feet.
                // The owner's VRIK body stands behind its root, so this also puts the copy where it can be hit.
                if (!pose.HasLegs)
                {
                    const glm::mat3 rootRotation = ToGlm(rootWorld.rotate);
                    glm::vec3 local = glm::transpose(rootRotation) * delta;
                    local.z = 0.f;
                    delta = rootRotation * local;
                }
                // A hip a body-length away from where this copy has it is a bad read, not a crouch.
                if (IsFiniteVector(delta) && glm::dot(delta, delta) < 256.f * 256.f)
                    worldOffset += delta;
            }
        }

#ifdef SKYRIMVR
        const std::array<BladeExtent, 2> bladeExtents = MeasureCopyBlades(pActor, rig);
#endif
        PoseActor(rig, pose, worldOffset);
        rig.PosedTick = pose.ShownTick;
        rig.PosedLegs = pose.HasLegs;
        rig.PosedAt = s_frameEndNumber;
        if (pCount)
            ++pCount->Posed;
        // TEMPORARY (LegLocalDiag): the foot against the pelvis as this frame end leaves them, which the replay draws.
        if (pCount && !isBody)
        {
            const RigBone& foot = rig.Bones[VRPose::kLeftFoot];
            const RigBone& hips = rig.Bones[VRPose::kPelvis];
            if ((foot.pNode || foot.pEntry) && (hips.pNode || hips.pEntry))
            {
                const glm::vec3 cFootOnHips = ToGlm(foot.World().translate) - ToGlm(hips.World().translate);
                LegLocalDiag::NoteFoot(formId, cFootOnHips.x, cFootOnHips.y, cFootOnHips.z);
            }
        }
        if (cWatchKeep)
        {
            const PoseReplay::Updates cUpdates = PoseReplay::TakeUpdates(formId);
            if (cPosedJustBefore)
                PoseKeepDiag::NotePosed(formId, cStillWhereLeft, glm::length(glm::vec2(worldOffset.x, worldOffset.y)), cUpdates);
            rig.PelvisLeft = OnRoot(pRoot, keptPelvis.World().translate);
            rig.PelvisLeftAt = s_frameEndNumber;
        }
        // Confirm in the log the first time this copy's fingers are posed.
        // Without it, "fingers worked" and "finger code never ran" look the same: both are just the absence of a warning.
        const bool leftFound = rig.FingersFound[kLeftSide];
        const bool rightFound = rig.FingersFound[kRightSide];
        static std::unordered_set<uint32_t> s_fingersLogged;
        if (pose.HasFingers && (leftFound || rightFound) && s_fingersLogged.insert(formId).second)
            spdlog::info("VRBodySync: actor {:X} fingers posed (left {}, right {})", formId, leftFound, rightFound);
        switchCount.Posed = true;
        ReachHands(rig, pose);
        PlaceWeapons(rig, pose);
        PlaceHeldObjects(rig);
#ifdef SKYRIMVR
        // The pose as drawn, kept once the arrows are placed, for the game's update that would otherwise undo it while the next frame is drawn.
        // A body moved by its owner is placed here at the owner's spot, not where the game has it: its pose stays where it was drawn.
        posesKeptLast.Posed.emplace_back(formId, pRoot, !pose.HasRootPosition);
#endif
        LogWeaponHandsOnce(formId, rig, pose);
        NoteCopyGrips(formId, rig, pose);
        // The weapons' physics bodies, blade contact and the drawn pose for the hit rule exist only in VR builds.
#ifdef SKYRIMVR
        LogPhysicsOnce(formId, rig);
        UpdateWeaponBodies(formId, pActor, rig);
        RecordCopyBlades(formId, pActor, bladeExtents);
        if (!isBody && pActor->GetExtension() && pActor->GetExtension()->IsRemotePlayer())
            RecordDrawnPose(formId, pActor, rig);
#endif
        // Where the drawn weapon is, with its axes, for the rig's physics tests (live-check "DO drop ... onto copy weapon").
        // Also how far the attach node is from the right hand and what hangs below it now: a sword left in its sheath leaves it empty.
        if (rig.Attach[1].pNode && !rig.AttachBelow[1].empty())
        {
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextWeaponLog;
            auto& nextWeaponLog = s_nextWeaponLog[formId];
            if (now >= nextWeaponLog)
            {
                nextWeaponLog = now + std::chrono::seconds(5);
                const NiTransform& weapon = rig.Attach[1].World();
                const glm::mat3 axes = ToGlm(weapon.rotate);
                const RigBone& rightHand = rig.Bones[VRPose::kRightHand];
                const float cFromHand = rightHand.pNode || rightHand.pEntry ? glm::distance(ToGlm(weapon.translate), ToGlm(rightHand.World().translate)) : -1.f;
                float blade = 0.f;
#ifdef SKYRIMVR
                if (bladeExtents[1].pNode)
                    blade = BladeAt(bladeExtents[1]).Length;
#endif
                std::string below;
                ForEachChild(rig.Attach[1].pNode, [&below](void* pChild) {
                    const char* pName = GetName(pChild);
                    below += fmt::format("{}'{}'", below.empty() ? "" : ", ", pName ? pName : "");
                });
                spdlog::info("PhysicsProbe: actor {:X} right weapon drawn at ({:.1f}); its x axis ({:.2f}), y ({:.2f}), z ({:.2f}); its blade reaches {:.0f}; {:.0f} from the right hand, below it now: {}",
                             formId, weapon.translate, axes[0], axes[1], axes[2], blade, cFromHand, below.empty() ? "nothing" : below);
            }
        }
#ifdef SKYRIMVR
        if (!isBody)
            LogWeaponNodes(formId, pActor, pRoot, now);
#endif

        // Hands as shown, measured after posing against the owner's own numbers, both relative to the 3D root in its own space.
        // A difference in z is a hand at the wrong height; in x or y, one too far forward or out to the side.
        if (pose.HasHandCheck && (rig.Bones[VRPose::kLeftHand].pNode || rig.Bones[VRPose::kLeftHand].pEntry))
        {
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextHandLog;
            auto& nextHandLog = s_nextHandLog[formId];
            if (now >= nextHandLog)
            {
                nextHandLog = now + std::chrono::seconds(5);
                const NiTransform& rootWorld = At<NiTransform>(pRoot, kWorldOffset);
                const glm::mat3 inverseRoot = glm::transpose(ToGlm(rootWorld.rotate));
                const glm::vec3 rootAt = ToGlm(rootWorld.translate);
                const glm::vec3 copyLeft = inverseRoot * (ToGlm(rig.Bones[VRPose::kLeftHand].World().translate) - rootAt);
                const glm::vec3 copyRight = inverseRoot * (ToGlm(rig.Bones[VRPose::kRightHand].World().translate) - rootAt);
                spdlog::info("VRBodySync: actor {:X} hands -- owner L({:.1f}) R({:.1f}); copy L({:.1f}) R({:.1f})", formId,
                             pose.HandOffsets[0], pose.HandOffsets[1], copyLeft, copyRight);
            }
        }
        LogBodyPlace(formId, pActor, pRoot, rig, now);
#ifdef SKYRIMVR
        LogSpellArt(formId, rig, now);
#endif
        if (isBody)
            JudgeDrawnBody(formId, pActor, pRoot, rig, pose, now);
        else if (pActor->GetExtension() && pActor->GetExtension()->IsRemotePlayer())
            JudgeDrawnCopy(formId, pActor, pRoot, rig, pose, now);
    }

#ifdef SKYRIMVR
    StopLocalBlades(now);
    ReleaseUnseenWeaponBodies();
#endif
}

/**
 * Work out how far a position is from where the player is looking, to tell whether they are looking at it.
 *
 * @param acPosition A position in the game's world.
 * @return The angle in degrees, 0 dead centre; -1 without the headset's node; 180, straight behind, when its numbers are broken.
 */
float HeadsetAngleTo(const NiPoint3& acPosition) noexcept
{
    if (!VRControllers::HeadsetTransform())
        return -1.f;
    // Broken numbers count as looking away, so nothing is taken as looked at.
    const auto cHead = VRControllers::HeadSpaceNow();
    if (!cHead)
        return 180.f;

    // Closer than a game unit, the head is on the point: it counts as looked at.
    if (glm::distance(ToGlm(acPosition), cHead->Position) < 1.f)
        return 0.f;
    return glm::degrees(cHead->AngleFromGaze(ToGlm(acPosition)));
}

/**
 * Find where the player's head is and which way it faces, to place other players' voices around it.
 *
 * @param aPosition Set to where the head is in the game's world.
 * @param aForward Set to which way it faces.
 * @param aRight Set to which way is its right.
 * @return False when the headset cannot be read; the three values are then left as they were.
 */
bool HeadsetPose(glm::vec3& aPosition, glm::vec3& aForward, glm::vec3& aRight) noexcept
{
    const auto cHead = VRControllers::HeadSpaceNow();
    if (!cHead)
        return false;

    aPosition = cHead->Position;
    aForward = cHead->Ahead();
    aRight = cHead->Right();
    return true;
}

bool IsRigParked(const PlayerCharacter* apPlayer) noexcept
{
    // Measured: 5 units with the map shut, 107116 the frame after it opened. A play space is a room, so 200 is generous.
    constexpr float cMaxPlaySpace = 200.f;

    const NiTransform* pHmdTransform = VRControllers::HeadsetTransform();
    if (!apPlayer || !pHmdTransform)
        return false;

    const glm::vec2 cOffset(pHmdTransform->translate.x - apPlayer->position.x, pHmdTransform->translate.y - apPlayer->position.y);
    return glm::length(cOffset) > cMaxPlaySpace;
}

/**
 * Whether a weapon hangs first in one of the sheaths a right-hand weapon is put in (sword, dagger, axe, mace, back), as the game's draw moves it from there.
 * The draw moves the sheath's first child slot only, so a scabbard ("Scb") or an empty first slot does not count.
 * A skeleton's weapon styles (XPMSE: sword on the back, left hip, ...) move these same nodes under another parent, so the names find the sheath in every style.
 *
 * @param apActor The actor.
 * @return True when such a sheath's first slot holds a weapon; false without one, or without 3D.
 */
bool HasWeaponInSheath(Actor* apActor) noexcept
{
    void* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot)
        return false;
    for (const char* pSheathName : NiRead::kRightHandSheaths)
        if (NiRead::HoldsWeaponFirst(FindShallowest(pRoot, pSheathName)))
            return true;
    return false;
}

/**
 * Whether a bow hangs first in the node a bow is put away on, as HasWeaponInSheath tells it for the weapons that are swung.
 *
 * @param apActor The actor.
 * @return True when it does; false without one, or without 3D.
 */
bool HasBowInSheath(Actor* apActor) noexcept
{
    void* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    return pRoot && NiRead::HoldsWeaponFirst(FindShallowest(pRoot, NiRead::kBowSheath));
}

std::string DescribeBody(Actor* apActor) noexcept
{
    // Every parent and bone is checked with IsReadable, so the answers are cached for this one description.
    // Uncached, one description costs 10 to 80 ms.
    ReadableMemory::CacheScope regions;
    void* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot)
        return "no 3D";
    void* pSkeletonRoot = FindSkeletonRoot(pRoot);
    const uint32_t fingerprint = ChildFingerprintOf(AsNode(pRoot));
    const NiTransform& rootWorld = At<NiTransform>(pRoot, kWorldOffset);
    const NiTransform& skeletonWorld = At<NiTransform>(pSkeletonRoot, kWorldOffset);
    // Two things can hide an otherwise healthy body, and this tells them apart.
    // One: its 3D hangs in a subtree that is no longer in the scene, so walking up the parents never reaches the world.
    // Two: a posed bone has collapsed (world scale near zero, or a rotation that is no longer a rotation).
    // A collapsed bone hides the skinned body while everything attached to the actor still draws.
    // The scale of two posed bones and the length of a spine rotation row (1.000 for a true rotation) show that.
    void* pWalk = pRoot;
    uint32_t depth = 0;
    const char* pTopName = "?";
    while (depth < 64)
    {
        void* pParent = At<void*>(pWalk, kParentOffset);
        if (!pParent || !ReadableMemory::IsReadable(pParent, kNiAVObjectSize))
            break;
        pWalk = pParent;
        ++depth;
        if (const char* pName = GetName(pWalk); pName && ReadableMemory::IsReadable(pName, 2))
            pTopName = pName;
    }
    // The player is always drawn, so whatever tree the player hangs from is the one the world draws.
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    void* pPlayerRoot = pPlayer ? pPlayer->GetNiNode() : nullptr;
    const char* pSharesScene = pPlayerRoot ? (SceneTopOf(pPlayerRoot) == pWalk ? "yes" : "NO") : "unknown";

    BoneNodes nodes;
    float spineScale = -1.f, headScale = -1.f, spineRowLength = -1.f;
    if (FindBones(pRoot, nodes))
    {
        if (nodes[VRPose::kSpine2])
        {
            const NiTransform& spine = At<NiTransform>(nodes[VRPose::kSpine2], kWorldOffset);
            spineScale = spine.scale;
            spineRowLength = glm::length(ToGlm(spine.rotate)[0]);
        }
        if (nodes[VRPose::kHead])
            headScale = At<NiTransform>(nodes[VRPose::kHead], kWorldOffset).scale;
    }

    // Why the other player's hand does not land where the sender had it.
    // VRPose sends bone rotations only and PoseActor keeps each bone's own translation, so this skeleton decides where the hand lands.
    // Printing the copy's numbers next to the player's tells the three causes apart:
    //   1. A skeleton root at a different height (VRIK height calibration) shows as a different root height.
    //   2. Bones of different lengths show as different arm lengths.
    //   3. VRIK moving the hand by translation shows as the same root and arms but a different hand height.
    // Heights are measured from the 3D root, so the actor's world position does not enter into it.
    const auto describeReach = [](void* apRoot, void* apSkeletonRoot) -> std::string
    {
        if (!apRoot)
            return "none";

        BoneNodes reachNodes;
        if (!FindBones(apRoot, reachNodes))
            return "bones not found";

        const NiTransform& rootTransform = At<NiTransform>(apRoot, kWorldOffset);
        const glm::vec3 rootPos = ToGlm(rootTransform.translate);

        const auto heightOf = [&](void* apNode) -> float { return apNode ? ToGlm(At<NiTransform>(apNode, kWorldOffset).translate).z - rootPos.z : -999.f; };
        const auto lengthBetween = [&](void* apA, void* apB) -> float
        {
            if (!apA || !apB)
                return -1.f;
            return glm::length(ToGlm(At<NiTransform>(apA, kWorldOffset).translate) - ToGlm(At<NiTransform>(apB, kWorldOffset).translate));
        };

        const float skeletonLocalZ = apSkeletonRoot ? At<NiTransform>(apSkeletonRoot, kLocalOffset).translate.z : -999.f;

        return fmt::format("skelRootLocalZ {:.1f}, head {:.1f}, Lhand {:.1f}, Rhand {:.1f}, upperarm {:.1f}, forearm {:.1f}", skeletonLocalZ, heightOf(reachNodes[VRPose::kHead]),
                           heightOf(reachNodes[VRPose::kLeftHand]), heightOf(reachNodes[VRPose::kRightHand]),
                           lengthBetween(reachNodes[VRPose::kLeftUpperArm], reachNodes[VRPose::kLeftForearm]),
                           lengthBetween(reachNodes[VRPose::kLeftForearm], reachNodes[VRPose::kLeftHand]));
    };

    // Render state: a healthy actor is still not drawn when the renderer fades its node out.
    // CommonLibVR puts BSFadeNode's data at +0x128, but VR's NiNode keeps its children at +0x138, so +0x128 is not the fade here.
    // The words just past a VR NiNode are printed for the copy and for the always-drawn player; the word that differs is the fade.
    std::string renderWords;
    std::string playerWords;
    const auto dumpFloats = [](void* apNode, std::string& aOut)
    {
        if (!apNode || !ReadableMemory::IsReadable(apNode, 0x170))
        {
            aOut = "unreadable";
            return;
        }
        for (uint32_t offset = 0x140; offset < 0x160; offset += 4)
        {
            const float value = At<float>(apNode, offset);
            aOut += fmt::format("{}{:X}={:.3f}", aOut.empty() ? "" : " ", offset, std::isfinite(value) ? value : -999.f);
        }
    };
    dumpFloats(pRoot, renderWords);
    dumpFloats(pPlayerRoot, playerWords);

    return fmt::format("3D root {} with {} of {} child slots filled, root world scale {:.3f} at ({:.0f}, {:.0f}, {:.0f}), skeleton root {} world scale {:.3f}; "
                       "{} parents up to '{}' (same scene as the player: {}); spine scale {:.3f} rotation row {:.4f}, head scale {:.3f}; "
                       "copy words [{}]; player words [{}]; copy reach [{}]; player reach [{}]",
                       pRoot, fingerprint & 0xFFFF, fingerprint >> 16, rootWorld.scale, rootWorld.translate.x, rootWorld.translate.y, rootWorld.translate.z,
                       pSkeletonRoot == pRoot ? "missing" : "found", skeletonWorld.scale, depth, pTopName, pSharesScene, spineScale, spineRowLength, headScale, renderWords, playerWords,
                       describeReach(pRoot, pSkeletonRoot == pRoot ? nullptr : pSkeletonRoot), describeReach(pPlayerRoot, pPlayerRoot ? FindSkeletonRoot(pPlayerRoot) : nullptr));
}

// The local player's first-person hand, left (0) or right (1), or null when this build's PlayerCharacter does not hold it there.
// The name is checked the first time; after that, the same pooled name pointer shows it is still the same node.
void* FirstPersonHand(PlayerCharacter* apPlayer, const size_t aSide) noexcept
{
    static std::array<int, 2> s_state{}; // 0 unchecked, 1 the hand, -1 not the hand on this build
    static std::array<const char*, 2> s_name{};
    if (!apPlayer || s_state[aSide] < 0)
        return nullptr;

    void* pHand = At<void*>(apPlayer, kFirstPersonHandOffsets[aSide]);
    if (!pHand)
        return nullptr;

    if (s_state[aSide] == 0)
    {
        const char* pName = ReadableMemory::IsReadable(pHand, kNiAVObjectSize) ? GetName(pHand) : nullptr;
        const bool cReadable = pName && ReadableMemory::IsReadable(pName, 8);
        s_state[aSide] = cReadable && std::strcmp(pName, kHandNames[aSide]) == 0 ? 1 : -1;
        s_name[aSide] = pName;
        if (s_state[aSide] < 0)
        {
            spdlog::warn("VRBodySync: PlayerCharacter+0x{:X} is not the first-person {} hand (it is {}); where this player holds weapons is not sent", kFirstPersonHandOffsets[aSide],
                         aSide ? "right" : "left", cReadable ? pName : "unreadable");
            return nullptr;
        }
    }

    return GetName(pHand) == s_name[aSide] ? pHand : nullptr;
}

/**
 * Read bLeftHandedMode under [VRInput] from the game's SkyrimPrefs.ini settings; warn once when the game has no such setting.
 *
 * @return True when left-handed; false when right-handed or the setting cannot be read.
 */
bool ReadLeftHandedSetting() noexcept
{
    INISettingCollection* pPrefs = INISettingCollection::GetPrefs();
    const Setting* pSetting = pPrefs ? pPrefs->GetSetting("bLeftHandedMode:VRInput") : nullptr;
    static std::atomic<bool> s_saidUnread{false};
    if (!pSetting && !s_saidUnread.exchange(true))
        spdlog::warn("VRBodySync: bLeftHandedMode:VRInput is not among SkyrimPrefs.ini's settings; this player's weapons are sent as right-handed");
    return pSetting && pSetting->AsBool();
}

/**
 * Whether the local player plays left-handed (ReadLeftHandedSetting).
 * Read at most once a second, as the player can change it in the game's settings; each change is logged.
 *
 * @return True when left-handed; false when right-handed or the setting cannot be read.
 */
bool IsLocalLeftHanded() noexcept
{
    static std::atomic<bool> s_leftHanded{false};
    static std::atomic<std::chrono::steady_clock::time_point> s_readAt{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_readAt.load())
        return s_leftHanded.load();
    s_readAt = cNow + std::chrono::seconds(1);

    const bool cLeftHanded = ReadLeftHandedSetting();
    if (s_leftHanded.exchange(cLeftHanded) != cLeftHanded)
        spdlog::info("VRBodySync: this player now plays {}-handed", cLeftHanded ? "left" : "right");
    return cLeftHanded;
}

bool LocalHandPosition(const uint8_t aSide, glm::vec3& aOut) noexcept
{
    void* pHand = aSide <= 1 ? FirstPersonHand(PlayerCharacter::Get(), aSide) : nullptr;
    if (!pHand)
        return false;
    aOut = ToGlm(At<NiTransform>(pHand, kWorldOffset).translate);
    return true;
}

/**
 * The weapon the local player holds in one hand: the item of the slot that hand holds (SlotHeldBy), when it is a weapon.
 *
 * @param apPlayer The local player.
 * @param aSide The hand, 0 left, 1 right.
 * @return The weapon, or null when that hand holds a shield, a spell or nothing.
 */
const TESForm* LocalWeaponInHand(PlayerCharacter* apPlayer, const size_t aSide) noexcept
{
    const TESForm* pHeld = apPlayer->GetEquippedWeapon(static_cast<uint32_t>(SlotHeldBy(aSide, IsLocalLeftHanded())));
    return pHeld && pHeld->formType == FormType::Weapon ? pHeld : nullptr;
}

/**
 * Whether this hand holds something that parries: a weapon, or a worn shield in the hand that holds the left slot (the right hand when left-handed).
 * The game keeps a shield as worn armour, not as the hand's object.
 *
 * @param aSide The hand, 0 left, 1 right.
 * @return True when it parries.
 */
bool HandParries(const uint8_t aSide) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || aSide > 1)
        return false;
    if (LocalWeaponInHand(pPlayer, aSide))
        return true;
    if (SlotHeldBy(aSide, IsLocalLeftHanded()) != 0)
        return false;
    // Read at most once a second: it walks the whole inventory, and the blade stop asks ten times a second.
    static bool s_shield = false;
    static std::chrono::steady_clock::time_point s_readAt{};
    if (const auto cNow = std::chrono::steady_clock::now(); cNow - s_readAt >= std::chrono::seconds(1))
    {
        s_readAt = cNow;
        const Inventory shields = pPlayer->GetInventory(
            [](TESForm& aForm)
            {
                return aForm.formType == FormType::Armor &&
                       (static_cast<TESObjectARMO&>(aForm).slotType & static_cast<uint32_t>(BGSBipedObjectForm::Part::Shield)) != 0;
            });
        s_shield = std::any_of(shields.Entries.begin(), shields.Entries.end(), [](const Inventory::Entry& acEntry) { return acEntry.IsWorn(); });
    }
    return s_shield;
}

// ---------------------------------------------------------------------------------------------------------------
// The blade stop: the player's blade cannot pass through the other player's.
//
// Both swords are keyframed to hands, so Havok sees them touch (the clash) but neither can push the other.
// At the frame end, once every copy is posed, each drawn blade is a segment (Blade).
// When the player's blade crosses one of his, the drawn weapon is turned about the grip to rest on his blade on the side it came from.
// It lets go when the hand comes back, when the touch slides off either blade's end or reaches the hand, or past a 60 degree turn.
// Only world transforms are written, which the game redraws from the hand every frame; the controller and hand are untouched.
// The turned grip is also sent (DrawnGripRotation), so the other player sees the blade rest on his too.
// A hit from a stopped blade is dropped (IsBladeStoppedAt), since the blade he sees never reached him.
constexpr float kBladeMaxTurnDegrees = 60.f;
constexpr float kBladeGuard = 8.f; // units from the grip: nearer than that, his blade is at the player's hand
constexpr float kBladeRest = 1.5f; // units ours is held off his blade's line, about half of two blades' thickness
constexpr float kBladeSlack = 2.f; // units past the end of either blade a touch still counts

// Whether our blade, turned into the plane of his (SideOf's normal and side), touches his within the length of both.
// Returns null when it does, otherwise the reason; aT and aV are the distances along ours and his.
// Meeting and holding share this rule, so a blade is never caught under one rule and let go under the other.
const char* WhyNotTouching(const Blade& acOurs, const Blade& acHis, const float aSideNow, const glm::vec3& acNormal, float& aT, float& aV) noexcept
{
    if (!ClosestPointsOnLines(acOurs.Grip, glm::normalize(acOurs.Axis - aSideNow * acNormal), acHis.Grip, acHis.Axis, aT, aV))
        return "the blades lie along each other";
    if (aT < kBladeGuard)
        return "his blade is at the hand";
    if (aT > acOurs.Length + kBladeSlack)
        return "his blade is beyond the end of ours";
    if (aV < -kBladeSlack || aV > acHis.Length + kBladeSlack)
        return "ours is beyond the end of his";
    return nullptr;
}

/**
 * The blades of a copy's two weapons, by slot: each as long as its weapon's form says, along the node that draws it.
 * A weapon whose form has no box is measured from its node's bound, as is what is no weapon (a torch).
 *
 * @param apActor The copy, whose equipped weapons say how long they are.
 * @param acRig Its rig.
 * @return The extents; one with no node for a slot without a blade.
 */
std::array<BladeExtent, 2> MeasureCopyBlades(const Actor* apActor, const Rig& acRig) noexcept
{
    std::array<BladeExtent, 2> extents{};
    for (size_t side = 0; side < 2; ++side)
    {
        void* pAttach = acRig.Attach[side].pNode;
        void* pWeapon = pAttach ? HeldWeaponNode(pAttach) : nullptr;
        if (!pWeapon)
            continue;
        const TESForm* pForm = apActor->GetEquippedWeapon(static_cast<uint32_t>(side));
        if (pForm && pForm->formType == FormType::Weapon)
        {
            const auto* pBox = static_cast<const TESBoundObject*>(pForm);
            const auto cCorner = [](const TESBoundObject::Bound& acBound) {
                return BladeLength::Corner{static_cast<int16_t>(acBound.x), static_cast<int16_t>(acBound.y), static_cast<int16_t>(acBound.z)};
            };
            if (BladeLength::HasBox(cCorner(pBox->upper), cCorner(pBox->lower)))
            {
                if (const auto cLength = BladeLength::Of(cCorner(pBox->upper), cCorner(pBox->lower)))
                    extents[side] = BladeExtent{pWeapon, *cLength, 0.f, 0.f, 1.f};
                continue;
            }
        }
        MeasureBlade(pWeapon, extents[side]);
    }
    return extents;
}

void RecordCopyBlades(const uint32_t aFormId, Actor* apActor, const std::array<BladeExtent, 2>& acExtents) noexcept
{
    // Drawn, asked to sheathe or sheathing, as for its weapon bodies (UpdateWeaponBodies).
    if (!apActor->actorState.IsWeaponInHand())
        return;
    for (uint32_t side = 0; side < 2; ++side)
    {
        if (!acExtents[side].pNode)
            continue;
        const CopyBlade blade{(static_cast<uint64_t>(aFormId) << 1) | side, BladeAt(acExtents[side])};
        if (!IsFiniteVector(blade.Segment.Grip) || !IsFiniteVector(blade.Segment.Axis))
            continue;
        s_copyBlades.push_back(blade);
    }
}

struct LocalStop
{
    // The first-person attach node (WEAPON, SHIELD), searched twice a second as CaptureWeapons does.
    void* pAttach = nullptr;
    void* pAttachVTable = nullptr;
    std::chrono::steady_clock::time_point SearchAt{};
    BladeExtent Extent{}; // measured on frames it was not turned
    // Which side of each copy blade ours was on at the last frame end, while free, to see it cross one.
    // Two lists reused frame after frame, so the frame end allocates nothing once warm.
    std::vector<std::pair<uint64_t, float>> LastSide;
    std::vector<std::pair<uint64_t, float>> Sides;
    // The blade it rests on (0: free), the side of it ours is held on (SideOf's sign), and what to say on letting go.
    uint64_t Key = 0;
    float HeldSide = 0.f;
    std::chrono::steady_clock::time_point Since{};
    float WorstDegrees = 0.f;
    uint32_t Frames = 0;
    uint32_t NotDrawnAnew = 0;
    // This frame end's turn, and the weapon node's rotation as written, to tell whether the game drew it anew since.
    bool Turned = false;
    NiMatrix3 WrittenRoot{};
};
std::array<LocalStop, 2> s_localStops{};

// What other threads read: the grip as sent (CaptureWeapons, in the game's update) and the hit check (in the game's damage code).
struct SharedStop
{
    bool Turned = false;
    glm::mat3 Turn{1.f};
    NiMatrix3 WrittenAttach{};
    Blade Real{}; // the blade where the hand holds it, not where it is drawn
    uint32_t On = 0;
    std::chrono::steady_clock::time_point DropHitsUntil{};
    Blade InHand{}; // the drawn blade as last measured, for the bodies it pushes (NearestBladeToBody); length 0 while that hand holds none
};
std::mutex s_sharedStopsLock;
std::array<SharedStop, 2> s_sharedStops{};

/**
 * Find the weapon drawn in one of the local player's hands, as the player sees it: the node under the first-person attach node.
 * It is read from the attach node's children every frame, so a weapon swapped between two searches is never a stale pointer.
 * The attach node itself is searched for again every half second, or at once when its class table changed.
 *
 * @param apPlayer The local player.
 * @param aStop That hand's blade stop, which keeps the attach node and when to search again.
 * @param aSide 0 for the left hand, 1 for the right.
 * @param aNow The time now.
 * @return The weapon's node, or null when the hand holds none.
 */
void* LocalWeaponNode(PlayerCharacter* apPlayer, LocalStop& aStop, const size_t aSide, const std::chrono::steady_clock::time_point aNow) noexcept
{
    const bool cLost = aStop.pAttach && !HasSameVTable(aStop.pAttach, aStop.pAttachVTable);
    if (aNow >= aStop.SearchAt || cLost)
    {
        aStop.SearchAt = aNow + std::chrono::milliseconds(500);
        aStop.pAttach = nullptr;
        aStop.pAttachVTable = nullptr;
        if (void* pHand = FirstPersonHand(apPlayer, aSide))
        {
            void* pForearm = At<void*>(pHand, kParentOffset);
            void* pAttach = FindShallowest(pForearm ? pForearm : pHand, kAttachNames[SlotHeldBy(aSide, IsLocalLeftHanded())]);
            if (pAttach && AsNode(pAttach))
            {
                aStop.pAttach = pAttach;
                aStop.pAttachVTable = *static_cast<void**>(pAttach);
            }
        }
    }
    if (!aStop.pAttach)
        return nullptr;
    // Not ForEachChild: only the first eight slots are looked at.
    const ChildSlots cChildren = ChildSlotsOf(aStop.pAttach);
    for (uint16_t i = 0; cChildren.pSlots && i < cChildren.Count && i < 8; ++i)
        if (cChildren.pSlots[i])
            return cChildren.pSlots[i];
    return nullptr;
}

const CopyBlade* FindCopyBlade(const uint64_t aKey) noexcept
{
    for (const CopyBlade& blade : s_copyBlades)
        if (blade.Key == aKey)
            return &blade;
    return nullptr;
}

void ReleaseBladeStop(const size_t aSide, LocalStop& aStop, const char* acpWhy, const std::chrono::steady_clock::time_point aNow) noexcept
{
    if (aStop.Key)
        spdlog::info("BladeStop: our {} blade let go of {:X}'s {} blade after {} ms: {}; it was held up to {:.0f} degrees from where the hand had it, over {} frame ends ({} "
                     "of them not drawn anew by the game)",
                     aSide ? "right" : "left", static_cast<uint32_t>(aStop.Key >> 1), aStop.Key & 1 ? "right" : "left",
                     std::chrono::duration_cast<std::chrono::milliseconds>(aNow - aStop.Since).count(), acpWhy, aStop.WorstDegrees, aStop.Frames, aStop.NotDrawnAnew);
    aStop.Key = 0;
    aStop.Turned = false;
    aStop.LastSide.clear();
}

// Turns the attach node and everything below it about the grip, only while a blade rests on another.
// The nodes are walked from the attach node each time; no node list is kept between frames.
void TurnDrawnWeapon(void* apAttach, const glm::vec3& acPivot, const glm::mat3& acTurn) noexcept
{
    static std::vector<void*> s_nodes;
    s_nodes.clear();
    s_nodes.push_back(apAttach);
    CollectNodeDescendants(apAttach, s_nodes);
    for (void* pNode : s_nodes)
    {
        NiTransform& world = At<NiTransform>(pNode, kWorldOffset);
        world.rotate = FromGlm(acTurn * ToGlm(world.rotate));
        world.translate = FromGlm(acPivot + acTurn * (ToGlm(world.translate) - acPivot));
    }
}

void StopLocalBlades(const std::chrono::steady_clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cDrawn = pPlayer && pPlayer->actorState.IsWeaponInHand() && !pPlayer->actorState.IsDeadOrDying();

    std::array<SharedStop, 2> shared{};
    for (size_t side = 0; side < 2; ++side)
    {
        LocalStop& stop = s_localStops[side];
        void* pNode = cDrawn ? LocalWeaponNode(pPlayer, stop, side, aNow) : nullptr;
        if (!pNode || !LocalWeaponInHand(pPlayer, side))
        {
            ReleaseBladeStop(side, stop, "nothing is drawn in that hand", aNow);
            continue;
        }

        // The game has not redrawn it since our last turn (it still has the rotation we wrote), so that turn still holds.
        // Nothing is weighed until the game draws it from the hand again.
        const NiTransform& world = At<NiTransform>(pNode, kWorldOffset);
        if (stop.Turned && std::memcmp(&world.rotate, &stop.WrittenRoot, sizeof(NiMatrix3)) == 0)
        {
            ++stop.NotDrawnAnew;
            std::lock_guard lock(s_sharedStopsLock);
            shared[side] = s_sharedStops[side];
            continue;
        }
        stop.Turned = false;

        // Measured where nothing of ours has turned it: the game's transform and its bound agree.
        if (!stop.Key || stop.Extent.pNode != pNode)
        {
            if (!MeasureBlade(pNode, stop.Extent))
            {
                ReleaseBladeStop(side, stop, "the weapon has no blade to measure", aNow);
                stop.Extent = BladeExtent{};
                continue;
            }
        }
        const Blade ours = BladeAt(stop.Extent);
        if (!IsFiniteVector(ours.Grip) || !IsFiniteVector(ours.Axis))
        {
            ReleaseBladeStop(side, stop, "the weapon's transform is not usable", aNow);
            continue;
        }
        shared[side].InHand = ours;

        // Free: did it pass through one of his blades since the last frame end, within the length of both?
        if (!stop.Key)
        {
            stop.Sides.clear();
            for (const CopyBlade& his : s_copyBlades)
            {
                if (glm::distance(his.Segment.Grip, ours.Grip) > ours.Length + his.Segment.Length + 20.f)
                    continue;
                glm::vec3 normal{};
                const float sideNow = SideOf(ours, his.Segment, normal);
                const float sign = sideNow > 0.f ? 1.f : sideNow < 0.f ? -1.f : 0.f;
                stop.Sides.emplace_back(his.Key, sign);
                const auto before = std::find_if(stop.LastSide.begin(), stop.LastSide.end(), [&his](const auto& acEntry) { return acEntry.first == his.Key; });
                if (stop.Key || sign == 0.f || before == stop.LastSide.end() || before->second == 0.f || before->second == sign)
                    continue;
                float t = 0.f, v = 0.f;
                if (const char* pNotHeld = WhyNotTouching(ours, his.Segment, sideNow, normal, t, v))
                {
                    // Crossings that are not held are logged at most four times a second, with the geometry of both blades.
                    static std::chrono::steady_clock::time_point s_nextNotHeld{};
                    if (aNow >= s_nextNotHeld)
                    {
                        s_nextNotHeld = aNow + std::chrono::milliseconds(250);
                        spdlog::info("BladeStop: our {} blade crossed the line of {:X}'s {} blade, not held: {} ({:.0f} along ours of {:.0f}, {:.0f} along his of {:.0f}; ours "
                                     "from ({:.0f}) along ({:.2f}), his from ({:.0f}) along ({:.2f}))",
                                     side ? "right" : "left", static_cast<uint32_t>(his.Key >> 1), his.Key & 1 ? "right" : "left", pNotHeld, t, ours.Length, v,
                                     his.Segment.Length, ours.Grip, ours.Axis, his.Segment.Grip, his.Segment.Axis);
                    }
                    continue;
                }
                stop.Key = his.Key;
                stop.HeldSide = before->second;
                stop.Since = aNow;
                stop.WorstDegrees = 0.f;
                stop.Frames = 0;
                stop.NotDrawnAnew = 0;
                const glm::vec3 at = his.Segment.Grip + his.Segment.Axis * v;
                spdlog::info("BladeStop: our {} blade met {:X}'s {} blade at ({:.0f}), {:.0f} units from our grip and {:.0f} from his; held on this side of it",
                             side ? "right" : "left", static_cast<uint32_t>(his.Key >> 1), his.Key & 1 ? "right" : "left", at, t, v);
            }
            stop.LastSide.swap(stop.Sides);
        }

        // Held: turned about the grip into the plane of his blade, resting on it on the side it came from.
        if (stop.Key)
        {
            const char* pWhy = nullptr;
            glm::mat3 turn{1.f};
            float degrees = 0.f;
            const CopyBlade* pHis = FindCopyBlade(stop.Key);
            glm::vec3 normal{};
            const float sideNow = pHis ? SideOf(ours, pHis->Segment, normal) : 0.f;
            float t = 0.f, v = 0.f;
            if (!pHis)
                pWhy = "his blade is no longer drawn here";
            else if (sideNow == 0.f)
                pWhy = "the hand is on his blade's line";
            else if (sideNow * stop.HeldSide > 0.f)
                pWhy = "the hand came back";
            else if ((pWhy = WhyNotTouching(ours, pHis->Segment, sideNow, normal, t, v)) == nullptr)
            {
                const glm::vec3 held = glm::normalize(glm::normalize(ours.Axis - sideNow * normal) + stop.HeldSide * (kBladeRest / t) * normal);
                turn = RotationBetween(ours.Axis, held);
                degrees = DegreesOf(turn);
                if (!(degrees <= kBladeMaxTurnDegrees))
                    pWhy = "the hand pushed it past (more than 60 degrees)";
            }
            if (pWhy)
            {
                ReleaseBladeStop(side, stop, pWhy, aNow);
                continue;
            }

            TurnDrawnWeapon(stop.pAttach, ours.Grip, turn);
            stop.Turned = true;
            stop.WrittenRoot = world.rotate;
            stop.WorstDegrees = std::max(stop.WorstDegrees, degrees);
            ++stop.Frames;
            shared[side].Turned = true;
            shared[side].Turn = turn;
            shared[side].WrittenAttach = At<NiTransform>(stop.pAttach, kWorldOffset).rotate;
            shared[side].Real = ours;
            shared[side].On = static_cast<uint32_t>(stop.Key >> 1);
            shared[side].DropHitsUntil = aNow + std::chrono::milliseconds(300);
        }
    }

    std::lock_guard lock(s_sharedStopsLock);
    for (size_t side = 0; side < 2; ++side)
    {
        // A hit along a blade that has just been let go still counts as stopped for its last 300 ms.
        const auto cKeepHits = s_sharedStops[side].DropHitsUntil;
        const uint32_t cKeepOn = s_sharedStops[side].On;
        const Blade cKeepReal = s_sharedStops[side].Real;
        s_sharedStops[side] = shared[side];
        if (!shared[side].Turned && aNow < cKeepHits)
        {
            s_sharedStops[side].DropHitsUntil = cKeepHits;
            s_sharedStops[side].On = cKeepOn;
            s_sharedStops[side].Real = cKeepReal;
        }
    }
}

// The grip as drawn, from the first-person attach node's rotation read in the game's update.
// The blade stop's last turn is applied, unless the node still holds that turn (the game has not redrawn it).
glm::mat3 DrawnGripRotation(const size_t aSide, const NiMatrix3& acRead) noexcept
{
    std::lock_guard lock(s_sharedStopsLock);
    const SharedStop& stop = s_sharedStops[aSide];
    if (!stop.Turned || std::memcmp(&acRead, &stop.WrittenAttach, sizeof(NiMatrix3)) == 0)
        return ToGlm(acRead);
    return stop.Turn * ToGlm(acRead);
}

bool IsBladeStoppedAt(const uint32_t aCopyFormId, const glm::vec3& acPoint) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    // No point to go by (none written, or not a number): any blade resting on his counts.
    const bool cNoPoint = !IsFiniteVector(acPoint) || glm::dot(acPoint, acPoint) < 1.f;
    std::lock_guard lock(s_sharedStopsLock);
    for (const SharedStop& stop : s_sharedStops)
        if (stop.On == aCopyFormId && cNow < stop.DropHitsUntil && (cNoPoint || DistanceToBlade(acPoint, stop.Real) <= 20.f))
            return true;
    return false;
}

/**
 * Read the local player's drawn blades as the last frame end measured them (StopLocalBlades).
 *
 * @return The left hand's blade, then the right's; one of length 0 where that hand draws none.
 */
std::array<Blade, 2> LocalDrawnBlades() noexcept
{
    std::lock_guard lock(s_sharedStopsLock);
    return {s_sharedStops[0].InHand, s_sharedStops[1].InHand};
}

/**
 * Measure how close the local player's drawn blades come to any node of a body, as NearestHandToBody does for the hands.
 *
 * @param apBodyRoot The body's 3D root.
 * @param acBlades The blades (LocalDrawnBlades); one of length 0 is left out.
 * @return The distance in units; very large when no blade is drawn.
 */
float NearestBladeToBody(void* apBodyRoot, const std::array<Blade, 2>& acBlades) noexcept
{
    float nearest = 1e9f;
    if (!apBodyRoot || (acBlades[0].Length <= 0.f && acBlades[1].Length <= 0.f))
        return nearest;
    VisitTree(apBodyRoot, 1024, [&](void*, void* pNode) {
        if (!pNode)
            return;
        const glm::vec3 cAt = ToGlm(At<NiTransform>(pNode, kWorldOffset).translate);
        for (const Blade& blade : acBlades)
            if (blade.Length > 0.f)
                nearest = std::min(nearest, DistanceToBlade(cAt, blade));
    });
    return nearest;
}

// How far a body's nodes reach from its root, for IsBladeWithinBodyReach.
struct BodyReach
{
    float Units = 0.f;
    std::chrono::steady_clock::time_point MeasuredAt{};
};

/**
 * Tell whether one of the local player's drawn blades comes within a body's reach of its root, the quick test before NearestBladeToBody walks its nodes.
 * The reach, from the root to its farthest node, is measured again at most once a second.
 *
 * @param apBodyRoot The body's 3D root.
 * @param acBlades The blades (LocalDrawnBlades); one of length 0 is left out.
 * @param aReach The body's reach as last measured; measured again here when a second old.
 * @param aNow The time now.
 * @return True when a blade comes that near.
 */
bool IsBladeWithinBodyReach(void* apBodyRoot, const std::array<Blade, 2>& acBlades, BodyReach& aReach, const std::chrono::steady_clock::time_point aNow) noexcept
{
    if (!apBodyRoot || (acBlades[0].Length <= 0.f && acBlades[1].Length <= 0.f))
        return false;

    const glm::vec3 cRoot = ToGlm(At<NiTransform>(apBodyRoot, kWorldOffset).translate);
    if (aNow - aReach.MeasuredAt >= std::chrono::seconds(1))
    {
        aReach.Units = 0.f;
        VisitTree(apBodyRoot, 1024, [&](void*, void* pNode) {
            if (pNode)
                aReach.Units = std::max(aReach.Units, glm::distance(cRoot, ToGlm(At<NiTransform>(pNode, kWorldOffset).translate)));
        });
        aReach.MeasuredAt = aNow;
    }

    // Limbs swing out between two measurements; the margin keeps a touch there from being missed.
    constexpr float cMargin = 50.f;
    return std::any_of(acBlades.begin(), acBlades.end(), [&](const Blade& acBlade) {
        return acBlade.Length > 0.f && DistanceToBlade(cRoot, acBlade) <= aReach.Units + cMargin + BodyClaimRule::kBladeReach;
    });
}

bool TakeClash(Clash& aOut) noexcept
{
    PendingClash pending{};
    {
        std::lock_guard lock(s_clashesLock);
        if (s_clashes.empty())
            return false;
        pending = s_clashes.front();
        s_clashes.erase(s_clashes.begin());
    }
    aOut.FormId = pending.FormId;
    aOut.Side = pending.Side;
    aOut.Point = pending.Point;
    aOut.Speed = pending.Speed;
    aOut.Start = pending.Start;
    aOut.Heard = false;

    // Which local hand it was: the one nearer the HIGGS body (the hand, or what the hand holds).
    // Every HIGGS body belongs to one of the two hands, so there is no distance limit: a fast hand can leave its body 40+ units away.
    aOut.OwnSide = NearerLocalHand(pending.Hand, aOut.HandDistance);
    // Only a weapon or a shield parries: a hand is a body part, so his blade on an empty hand is a hit.
    // Something held up with HIGGS's grab counts as held.
    aOut.Parries = pending.Held || HandParries(aOut.OwnSide);
    if (!pending.Start || !aOut.Parries)
        return true;
    PulseClashHaptics(aOut.OwnSide);
    aOut.Heard = PlayClashSound(aOut.Point);
    PlayClashSparks(aOut.Point);
    return true;
}

void PulseClashHaptics(const uint8_t aSide) noexcept
{
    if (aSide < 2)
        VRHaptics::Pulse(aSide == 1, 3999);
}

/**
 * Forget what PlaceCorpse, its land asks, the fall stop and the owner's posing knew of a copy, so a new copy under the same id starts afresh.
 *
 * @param aFormId The copy.
 */
void ForgetCorpse(const uint32_t aFormId) noexcept
{
    s_placedCorpses.erase(aFormId);
    {
        std::scoped_lock lock(s_landAsksLock);
        s_landAsks.erase(aFormId);
    }
    FallStop::Forget(aFormId);
    std::scoped_lock lock(s_bodyPosedLock);
    s_bodyPosedByOwnerAt.erase(aFormId);
}

/**
 * Move a dead body whose owner has it elsewhere to where the owner has it, by moving its ragdoll, which it is drawn from.
 * A living NPC knocked down here is moved only right after its owner carried it.
 * Every rigid body moves by the same offset, when it lies more than 64 units away across the ground, or more than 256 below (at most twice a second).
 * One that lay that deep is put back up once only, until its owner has it somewhere else.
 * A copy made here whose ragdoll lies deep under the ground and still drops is not moved but switched off (FallStop).
 *
 * @param apActor The body's copy.
 * @param acWanted Where its owner has it.
 * @return False when nothing was moved.
 */
bool PlaceCorpse(Actor* apActor, const glm::vec3& acWanted) noexcept
{
    // A corpse is drawn from its ragdoll, and moving the reference (ForcePosition, MoveTo, SetPosition) leaves the ragdoll behind.
    // So each of the ragdoll's rigid bodies is moved by the same offset, as PLANCK warps a ragdoll.
    // PLANCK's main.cpp does it with `rb->getRigidMotion()->setTransform` and `updateMovedBodyInfo`, velocities zeroed.
    // Covered by `live-corpse-place` and `live-corpse-fallen`.
    if (!apActor)
        return false;
    const auto cNow = std::chrono::steady_clock::now();

    // Not while its owner is moving it: its bones arrive (ApplyRemotePoses) and place it, and moving the ragdoll too would fight them.
    // The ragdoll stays behind meanwhile, so the moment the bones stop it is put where the owner left the body, or it would flash back.
    const auto cPosedAt = BodyPosedAt(apActor->formID);
    if (cPosedAt)
    {
        std::shared_lock lock(s_posesLock);
        if (s_poses.find(apActor->formID) != s_poses.end())
            return false;
    }

    // A living NPC knocked down here lies where this game's own fall put it (live-copy-knockdown), unless its owner just carried it elsewhere.
    if (!apActor->actorState.IsDead() && !(cPosedAt && cNow - *cPosedAt < std::chrono::seconds(10)))
        return false;

    auto& placed = s_placedCorpses[apActor->formID];
    // A drag that just ended starts over: the moves before it say nothing about this one.
    if (cPosedAt && *cPosedAt != placed.PosedAt)
    {
        placed.PosedAt = *cPosedAt;
        placed.MovedAt = {};
        placed.Streak = 0;
    }
    if (cNow < placed.NextAt)
        return false;
    placed.NextAt = cNow + std::chrono::milliseconds(500);

    HavokCalls::TSetPositionAndRotation* pSetPositionAndRotation = HavokCalls::SetPositionAndRotation();
    HavokCalls::TActivate* pActivate = HavokCalls::Activate();
    const float cScale = HavokCalls::WorldScale();
    void* pRoot = apActor->GetNiNode();
    if (!(cScale > 0.f) || !pRoot || !pSetPositionAndRotation)
        return false;

    // The ragdoll's bodies: a live tree, so only null checks, no IsReadable (it costs milliseconds per call here).
    // Only dynamic bodies in a world count; the first found from the root is the ragdoll's root (pelvis or centre of mass).
    TiltedPhoques::Vector<uint8_t*> bodies;
    void* pHkpWorld = nullptr;
    VisitTree(pRoot, 512, [&](void* pObject) {
        uint8_t* pBody = HavokBodyOfLive(pObject);
        if (!pBody)
            return;
        const uint8_t motionType = pBody[kMotionTypeOffset];
        void* pWorld = At<void*>(pBody, kHkWorldOffset);
        if (pWorld && ((motionType >= 1 && motionType <= 3) || motionType == 6) && (!pHkpWorld || pWorld == pHkpWorld) && bodies.size() < 64)
        {
            pHkpWorld = pWorld;
            bodies.push_back(pBody);
        }
    });
    if (bodies.empty())
        return false;

    const float* pRootAt = reinterpret_cast<const float*>(bodies[0] + kBodyTranslationOffset);
    const glm::vec3 cRagdollRoot = glm::vec3{pRootAt[0], pRootAt[1], pRootAt[2]} / cScale;
    // A ragdoll that fell through the ground stays over its owner's corpse as it falls, so depth counts too.
    // The owner sends its body's 3D root, a few tens of units from its ragdoll's root, so a settled body is never that deep.
    constexpr float cFallenDepth = 256.f;
    const float cDepth = acWanted.z - cRagdollRoot.z;
    const bool cFallen = cDepth > cFallenDepth;
    const float cApart = cFallen ? glm::distance(acWanted, cRagdollRoot) : glm::length(glm::vec2{acWanted.x - cRagdollRoot.x, acWanted.y - cRagdollRoot.y});

    // TEMPORARY: a copy's ragdoll found under the ground, with how far under it was when first measured, to tell a fall at death from a later one.
    if (placed.FirstSeenAt == std::chrono::steady_clock::time_point{})
    {
        placed.FirstSeenAt = cNow;
        placed.FirstDepth = cDepth;
    }
    if (cFallen && !placed.SaidFallen)
    {
        placed.SaidFallen = true;
        spdlog::info("CorpseFall: {:X}'s ragdoll lies {:.0f} units below where its owner's corpse is, {:.1f} s after it was first measured here, when it lay {:.0f} units below "
                     "(negative is above); {:.0f} units off across the ground; its cell {:X}, attached {}",
                     apActor->formID, cDepth, std::chrono::duration<float>(cNow - placed.FirstSeenAt).count(), placed.FirstDepth,
                     glm::length(glm::vec2{acWanted.x - cRagdollRoot.x, acWanted.y - cRagdollRoot.y}), apActor->parentCell ? apActor->parentCell->formID : 0,
                     apActor->parentCell && apActor->parentCell->IsAttached());
    }

    // A guard, not a fix: a copy made here whose ragdoll lies deep under the ground and still drops has nothing under it, and is switched off (FallStop).
    // Removed then, it is asked for again when this game announces its cell, and the copy made then starts afresh.
    if (CopyRegistry::IsOwnCopy(apActor->formID) && FallStop::NoteLookAndCheckFall(apActor->formID, cDepth, cRagdollRoot.z))
    {
        FrameStartSwitchOff::Queue(apActor);
        return false;
    }

    if (placed.SayAfter && cNow - placed.MovedAt >= std::chrono::seconds(1))
    {
        placed.SayAfter = false;
        spdlog::info("CorpseDiag: {:X}'s ragdoll now lies {:.0f} units from where its owner's corpse is", apActor->formID, cApart);
    }

    // The same 64 units as the reference: a settled ragdoll is not pulled around every frame.
    if (cApart <= 64.f)
        return false;
    if (IsWantedUnderGround(apActor, placed, acWanted, cRagdollRoot))
        return false;

    // The owner's corpse is somewhere else now: a new place, new tries.
    if (glm::distance(placed.WantedAt, acWanted) > 64.f)
    {
        placed.WantedAt = acWanted;
        placed.ApartBeforeMove = -1.f;
        placed.Fruitless = 0;
        placed.LiftedUp = false;
        placed.SaidInView = false;
    }
    // A body that falls again after it was put back has no ground here, and putting it back over and over makes it flicker.
    if (cFallen && placed.LiftedUp)
        return false;
    // A player would see the move as a jump, so it waits until they see neither end of it.
    // Not a body whose owner's bones just stopped: the player sees it where its owner left it, and its ragdoll must be there too.
    const bool cJustPosed = cPosedAt && cNow - *cPosedAt < std::chrono::seconds(10);
    if (!cJustPosed && VRControllers::HeadsetTransform() && (IsInView(cRagdollRoot) || IsInView(acWanted)))
    {
        if (!placed.SaidInView)
            spdlog::info("CorpseDiag: {:X}'s ragdoll lies {:.0f} units from where its owner's corpse is, in the player's view; it waits until the player looks away",
                         apActor->formID, cApart);
        placed.SaidInView = true;
        return false;
    }
    // Each move is a jump on screen, so a body that keeps moving is not pulled after it twice a second.
    // Moves in a row wait 1, 2, 4, 8, then 16 s, and 30 s without one start over.
    if (cNow - placed.MovedAt >= std::chrono::seconds(30))
        placed.Streak = 0;
    else if (cNow - placed.MovedAt < std::chrono::seconds(1ll << std::min(placed.Streak - 1, 4u)))
        return false;
    // A move that did not bring it nearer means the body settles back as far off, and repeating it makes the corpse jump.
    // After two such moves it is left where it lies until the owner's corpse moves.
    if (placed.ApartBeforeMove >= 0.f && cApart >= placed.ApartBeforeMove - 16.f && ++placed.Fruitless >= 2)
    {
        if (placed.Fruitless == 2)
            spdlog::info("CorpseDiag: {:X}'s ragdoll still lies {:.0f} units from where its owner's corpse is after its moves; left there until that moves",
                         apActor->formID, cApart);
        return false;
    }

    // Its root put just above where the owner has the body (a reference stands on the ground), to settle from there.
    constexpr float cLift = 20.f;
    const glm::vec3 cOffset{acWanted.x - cRagdollRoot.x, acWanted.y - cRagdollRoot.y, acWanted.z + cLift - cRagdollRoot.z};
    const glm::vec3 cHavokOffset = cOffset * cScale;

    WorldWriteLock lock(BhkWorldOf(pHkpWorld));
    if (!lock.Held())
        return false;
    uint32_t moved = 0;
    for (uint8_t* pBody : bodies)
    {
        // Still in that world now that it is locked.
        if (At<void*>(pBody, kHkWorldOffset) != pHkpWorld)
            continue;
        const float* pAt = reinterpret_cast<const float*>(pBody + kBodyTranslationOffset);
        // Havok reads them as vectors with aligned loads (movaps), so both arrays are 16-byte aligned.
        alignas(16) const float position[4] = {pAt[0] + cHavokOffset.x, pAt[1] + cHavokOffset.y, pAt[2] + cHavokOffset.z, 0.f};
        alignas(16) float rotation[4];
        std::memcpy(rotation, pBody + kBodyQuaternionOffset, sizeof(rotation));
        pSetPositionAndRotation(pBody, position, rotation);
        std::memset(pBody + kAngularVelocityOffset - 0x10, 0, 16); // linear velocity
        std::memset(pBody + kAngularVelocityOffset, 0, 16);
        if (pActivate)
            pActivate(pBody);
        ++moved;
    }
    placed.ApartBeforeMove = cApart;
    placed.MovedAt = cNow;
    placed.SayAfter = true;
    ++placed.Streak;
    placed.LiftedUp = placed.LiftedUp || (cFallen && moved > 0);
    spdlog::info("CorpseDiag: {:X}'s ragdoll lay {:.0f} units from where its owner's corpse is; moved there ({} bodies); "
                 "from ({:.0f}) to ({:.0f}); its cell {:X}, attached {}",
                 apActor->formID, cApart, moved, cRagdollRoot, acWanted,
                 apActor->parentCell ? apActor->parentCell->formID : 0, apActor->parentCell && apActor->parentCell->IsAttached());
    return moved > 0;
}

/**
 * List the names of the nodes in an actor's 3D whose name contains a part, in any case, for checks that cannot look at the screen (the rig).
 *
 * @param apActor The actor.
 * @param acpPart The part of the name to look for.
 * @param aMax The most names listed.
 * @param aCount Receives how many nodes have such a name in all.
 * @return The names, comma separated; empty when there is none.
 */
std::string NodesNamedLike(Actor* apActor, const char* acpPart, size_t aMax, size_t& aCount) noexcept
{
    aCount = 0;
    std::string out;
    void* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot || !acpPart)
        return out;
    std::string part(acpPart);
    std::transform(part.begin(), part.end(), part.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    VisitTree(pRoot, 4096, [&](void* pObject) {
        const char* pName = GetName(pObject);
        if (!pName)
            return;
        std::string name(pName);
        std::string lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.find(part) != std::string::npos)
        {
            if (aCount < aMax)
                out += (out.empty() ? "" : ", ") + name;
            ++aCount;
        }
    });
    return out;
}

// The VR nodes (bow aim, arrow snap and hold) hang below PlayerWorldNode, found up from the headset node.
void* LocalWorldNode(PlayerCharacter* apPlayer) noexcept
{
    if (!apPlayer || !VRControllers::HeadsetTransform())
        return nullptr;
    void* pNode = At<void*>(apPlayer, kHmdNodeOffset);
    for (int depth = 0; pNode && depth < 16; ++depth, pNode = At<void*>(pNode, kParentOffset))
        if (const char* pName = GetName(pNode); pName && std::strcmp(pName, "PlayerWorldNode") == 0)
            return pNode;
    return nullptr;
}

/**
 * Log the local player's nodes named like an arrow (VR, first and third person) when their names, parents or hidden flags change.
 * Measurement only: where the game keeps the arrow taken from the quiver and the one on the string.
 * It walks the nodes at most every 200 ms.
 *
 * @param apPlayer The local player.
 * @param aAttackState The player's attack state, written in the line.
 */
void LogLocalArrowNodes(PlayerCharacter* apPlayer, uint32_t aAttackState) noexcept
{
#ifdef SKYRIMVR
    constexpr uint32_t cFlagsOffset = 0x10C; // NiAVObject::flags on VR, bit 0 hidden (as SpawnReveal)
    constexpr size_t cMaxNodes = 8192;
    constexpr size_t cMaxListed = 24;

    static std::chrono::steady_clock::time_point s_nextWalk{};
    static std::string s_last;
    const auto now = std::chrono::steady_clock::now();
    if (!apPlayer || now < s_nextWalk)
        return;
    s_nextWalk = now + std::chrono::milliseconds(200);

    void* pWorldNode = LocalWorldNode(apPlayer);

    // The first-person skeleton, from its root bone's parent, in case it does not hang below PlayerWorldNode.
    void* pFirstPerson = nullptr;
    {
        void* pNode = FirstPersonHand(apPlayer, 1);
        for (int depth = 0; pNode && depth < 32 && !pFirstPerson; ++depth, pNode = At<void*>(pNode, kParentOffset))
            if (const char* pName = GetName(pNode); pName && std::strcmp(pName, "NPC Root [Root]") == 0)
                pFirstPerson = At<void*>(pNode, kParentOffset);
    }

    std::array<glm::vec3, 2> hands{};
    std::array<bool, 2> hasHand{};
    for (size_t side = 0; side < 2; ++side)
        if (void* pHand = FirstPersonHand(apPlayer, side))
        {
            hands[side] = ToGlm(At<NiTransform>(pHand, kWorldOffset).translate);
            hasHand[side] = true;
        }

    // What decides a new line: names, parents and hidden flags. Where the nodes are is only reported.
    std::string signature;
    std::string details;
    size_t count = 0;
    // Its own walk, not VisitTree: three roots share one queue, and a node reached from two of them is listed once.
    std::unordered_set<void*> seen;
    std::vector<void*> queue;
    for (void* pRoot : {pWorldNode, pFirstPerson, static_cast<void*>(apPlayer->GetNiNode())})
        if (pRoot)
            queue.push_back(pRoot);
    for (size_t head = 0; head < queue.size() && head < cMaxNodes; ++head)
    {
        void* pObject = queue[head];
        if (!seen.insert(pObject).second)
            continue;
        if (const char* pName = GetName(pObject))
        {
            std::string lower(pName);
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lower.find("arrow") != std::string::npos && ++count <= cMaxListed)
            {
                void* pParent = At<void*>(pObject, kParentOffset);
                const char* pParentName = pParent ? GetName(pParent) : nullptr;
                const bool cHidden = (At<uint32_t>(pObject, cFlagsOffset) & 1u) != 0;
                const NiTransform& world = At<NiTransform>(pObject, kWorldOffset);
                const std::string cEntry = fmt::format("'{}' under '{}'{}{}", pName, pParentName ? pParentName : "none", cHidden ? " hidden" : "", world.scale < 0.01f ? " scale 0" : "");
                signature += cEntry + ";";
                const glm::vec3 cAt = ToGlm(world.translate);
                details += fmt::format("{}[{}, right hand {:.0f}, left hand {:.0f}]", details.empty() ? "" : " ", cEntry, hasHand[1] ? glm::distance(cAt, hands[1]) : -1.f,
                                       hasHand[0] ? glm::distance(cAt, hands[0]) : -1.f);
            }
        }
        if (void* pNode = AsNode(pObject))
            ForEachChild(pNode, [&queue](void* pChild) { queue.push_back(pChild); });
    }

    signature += fmt::format("world node {}, first person {}", pWorldNode != nullptr, pFirstPerson != nullptr);
    if (signature == s_last)
        return;
    s_last = signature;
    spdlog::info("ArrowDiag: local attack state {}, world node {}, first-person skeleton {}, {} node(s) named like an arrow: {}", aAttackState, pWorldNode ? "found" : "missing",
                 pFirstPerson ? "found" : "missing", count, details.empty() ? "none" : details);
#else
    (void)apPlayer;
    (void)aAttackState;
#endif
}

// The heading the last pose capture sent: the body's facing, or the game's heading when the body was not found.
static float s_sentHeading = 0.f;
static bool s_hasSentHeading = false;

// Where a VRIK body faces, from its thighs: at right angles to the line from the left one to the right one.
// Skyrim's heading: 0 faces north (+y) and grows clockwise, towards east (+x).
static bool BodyFacing(void* apLeftThigh, void* apRightThigh, float& aOutHeading) noexcept
{
    if (!apLeftThigh || !apRightThigh)
        return false;
    const glm::vec3 cRight = ToGlm(At<NiTransform>(apRightThigh, kWorldOffset).translate) - ToGlm(At<NiTransform>(apLeftThigh, kWorldOffset).translate);
    if (!std::isfinite(cRight.x) || !std::isfinite(cRight.y) || cRight.x * cRight.x + cRight.y * cRight.y < 1.f)
        return false;
    aOutHeading = std::atan2(-cRight.y, cRight.x);
    return true;
}

void NoteHeading(PlayerCharacter* apPlayer) noexcept
{
#ifdef SKYRIMVR
    constexpr float cDegrees = 180.f / glm::pi<float>();
    constexpr auto cSampleEvery = std::chrono::milliseconds(100);
    constexpr auto cReportEvery = std::chrono::seconds(30);

    struct Totals
    {
        uint32_t Samples = 0;
        float HeadsetGap = 0.f, HeadsetGapMax = 0.f;
        float BodyGap = 0.f, BodyGapMax = 0.f;
        float HeadsetBodyGap = 0.f;
        float Turned = 0.f, TurnedBodyStill = 0.f;
    };
    static Totals s_totals;
    static std::chrono::steady_clock::time_point s_nextSample{}, s_nextReport{};
    static void* s_root = nullptr;
    static std::array<void*, 2> s_thighs{};
    static std::chrono::steady_clock::time_point s_searchAt{};
    static bool s_hasLast = false;
    static float s_lastSent = 0.f, s_lastBody = 0.f;

    const auto cNow = std::chrono::steady_clock::now();
    if (!apPlayer || cNow < s_nextSample)
        return;
    s_nextSample = cNow + cSampleEvery;
    if (s_nextReport == std::chrono::steady_clock::time_point{})
        s_nextReport = cNow + cReportEvery;

    // A difference of two headings, in degrees from -180 to 180.
    const auto gap = [](float aFrom, float aTo)
    {
        float d = std::fmod((aTo - aFrom) * cDegrees, 360.f);
        if (d > 180.f)
            d -= 360.f;
        else if (d < -180.f)
            d += 360.f;
        return d;
    };
    // Skyrim's heading: 0 faces north (+y) and grows clockwise, towards east (+x).
    const auto headingOf = [](const glm::vec3& acForward) { return std::atan2(acForward.x, acForward.y); };

    // The thighs of the body VRIK poses, found once per 3D (and looked for again every five seconds while missing).
    void* pRoot = apPlayer->GetNiNode();
    if (pRoot != s_root || (!s_thighs[0] && cNow >= s_searchAt))
    {
        s_root = pRoot;
        s_thighs = {FindShallowest(pRoot, "NPC L Thigh [LThg]"), FindShallowest(pRoot, "NPC R Thigh [RThg]")};
        s_searchAt = cNow + std::chrono::seconds(5);
        s_hasLast = false;
    }

    glm::vec3 headAt, headForward, headRight;
    if (!s_thighs[0] || !s_thighs[1] || !HeadsetPose(headAt, headForward, headRight))
        return;

    float bodyFacing = 0.f;
    if (!BodyFacing(s_thighs[0], s_thighs[1], bodyFacing))
        return;
    const float cHeadset = headingOf(headForward);
    const float cSent = s_hasSentHeading ? s_sentHeading : apPlayer->rotation.z;

    Totals& t = s_totals;
    ++t.Samples;
    const float cHeadsetGap = std::abs(gap(cSent, cHeadset));
    const float cBodyGap = std::abs(gap(cSent, bodyFacing));
    t.HeadsetGap += cHeadsetGap;
    t.HeadsetGapMax = std::max(t.HeadsetGapMax, cHeadsetGap);
    t.BodyGap += cBodyGap;
    t.BodyGapMax = std::max(t.BodyGapMax, cBodyGap);
    t.HeadsetBodyGap += std::abs(gap(bodyFacing, cHeadset));
    if (s_hasLast)
    {
        // The turns of the sent heading, and the part of them made while the body itself stayed put: those are head turns.
        const float cTurn = std::abs(gap(s_lastSent, cSent));
        t.Turned += cTurn;
        if (std::abs(gap(s_lastBody, bodyFacing)) < 1.f)
            t.TurnedBodyStill += cTurn;
    }
    s_hasLast = true;
    s_lastSent = cSent;
    s_lastBody = bodyFacing;

    if (cNow < s_nextReport)
        return;
    s_nextReport = cNow + cReportEvery;
    const float n = static_cast<float>(t.Samples);
    spdlog::info("HeadingDiag: {} samples in 30 s; sent heading off the headset by {:.0f} deg on average (most {:.0f}), off the body (thighs) by {:.0f} (most {:.0f}); "
                 "headset off the body by {:.0f}; the sent heading turned {:.0f} deg, {:.0f} of it while the body stayed still; now sent {:.0f}, headset {:.0f}, body {:.0f}",
                 t.Samples, t.HeadsetGap / n, t.HeadsetGapMax, t.BodyGap / n, t.BodyGapMax, t.HeadsetBodyGap / n, t.Turned, t.TurnedBodyStill, cSent * cDegrees, cHeadset * cDegrees,
                 bodyFacing * cDegrees);
    s_totals = {};
#else
    (void)apPlayer;
#endif
}

bool IsWeaponTouchAt(const glm::vec3& acPoint) noexcept
{
    const float cScale = HavokCalls::WorldScale();
    if (!(cScale > 0.f))
        return false;
    const glm::vec3 cHavokPoint = acPoint * cScale;
    // PLANCK reads the same contact point, so the two match up to rounding; 3 units of slack.
    const float cTolerance = 3.f * cScale;
    const auto cNow = std::chrono::steady_clock::now();
    std::lock_guard lock(s_contactsLock);
    for (const auto& touch : s_recentTouches)
        if (touch.At.time_since_epoch().count() && cNow - touch.At < std::chrono::milliseconds(500) && glm::distance(touch.Point, cHavokPoint) <= cTolerance)
            return true;
    return false;
}

bool PlayClashSparks(const glm::vec3& acPoint) noexcept
{
    // The game's own sparks for a one-handed blade on metal (Skyrim.esm WPNBlade1HandVsMetaImpact, 0x4BB52), shown for a second.
    using TSpawnParticle = void*(TESObjectCELL* apCell, float aLifetime, const char* apModel, const NiPoint3& acRotation, const NiPoint3& acPosition, float aScale,
                                 uint32_t aFlags, void* apTarget);
    POINTER_SKYRIMSE(TSpawnParticle, s_spawnParticle, 30071, 29218); // BSTempEffectParticle::Spawn (CommonLibVR-NG)
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESObjectCELL* pCell = pPlayer ? pPlayer->GetParentCellEx() : nullptr;
    if (!s_spawnParticle.Get() || !pCell)
        return false;
    NiPoint3 rotation;
    rotation.x = rotation.y = rotation.z = 0.f;
    NiPoint3 position;
    position.x = acPoint.x;
    position.y = acPoint.y;
    position.z = acPoint.z;
    const bool cSpawned = s_spawnParticle.Get()(pCell, 1.f, "Effects\\ImpactEffects\\FXMetalSparkImpactSlice.nif", rotation, position, 1.f, 7, nullptr) != nullptr;
    static std::chrono::steady_clock::time_point s_nextSaid{};
    if (const auto cNow = std::chrono::steady_clock::now(); cNow >= s_nextSaid)
    {
        s_nextSaid = cNow + std::chrono::seconds(5);
        spdlog::info("Clash: sparks at ({:.0f}){}", acPoint, cSpawned ? "" : " not shown (the game made no effect)");
    }
    return cSpawned;
}

bool PlayClashSound(const glm::vec3& acPoint) noexcept
{
    // Skyrim.esm WPNBlockBlade1HandVsOtherSD: the game's own sound for a one-handed blade blocked by a weapon.
    // It is what the sound marker WPNBlockBladeVsOther (0x137D0) plays.
    constexpr uint32_t kBladeBlockSound = 0x3C73C;
    NiPoint3 position;
    position.x = acPoint.x;
    position.y = acPoint.y;
    position.z = acPoint.z;
    return GameSound::Play(kBladeBlockSound, &position);
}

/**
 * Whether a weapon hangs below an attach node, found by the form id its 3D is named with ("Weapon  (00012EB7)").
 *
 * @param apAttach The attach node, or null.
 * @param aFormId The weapon's form id.
 * @return True when one of the node's children carries that form id in its name.
 */
bool AttachHolds(void* apAttach, const uint32_t aFormId) noexcept
{
    void* pNode = apAttach ? AsNode(apAttach) : nullptr;
    if (!pNode)
        return false;
    char id[16];
    std::snprintf(id, sizeof(id), "(%08X)", aFormId);
    return !ForEachChild(pNode, [&id](void* pChild) {
        const char* pName = GetName(pChild);
        return !(pName && std::strstr(pName, id));
    });
}

// The pose's kept fields (weapons, fingers, scale) are sent when they change and again this often.
// Movement and the pose travel unreliable, so a change lost on the way is made good within a quarter second.
// The resend also gives them to a player who arrives later.
constexpr auto kKeptFieldsResend = std::chrono::milliseconds(250);

/**
 * Write where this player's weapons are held into the pose, each hand's relative to its third-person hand the pose is read from (VRPose::HasWeapons).
 * In VR the visible weapon hangs off the first-person hand at the angle VR holds it, not at the body's own attach node.
 * Each hand's attach node is the one of the slot it holds (SlotHeldBy), searched twice a second, as ResolveHolding does, and read in between.
 *
 * @param apPlayer The local player.
 * @param apRoot Its third-person 3D root.
 * @param acNodes Its third-person bones.
 * @param aOutPose The pose being sent; its weapon fields are set when they changed or are due again.
 * @param aNow The time now.
 */
void CaptureWeapons(PlayerCharacter* apPlayer, void* apRoot, const BoneNodes& acNodes, VRPose& aOutPose, const std::chrono::steady_clock::time_point aNow) noexcept
{
    struct Side
    {
        void* pAttach = nullptr; // first person: the one that is seen and swung
        void* pAttachVTable = nullptr;
    };
    static std::array<Side, 2> s_sides{};
    static std::chrono::steady_clock::time_point s_searchAt{};
    static void* s_searchedRoot = nullptr;

    const bool cLeftHanded = IsLocalLeftHanded();
    static bool s_searchedLeftHanded = false;
    if (aNow >= s_searchAt || s_searchedRoot != apRoot || s_searchedLeftHanded != cLeftHanded)
    {
        s_searchAt = aNow + std::chrono::milliseconds(500);
        s_searchedRoot = apRoot;
        s_searchedLeftHanded = cLeftHanded;
        for (size_t side = 0; side < 2; ++side)
        {
            Side& found = s_sides[side];
            found = Side{};
            // Searched from the forearm, not the hand: the shield node hangs off the forearm's twist bone.
            // Left-handed, the game hangs each slot's item off the other hand (SlotHeldBy).
            if (void* pHand = FirstPersonHand(apPlayer, side))
            {
                void* pForearm = At<void*>(pHand, kParentOffset);
                void* pAttach = FindShallowest(pForearm ? pForearm : pHand, kAttachNames[SlotHeldBy(side, cLeftHanded)]);
                if (pAttach && AsNode(pAttach))
                {
                    found.pAttach = pAttach;
                    found.pAttachVTable = *static_cast<void**>(pAttach);
                }
            }
        }
    }

    // The right slot's attach node (WEAPON) is on the left hand when left-handed (SlotHeldBy).
    const Side& rightSlot = s_sides[cLeftHanded ? 0 : 1];
    OwnWeaponWatch::Note(apPlayer, HasSameVTable(rightSlot.pAttach, rightSlot.pAttachVTable) ? rightSlot.pAttach : nullptr, aNow);

    std::array<bool, 2> held{};
    std::array<Quaternion_NetQuantize, 2> rotation{};
    std::array<glm::vec3, 2> offset{};
    for (size_t side = 0; side < 2; ++side)
    {
        const Side& found = s_sides[side];
        void* pHand = acNodes[side == 0 ? VRPose::kLeftHand : VRPose::kRightHand];
        // Nothing hanging off the attach node: nothing held in that hand.
        if (!pHand || !HasSameVTable(found.pAttach, found.pAttachVTable) || (ChildFingerprintOf(found.pAttach) & 0xFFFF) == 0)
            continue;

        const NiTransform& hand = At<NiTransform>(pHand, kWorldOffset);
        const NiTransform& grip = At<NiTransform>(found.pAttach, kWorldOffset);
        // The grip as drawn: a blade held still by the blade stop is sent where it rests, so the other player sees it stopped too.
        const glm::mat3 gripRotation = DrawnGripRotation(side, grip.rotate);
        const glm::mat3 inverseHand = glm::transpose(ToGlm(hand.rotate));
        const glm::vec3 at = inverseHand * (ToGlm(grip.translate) - ToGlm(hand.translate)) / std::max(hand.scale, 0.05f);
        // The first-person hand is the controller; the body's hand is where VRIK got the arm to.
        // More than 40 units apart means the arm did not reach, and the grip means nothing for the copy.
        if (!IsFiniteVector(at) || glm::length(at) > 40.f)
            continue;

        held[side] = true;
        rotation[side] = glm::normalize(glm::quat_cast(inverseHand * gripRotation));
        offset[side] = at;

        // TEMPORARY (GripDiag): the owner's half of the comparison with the copy's line.
        if (GripDiag::Held own; DescribeHeld(found.pAttach, hand, own))
        {
            void* pFirstHand = FirstPersonHand(apPlayer, side);
            const GripDiag::Frame cFirst = pFirstHand ? FrameOf(At<NiTransform>(pFirstHand, kWorldOffset)) : GripDiag::Frame{};
            GripDiag::NoteOwn(side, own, pFirstHand ? &cFirst : nullptr);
        }
    }

    // Sent when the grip changes or every kKeptFieldsResend, like the fingers; the receiver keeps the last.
    static std::array<bool, 2> s_lastHeld{};
    static std::array<Quaternion_NetQuantize, 2> s_lastRotation{};
    static std::array<glm::vec3, 2> s_lastOffset{};
    static bool s_lastLeftHanded = false;
    static std::chrono::steady_clock::time_point s_lastSentAt{};
    bool changed = held != s_lastHeld || cLeftHanded != s_lastLeftHanded;
    for (size_t side = 0; side < 2 && !changed; ++side)
        changed = held[side] && (rotation[side] != s_lastRotation[side] || glm::distance(offset[side], s_lastOffset[side]) > 0.05f);

    aOutPose.HasWeapons = false;
    if (!changed && aNow - s_lastSentAt < kKeptFieldsResend)
        return;

    s_lastHeld = held;
    s_lastRotation = rotation;
    s_lastOffset = offset;
    s_lastLeftHanded = cLeftHanded;
    s_lastSentAt = aNow;
    aOutPose.HasWeapons = true;
    aOutPose.LeftHanded = cLeftHanded;
    aOutPose.WeaponHeld = held;
    aOutPose.WeaponRotation = rotation;
    for (size_t side = 0; side < 2; ++side)
        for (int axis = 0; axis < 3; ++axis)
            aOutPose.WeaponOffset[side][axis] = offset[side][axis];
}

// What LastLocalPose sends again, without the fields sent only when they change, which the receiver keeps, or only while a spell is held.
static VRPose s_lastLocalPose{};
static void* s_lastLocalRoot = nullptr;

bool LastLocalPose(PlayerCharacter* apPlayer, VRPose& aOutPose) noexcept
{
    if (!s_lastLocalPose.HasData || apPlayer->GetNiNode() == s_lastLocalRoot)
        return false;
    aOutPose = s_lastLocalPose;
    return true;
}

// The arrow the local player holds in a hand, as CaptureArrowHold last found it.
std::mutex s_arrowHoldLock;
ArrowHold s_arrowHold;

// The game holds the arrow taken from the quiver in "ArrowNode" below PlayerWorldNode, at "ArrowHoldOffsetNode" of the hand's wand node.
// Its model "Arrow:0" is shown while the arrow is in the hand; far from every hand, or hidden, there is none.
// Its place goes in the space of the hand's third-person bone, which the other players' copies pose from this player's.
void CaptureArrowHold(PlayerCharacter* apPlayer, const BoneNodes& acNodes, const std::chrono::steady_clock::time_point aNow) noexcept
{
    constexpr uint32_t cFlagsOffset = 0x10C; // NiAVObject::flags on VR, bit 0 hidden (as SpawnReveal)
    static std::chrono::steady_clock::time_point s_nextLook{};
    if (aNow < s_nextLook)
        return;
    s_nextLook = aNow + std::chrono::milliseconds(100);

    ArrowHold hold{};
    const auto cFound = [&]() {
        void* pWorldNode = LocalWorldNode(apPlayer);
        void* pArrowNode = pWorldNode ? FindShallowest(pWorldNode, "ArrowNode") : nullptr;
        void* pModel = pArrowNode ? FindShallowest(pArrowNode, "Arrow:0") : nullptr;
        void* pHoldNode = pWorldNode ? FindShallowest(pWorldNode, "ArrowHoldOffsetNode") : nullptr;
        if (!pModel || !pHoldNode || (At<uint32_t>(pArrowNode, cFlagsOffset) & 1u) || (At<uint32_t>(pModel, cFlagsOffset) & 1u))
            return false;
        const NiTransform& model = At<NiTransform>(pModel, kWorldOffset);
        if (model.scale < 0.01f)
            return false;
        // The hand is the one whose wand node holds the hold node.
        void* pHoldParent = At<void*>(pHoldNode, kParentOffset);
        void* pWand = pHoldParent ? At<void*>(pHoldParent, kParentOffset) : nullptr;
        const char* pWandName = pWand ? GetName(pWand) : nullptr;
        if (!pWandName)
            return false;
        hold.Side = std::strcmp(pWandName, "LeftWandNode") == 0 ? 0 : 1;
        // The arrow sits at the hold node while it is in the hand, and is sent far away when it is not.
        if (glm::distance(ToGlm(At<NiTransform>(pArrowNode, kWorldOffset).translate), ToGlm(At<NiTransform>(pHoldNode, kWorldOffset).translate)) > 20.f)
            return false;
        void* pHand = acNodes[hold.Side == 0 ? VRPose::kLeftHand : VRPose::kRightHand];
        if (!pHand)
            return false;
        const NiTransform& hand = At<NiTransform>(pHand, kWorldOffset);
        const glm::mat3 cInverseHand = glm::transpose(ToGlm(hand.rotate));
        hold.Offset = cInverseHand * (ToGlm(model.translate) - ToGlm(hand.translate)) / std::max(hand.scale, 0.05f);
        hold.Rotation = glm::normalize(glm::quat_cast(cInverseHand * ToGlm(model.rotate)));
        // The head lies about an arrow's length from the hand; farther, the body's hand did not reach the controller.
        return IsFiniteVector(hold.Offset) && glm::length(hold.Offset) < 150.f;
    };
    hold.InHand = cFound();
    std::scoped_lock lock(s_arrowHoldLock);
    s_arrowHold = hold;
}

ArrowHold LocalArrowHold() noexcept
{
    std::scoped_lock lock(s_arrowHoldLock);
    return s_arrowHold;
}

// Where this player's held spell went last.
// A held spell turns to its hand each frame, so one that has not for this long has ended.
constexpr auto kSpellAimLasts = std::chrono::milliseconds(400);

std::mutex s_spellAimLock;
float s_spellAim[2]{};
std::chrono::steady_clock::time_point s_spellAimAt{};

void NoteSpellAim(const float aZAngle, const float aXAngle) noexcept
{
    if (!std::isfinite(aZAngle) || !std::isfinite(aXAngle))
        return;
    std::scoped_lock lock(s_spellAimLock);
    s_spellAim[0] = aZAngle;
    s_spellAim[1] = aXAngle;
    s_spellAimAt = std::chrono::steady_clock::now();
}

// The pose's spell aim, from the last moments.
void FillSpellAim(VRPose& aOutPose, const std::chrono::steady_clock::time_point aNow) noexcept
{
    std::scoped_lock lock(s_spellAimLock);
    aOutPose.HasSpellAim = s_spellAimAt != std::chrono::steady_clock::time_point{} && aNow - s_spellAimAt <= kSpellAimLasts;
    aOutPose.SpellAim[0] = s_spellAim[0];
    aOutPose.SpellAim[1] = s_spellAim[1];
}

bool CopySpellAim(const uint32_t aFormId, float& aZAngle, float& aXAngle) noexcept
{
    std::shared_lock lock(s_posesLock);
    const auto it = s_poses.find(aFormId);
    if (it == s_poses.end() || !it->second.HasSpellAim)
        return false;
    aZAngle = it->second.SpellAim[0];
    aXAngle = it->second.SpellAim[1];
    return true;
}

// TEMPORARY diagnostic for a player copy seen flipping between two poses several times a second; remove once understood.
// A pose that steps far from the one before and comes back within three poses is a body read in another state, not a movement.
// Watched where poses are read (the local player) and where they arrive (each remote player), so one log tells which side flips.
// The frame-end counts in OnFrameEnd belong to it.
namespace
{
constexpr std::array<const char*, VRPose::kUpperBoneCount> kUpperBoneNames{"spine1", "spine2", "neck",       "head",        "left clavicle",  "left upper arm",
                                                                             "left forearm", "left hand", "right clavicle", "right upper arm", "right forearm", "right hand"};

// A body's upper-body bone rotations and the hips' horizontal place, in one frame of reference, to tell how far it moved between two reads.
struct PoseReading
{
    glm::vec2 Hips{};
    bool HasHips = false;
    std::array<glm::quat, VRPose::kUpperBoneCount> Bones{};
};

struct PoseStepWatch
{
    PoseReading Last{};
    bool HasLast = false;
    // The reading before the last big step, while the stream may still come back to it.
    PoseReading Before{};
    uint32_t SinceStep = 0;
    bool Watching = false;
    void* pLastRoot = nullptr;
    uint64_t LastTick = 0;
    uint32_t Poses = 0;
    uint32_t Steps = 0;
    uint32_t Returns = 0;
    uint32_t RootChanges = 0;
    uint32_t Late = 0;
    float WorstHips = 0.f;
    float WorstBone = 0.f;
    uint32_t WorstBoneIndex = 0;
    std::chrono::steady_clock::time_point NextLog{};
};

std::mutex s_poseWatchLock;
std::unordered_map<uint32_t, PoseStepWatch> s_poseWatches;

PoseReading ReadingOf(const VRPose& acPose) noexcept
{
    PoseReading reading;
    reading.HasHips = acPose.HasHips;
    reading.Hips = glm::vec2{acPose.HipOffset[0], acPose.HipOffset[1]};
    for (uint32_t i = 0; i < VRPose::kUpperBoneCount; ++i)
        reading.Bones[i] = static_cast<glm::quat>(acPose.Bones[i]);
    return reading;
}

// The horizontal distance between the two hips, and the largest turn of one bone other than the hands between them.
// The hands are left out because a wrist can flick that fast in a swing.
void StepBetween(const PoseReading& acFrom, const PoseReading& acTo, float& aHips, float& aBone, uint32_t& aBoneIndex) noexcept
{
    aHips = acFrom.HasHips && acTo.HasHips ? glm::distance(acFrom.Hips, acTo.Hips) : 0.f;
    aBone = 0.f;
    aBoneIndex = 0;
    for (uint32_t i = 0; i < VRPose::kUpperBoneCount; ++i)
    {
        if (i == VRPose::kLeftHand || i == VRPose::kRightHand)
            continue;
        const float cDegrees = DegreesBetween(acFrom.Bones[i], acTo.Bones[i]);
        if (cDegrees > aBone)
        {
            aBone = cDegrees;
            aBoneIndex = i;
        }
    }
}

constexpr float cStepHips = 20.f;
constexpr float cStepBone = 45.f;

// One pose read or received; logs at most once per period, and only when the stream stepped far or the body read changed.
// aTick is the sender's tick of a received pose, 0 for a pose read here.
void WatchPoseSteps(const uint32_t aKey, const uint64_t aTick, const PoseReading& acReading, void* apRoot, const char* acpWho, const std::chrono::seconds aPeriod) noexcept
{
    constexpr float cBackHips = 10.f;
    constexpr float cBackBone = 20.f;
    constexpr uint32_t cBackWithin = 3;

    std::scoped_lock lock(s_poseWatchLock);
    PoseStepWatch& watch = s_poseWatches[aKey];
    const auto cNow = std::chrono::steady_clock::now();
    if (watch.NextLog == std::chrono::steady_clock::time_point{})
        watch.NextLog = cNow + aPeriod;

    // Movement arrives unreliably, so a pose can come after a newer one, or twice.
    // Taken in arrival order it would look like a step away and back, so it is only counted.
    // A step back of more than a second is a clock resync and is taken, as the server does.
    if (aTick)
    {
        constexpr uint64_t cReorderWindowMs = 1000;
        if (aTick <= watch.LastTick && watch.LastTick - aTick < cReorderWindowMs)
        {
            ++watch.Late;
            return;
        }
        watch.LastTick = aTick;
    }

    const PoseReading& cReading = acReading;
    ++watch.Poses;
    if (apRoot && watch.pLastRoot && apRoot != watch.pLastRoot)
        ++watch.RootChanges;
    if (apRoot)
        watch.pLastRoot = apRoot;

    if (watch.HasLast)
    {
        float hips = 0.f;
        float bone = 0.f;
        uint32_t boneIndex = 0;
        StepBetween(watch.Last, cReading, hips, bone, boneIndex);
        if (hips > cStepHips || bone > cStepBone)
        {
            ++watch.Steps;
            if (hips > watch.WorstHips)
                watch.WorstHips = hips;
            if (bone > watch.WorstBone)
            {
                watch.WorstBone = bone;
                watch.WorstBoneIndex = boneIndex;
            }
            if (!watch.Watching)
            {
                watch.Watching = true;
                watch.Before = watch.Last;
                watch.SinceStep = 0;
            }
        }
        else if (watch.Watching)
        {
            ++watch.SinceStep;
            StepBetween(watch.Before, cReading, hips, bone, boneIndex);
            if (hips < cBackHips && bone < cBackBone)
            {
                ++watch.Returns;
                watch.Watching = false;
            }
            else if (watch.SinceStep >= cBackWithin)
                watch.Watching = false;
        }
    }
    watch.Last = cReading;
    watch.HasLast = true;

    if (cNow < watch.NextLog)
        return;
    watch.NextLog = cNow + aPeriod;
    if (watch.Steps || watch.RootChanges)
        spdlog::info("PoseFlipDiag: {} {:X}: {} poses in {} s, {} steps of over {:.0f} units at the hips or {:.0f} degrees at a bone, {} came back within {} poses to where they were "
                     "before; largest hips step {:.0f} units, largest bone step {:.0f} degrees ({}); body read changed {} times; {} came late or twice and were left out",
                     acpWho, aKey, watch.Poses, aPeriod.count(), watch.Steps, cStepHips, cStepBone, watch.Returns, cBackWithin, watch.WorstHips, watch.WorstBone,
                     kUpperBoneNames[watch.WorstBoneIndex], watch.RootChanges, watch.Late);
    watch.Poses = 0;
    watch.Steps = 0;
    watch.Returns = 0;
    watch.RootChanges = 0;
    watch.Late = 0;
    watch.WorstHips = 0.f;
    watch.WorstBone = 0.f;
    watch.WorstBoneIndex = 0;
}
} // namespace

bool CaptureLocalPose(PlayerCharacter* apPlayer, VRPose& aOutPose, float& aOutHeading) noexcept
{
    aOutPose.HasData = false;
    if (apPlayer)
        aOutHeading = apPlayer->rotation.z;

    if (!apPlayer)
        return false;

    void* pRoot = apPlayer->GetNiNode();
    if (!pRoot)
        return false;

    // The bones are looked up once per 3D and cached, because the search walks the whole skeleton and can take 50 ms.
    // The cache is dropped when the root changes, or when a cached node's vtable or name changes (freed node memory is reused).
    // It is also refreshed every ten minutes as a safety net.
    // Two roots are cached because a VR player has two bodies, and the game shows the other one while a menu is open.
    struct LocalCache
    {
        void* pRoot = nullptr;
        BoneNodes Nodes{};
        std::array<void*, VRPose::kBoneCount> VTables{};
        std::array<const char*, VRPose::kBoneCount> Names{};
        bool LegsFound = false;
        std::array<HandFingers, 2> Fingers{};
        std::array<bool, 2> FingersFound{};
        void* pSkeletonRoot = nullptr;
        std::chrono::steady_clock::time_point RefreshAt{};
        std::chrono::steady_clock::time_point UsedAt{};
    };
    static std::array<LocalCache, 2> s_caches;
    const auto now = std::chrono::steady_clock::now();
    LocalCache* pCache = nullptr;
    for (LocalCache& cache : s_caches)
        if (cache.pRoot == pRoot)
            pCache = &cache;
    const bool cKnownRoot = pCache != nullptr;
    if (!pCache)
    {
        // An empty slot first, then the one used longest ago.
        // A root whose search fails keeps its slot empty and retries every frame, so picking by age alone would evict the good slot.
        if (!s_caches[0].pRoot)
            pCache = &s_caches[0];
        else if (!s_caches[1].pRoot)
            pCache = &s_caches[1];
        else
            pCache = s_caches[0].UsedAt <= s_caches[1].UsedAt ? &s_caches[0] : &s_caches[1];
    }
    LocalCache& s_local = *pCache;
    s_local.UsedAt = now;

    // Searched again for a new root, every ten minutes, or when a bone node changed kind or name.
    bool cached = cKnownRoot && now < s_local.RefreshAt;
    for (uint32_t i = 0; cached && i < VRPose::kBoneCount; ++i)
        if (s_local.Nodes[i] && (*static_cast<void**>(s_local.Nodes[i]) != s_local.VTables[i] || GetName(s_local.Nodes[i]) != s_local.Names[i]))
            cached = false;
    if (!cached)
    {
        BoneNodes nodes;
        bool legsFound = false;
        if (!FindBones(pRoot, nodes, &legsFound))
        {
            s_local.pRoot = nullptr;
            return false;
        }
        s_local.pRoot = pRoot;
        s_local.Nodes = nodes;
        s_local.LegsFound = legsFound;
        s_local.pSkeletonRoot = FindSkeletonRoot(pRoot);
        const BoneArrayInfo arrayInfo = ResolveBoneArray(pRoot, nodes, false);
        const uint8_t* pLeftHand = FindBoneEntry(arrayInfo.pArray, arrayInfo.Count, nodes[VRPose::kLeftHand]);
        const uint8_t* pRightHand = FindBoneEntry(arrayInfo.pArray, arrayInfo.Count, nodes[VRPose::kRightHand]);
        const FingerChains::Hand cLeft = FindFingers(arrayInfo, pLeftHand, s_local.Fingers[kLeftSide]);
        const FingerChains::Hand cRight = FindFingers(arrayInfo, pRightHand, s_local.Fingers[kRightSide]);
        s_local.FingersFound[kLeftSide] = cLeft.Found();
        s_local.FingersFound[kRightSide] = cRight.Found();
        // Once a session either way: whether the fingers are sent, and through helper bones (a skeleton such as XPMSE's) when they were needed.
        static bool s_fingersNoted = false;
        if (!s_fingersNoted && !(cLeft.Found() && cRight.Found()))
        {
            s_fingersNoted = true;
            spdlog::warn("VRBodySync: local finger bones not found (left {}, right {}); the fingers are not sent; {}", cLeft.Found(), cRight.Found(),
                         DescribeFingerSearch(cLeft, cRight));
        }
        else if (!s_fingersNoted && cLeft.HelpersPassed + cRight.HelpersPassed > 0)
        {
            s_fingersNoted = true;
            spdlog::info("VRBodySync: local finger bones found through helper bones; the fingers are sent; {}", DescribeFingerSearch(cLeft, cRight));
        }
        for (uint32_t i = 0; i < VRPose::kBoneCount; ++i)
        {
            s_local.VTables[i] = nodes[i] ? *static_cast<void**>(nodes[i]) : nullptr;
            s_local.Names[i] = nodes[i] ? GetName(nodes[i]) : nullptr;
        }
        s_local.RefreshAt = now + std::chrono::minutes(10);
    }
    const BoneNodes& nodes = s_local.Nodes;
    const bool legsFound = s_local.LegsFound;
    const bool cLegs = legsFound && FullBodyTrackingActive();

    // The pose is captured in the body's frame: the 3D root turned to where the VRIK body faces, and that facing is the heading sent.
    // The game turns the actor with the headset, so sending its heading made a head turn alone swing the copy's hips and legs.
    const glm::mat3 cRootRotation = ToGlm(At<NiTransform>(pRoot, kWorldOffset).rotate);
    glm::mat3 frame = cRootRotation;
    float bodyHeading = 0.f;
    if (legsFound && BodyFacing(nodes[VRPose::kLeftThigh], nodes[VRPose::kRightThigh], bodyHeading))
    {
        const glm::vec3 cRootForward = cRootRotation * glm::vec3{0.f, 1.f, 0.f};
        float turn = std::fmod(bodyHeading - std::atan2(cRootForward.x, cRootForward.y), glm::two_pi<float>());
        if (turn > glm::pi<float>())
            turn -= glm::two_pi<float>();
        else if (turn < -glm::pi<float>())
            turn += glm::two_pi<float>();
        if (std::isfinite(turn))
        {
            // A turn about +z lowers the heading, so the root is turned by minus the gap.
            frame = glm::mat3(glm::rotate(glm::mat4(1.f), -turn, glm::vec3{0.f, 0.f, 1.f})) * cRootRotation;
            aOutHeading = apPlayer->rotation.z + turn;
        }
    }
    s_sentHeading = aOutHeading;
    s_hasSentHeading = true;
    const glm::mat3 inverseRoot = glm::transpose(frame);

    const uint32_t boneCount = cLegs ? VRPose::kBoneCount : VRPose::kUpperBoneCount;
    for (uint32_t i = 0; i < boneCount; ++i)
    {
        glm::mat3 boneWorld = ToGlm(At<NiTransform>(nodes[i], kWorldOffset).rotate);

        // The head is turned to follow the headset, because VRIK barely turns or nods the body's head bone.
        // Yaw follows the headset, at most 80 degrees either way.
        // The head bone points about 13 degrees below the face, so its pitch is the headset's less 13, between 70 down and 60 up.
        if (i == VRPose::kHead)
        {
            if (const NiTransform* pHeadset = VRControllers::HeadsetTransform())
            {
                const auto yawOf = [](const glm::mat3& acRotate)
                {
                    const glm::vec3 forward = acRotate * glm::vec3{0.f, 1.f, 0.f};
                    return std::atan2(forward.x, forward.y);
                };
                float delta = yawOf(ToGlm(pHeadset->rotate)) - yawOf(boneWorld);
                while (delta > glm::pi<float>())
                    delta -= glm::two_pi<float>();
                while (delta < -glm::pi<float>())
                    delta += glm::two_pi<float>();
                delta = std::clamp(delta, glm::radians(-80.f), glm::radians(80.f));
                // atan2(x, y) grows clockwise seen from above; a turn about +z goes the other way.
                if (std::isfinite(delta))
                    boneWorld = glm::mat3(glm::rotate(glm::mat4(1.f), -delta, glm::vec3{0.f, 0.f, 1.f})) * boneWorld;

                const auto pitchOf = [](const glm::mat3& acRotate)
                {
                    const glm::vec3 forward = acRotate * glm::vec3{0.f, 1.f, 0.f};
                    return std::asin(std::clamp(forward.z, -1.f, 1.f));
                };
                const float wanted = std::clamp(pitchOf(ToGlm(pHeadset->rotate)) - glm::radians(13.f), glm::radians(-70.f), glm::radians(60.f));
                const float lift = wanted - pitchOf(boneWorld);
                // Up is a turn about the bone's level right axis (forward x up): it takes forward towards up.
                const glm::vec3 forward = boneWorld * glm::vec3{0.f, 1.f, 0.f};
                const glm::vec3 right = glm::cross(forward, glm::vec3{0.f, 0.f, 1.f});
                if (std::isfinite(lift) && glm::length(right) > 0.1f)
                    boneWorld = glm::mat3(glm::rotate(glm::mat4(1.f), lift, glm::normalize(right))) * boneWorld;
            }
        }

        aOutPose.Bones[i] = glm::normalize(glm::quat_cast(inverseRoot * boneWorld));
    }

    aOutPose.HasLegs = cLegs;

    // The owner's hands relative to the root, sent with every pose.
    // The receiver puts its copy's hands there (ReachHands) and measures against them.
    aOutPose.HasHandCheck = false;
    if (nodes[VRPose::kLeftHand] && nodes[VRPose::kRightHand])
    {
        const glm::vec3 rootAt = ToGlm(At<NiTransform>(pRoot, kWorldOffset).translate);
        const glm::vec3 left = inverseRoot * (ToGlm(At<NiTransform>(nodes[VRPose::kLeftHand], kWorldOffset).translate) - rootAt);
        const glm::vec3 right = inverseRoot * (ToGlm(At<NiTransform>(nodes[VRPose::kRightHand], kWorldOffset).translate) - rootAt);
        if (std::isfinite(left.z) && std::isfinite(right.z) && glm::dot(left, left) < 512.f * 512.f && glm::dot(right, right) < 512.f * 512.f)
        {
            aOutPose.HasHandCheck = true;
            aOutPose.LeftHandOffset[0] = left.x;
            aOutPose.LeftHandOffset[1] = left.y;
            aOutPose.LeftHandOffset[2] = left.z;
            aOutPose.RightHandOffset[0] = right.x;
            aOutPose.RightHandOffset[1] = right.y;
            aOutPose.RightHandOffset[2] = right.z;
        }
    }

    FillSpellAim(aOutPose, now);

    // Hips: where the pelvis sits relative to the 3D root, in root space.
    // Crouching, leaning and hip sway move it without changing any rotation.
    // Sent always: VRIK stands the body some way back from the headset, and the receiver uses the horizontal part to match.
    // See ApplyRemotePoses; the height is applied only while the legs are tracked.
    aOutPose.HasHips = false;
    if (nodes[VRPose::kPelvis])
    {
        const NiTransform& rootWorld = At<NiTransform>(pRoot, kWorldOffset);
        const glm::vec3 pelvis = ToGlm(At<NiTransform>(nodes[VRPose::kPelvis], kWorldOffset).translate);
        const glm::vec3 offset = inverseRoot * (pelvis - ToGlm(rootWorld.translate));
        // A body is a couple of hundred units tall, so anything farther is a bone read mid-update.
        // Sending it would throw the copy across the room.
        if (IsFiniteVector(offset) && glm::dot(offset, offset) < 512.f * 512.f)
        {
            aOutPose.HasHips = true;
            aOutPose.HipOffset[0] = offset.x;
            aOutPose.HipOffset[1] = offset.y;
            aOutPose.HipOffset[2] = offset.z;
        }
    }

    CaptureWeapons(apPlayer, pRoot, nodes, aOutPose, now);
    CaptureArrowHold(apPlayer, nodes, now);

    // Fingers: sent only when both hands' bones are known, and only when they changed or kKeptFieldsResend has passed.
    aOutPose.HasFingers = false;
    if (s_local.FingersFound[kLeftSide] && s_local.FingersFound[kRightSide])
    {
        static std::array<Quaternion_NetQuantize, VRPose::kFingerBoneCount> s_lastSent{};
        static std::chrono::steady_clock::time_point s_lastSentAt{};
        constexpr size_t cPerHand = VRPose::kFingersPerHand * VRPose::kBonesPerFinger;
        std::array<glm::quat, VRPose::kFingerBoneCount> rotations{};
        ReadFingerRotations(s_local.Fingers[kLeftSide], ToGlm(At<NiTransform>(nodes[VRPose::kLeftHand], kWorldOffset).rotate), rotations.data());
        ReadFingerRotations(s_local.Fingers[kRightSide], ToGlm(At<NiTransform>(nodes[VRPose::kRightHand], kWorldOffset).rotate), rotations.data() + cPerHand);
        std::array<Quaternion_NetQuantize, VRPose::kFingerBoneCount> quantized{};
        for (size_t i = 0; i < VRPose::kFingerBoneCount; ++i)
            quantized[i] = rotations[i];
        if (quantized != s_lastSent || now - s_lastSentAt >= kKeptFieldsResend)
        {
            s_lastSent = quantized;
            s_lastSentAt = now;
            aOutPose.HasFingers = true;
            aOutPose.Fingers = quantized;
        }
    }

    // Body size: the skeleton root's world scale, sent when it changes or every kKeptFieldsResend.
    // Logged whenever it changes, to show what scale VRIK gave this body.
    aOutPose.HasScale = false;
    if (s_local.pSkeletonRoot)
    {
        static uint16_t s_lastScaleSent = 0;
        static std::chrono::steady_clock::time_point s_lastScaleSentAt{};
        const float worldScale = At<NiTransform>(s_local.pSkeletonRoot, kWorldOffset).scale;
        const uint16_t quantized = static_cast<uint16_t>(glm::clamp(worldScale * 1000.f, 50.f, 20000.f) + 0.5f);
        if (quantized != s_lastScaleSent || now - s_lastScaleSentAt >= kKeptFieldsResend)
        {
            if (quantized != s_lastScaleSent)
                spdlog::info("VRBodySync: local body scale {:.3f} (skeleton root world scale, actor scale field {})", worldScale, apPlayer->scale);
            s_lastScaleSent = quantized;
            s_lastScaleSentAt = now;
            aOutPose.HasScale = true;
            aOutPose.RootScale = quantized;
        }
    }

    aOutPose.HasData = true;
    // TEMPORARY, see WatchPoseSteps.
    WatchPoseSteps(apPlayer->formID, 0, ReadingOf(aOutPose), pRoot, "local player", std::chrono::seconds(30));
    s_lastLocalRoot = pRoot;
    s_lastLocalPose = aOutPose;
    s_lastLocalPose.HasWeapons = false;
    s_lastLocalPose.HasFingers = false;
    s_lastLocalPose.HasScale = false;
    s_lastLocalPose.HasSpellAim = false;
    return true;
}

/**
 * Log what this game decided about a body another game runs that is moving here: asked for because this player's blade moves it, or left to its owner and why.
 * A body asked for by hand is logged by the caller, which asks for it.
 *
 * @param aFormId The body.
 * @param aAsked Whether this game asks for it.
 * @param aNearestHand How near this player's nearer hand is to it, in units.
 * @param aNearestOtherHand How near the nearest hand of another player's copy is to it, in units.
 * @param aBladeNearAt When one of this player's drawn blades last touched it; the clock's zero when never.
 * @param aMovingSince When its motion was first seen.
 * @param aRestedFor How long it lay still before that.
 */
void LogBodyMovingHere(const uint32_t aFormId, const bool aAsked, const float aNearestHand, const float aNearestOtherHand,
                       const std::chrono::steady_clock::time_point aBladeNearAt, const std::chrono::steady_clock::time_point aMovingSince,
                       const std::chrono::milliseconds aRestedFor) noexcept
{
    const float cHand = std::min(aNearestHand, 99999.f);
    if (aAsked)
    {
        if (aNearestHand > BodyClaimRule::kHandReach)
            spdlog::info("Body {:X} is moving here with this player's blade on it (nearest hand {:.0f} units), after it lay still {} ms; asked for", aFormId, cHand,
                         aRestedFor.count());
        return;
    }

    std::string blade;
    if (aBladeNearAt == std::chrono::steady_clock::time_point{})
        blade = "no blade of this player's touched it";
    else if (aBladeNearAt + BodyClaimRule::kBladeLead < aMovingSince)
        blade = fmt::format("this player's blade last touched it {} ms before it moved", std::chrono::duration_cast<std::chrono::milliseconds>(aMovingSince - aBladeNearAt).count());
    else if (aNearestOtherHand <= BodyClaimRule::kHandReach)
        blade = fmt::format("this player's blade is on it, but another player's hand holds it ({:.0f} units)", aNearestOtherHand);
    else
        blade = fmt::format("this player's blade is on it, but it lay still only {} ms before", aRestedFor.count());
    spdlog::info("Body {:X} is moving here, but no hand of this player's is on it (nearest {:.0f} units) and {}; left to its owner", aFormId, cHand, blade);
}

/**
 * Measure how close the nearest hand of another VR player's copy is to any node of a body.
 * The other VR players are those whose poses this game plays (s_poses): only a VR player's hands hold a body.
 *
 * @param apBodyRoot The body's 3D root.
 * @return The distance in units; very large when no other player's hand is known.
 */
float NearestOtherPlayerHandToBody(void* apBodyRoot) noexcept
{
    TiltedPhoques::Vector<uint32_t> formIds;
    {
        std::shared_lock lock(s_posesLock);
        for (const auto& entry : s_poses)
            formIds.push_back(entry.first);
    }

    float nearest = 1e9f;
    for (const uint32_t cFormId : formIds)
    {
        Actor* pCopy = Cast<Actor>(TESForm::GetById(cFormId));
        if (pCopy && pCopy->GetExtension() && pCopy->GetExtension()->IsRemotePlayer())
            nearest = std::min(nearest, NearestHandToBody(apBodyRoot, pCopy));
    }
    return nearest;
}

/**
 * Watch a dead body this client does not own for sustained motion near the player.
 * Only the owner sends a dragged corpse (see AnimationSystem), so a body grabbed here has to be asked for first.
 * A settling ragdoll rests within a second or two while a dragged body keeps moving, so sustained motion is the test.
 * The player moves it with a hand on it, or with a drawn blade pushing it once it lay still (BodyClaimRule).
 *
 * @param apActor The body.
 * @param acOwnerPosition Where its owner's game has it.
 * @return True once the body has moved for a third of a second, moved by this player.
 */
bool IsRemoteBodyGrabbedHere(Actor* apActor, const glm::vec3& acOwnerPosition) noexcept
{
    if (!apActor || !apActor->actorState.IsDead())
        return false;

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return false;

    void* pRoot = apActor->GetNiNode();
    if (!pRoot)
        return false;

    const glm::vec3 at = ToGlm(At<NiTransform>(pRoot, kWorldOffset).translate);
    const glm::vec3 playerAt = ToGlm(static_cast<NiPoint3>(pPlayer->position));
    const float toPlayer = glm::distance(at, playerAt);
    // Farther than this from the player, nobody here can be touching it by hand.
    if (toPlayer > 400.f)
        return false;

    struct Watch
    {
        glm::vec3 Last{};
        bool Placed = false;
        std::chrono::steady_clock::time_point MovingSince{};
        std::chrono::steady_clock::time_point LastMoved{};
        std::chrono::steady_clock::time_point TouchedAt{};
        bool Reported = false; // this grab has been reported to the caller
        glm::vec3 OwnerLast{};
        std::chrono::steady_clock::time_point SampledAt{};
        std::chrono::steady_clock::time_point OwnerMovedAt{};
        std::chrono::steady_clock::time_point StillSince{};  // when it last moved, or its owner moved it; its rest starts there
        std::chrono::milliseconds RestedFor{};               // how long it lay still before the motion seen now
        std::chrono::steady_clock::time_point BladeNearAt{}; // when one of this player's drawn blades last touched it
        BodyReach Reach{};                                   // how far its nodes reach from its root, so that only a blade near it walks them
    };
    static std::unordered_map<uint32_t, Watch> s_watch;

    const auto now = std::chrono::steady_clock::now();
    for (auto it = s_watch.begin(); it != s_watch.end();)
        it = now - it->second.TouchedAt > std::chrono::seconds(30) ? s_watch.erase(it) : std::next(it);

    Watch& watch = s_watch[apActor->formID];
    watch.TouchedAt = now;

    if (!watch.Placed)
    {
        watch.Last = at;
        watch.OwnerLast = acOwnerPosition;
        watch.Placed = true;
        watch.StillSince = now;
        return false;
    }

    // A blade's touch can last a single frame, so it is looked for every frame while a blade is drawn.
    // The body's nodes are walked only while a blade comes within their reach of its root.
    if (const std::array<Blade, 2> cBlades = LocalDrawnBlades();
        IsBladeWithinBodyReach(pRoot, cBlades, watch.Reach, now) && NearestBladeToBody(pRoot, cBlades) <= BodyClaimRule::kBladeReach)
        watch.BladeNearAt = now;

    // Sampled every 100 ms, as the owner samples its own bodies (CaptureBodyPose, at the snapshot rate).
    // Per frame, the 4-unit step below would need 240 units a second at 60 fps, which a hand dragging a body never reaches.
    if (now - watch.SampledAt < std::chrono::milliseconds(100))
        return false;
    watch.SampledAt = now;

    const float step = glm::distance(at, watch.Last);
    watch.Last = at;

    // Moved by its owner: the position or bones in its updates moved it, so the other side is carrying it, not a hand here.
    // Without this, a corpse the owner moves would be asked for here and taken back by the owner, again and again.
    if (glm::distance(acOwnerPosition, watch.OwnerLast) >= 4.f)
        watch.OwnerMovedAt = now;
    watch.OwnerLast = acOwnerPosition;
    // Our own placing of it (PlaceCorpse) counts too: it settles from there, and no hand here moved it.
    const auto placed = s_placedCorpses.find(apActor->formID);
    const auto cPosedAt = BodyPosedAt(apActor->formID);
    const bool cOwnerMovesIt = now - watch.OwnerMovedAt < std::chrono::milliseconds(1500) ||
                               (cPosedAt && now - *cPosedAt < std::chrono::milliseconds(1500)) ||
                               (placed != s_placedCorpses.end() && now - placed->second.MovedAt < std::chrono::milliseconds(1500));
    if (cOwnerMovesIt)
    {
        watch.LastMoved = {};
        watch.Reported = false;
        watch.StillSince = now;
        return false;
    }

    // The same 4 units CaptureBodyPose uses: a settled ragdoll still twitches.
    if (step >= 4.f)
    {
        if (now - watch.LastMoved > std::chrono::milliseconds(500))
        {
            watch.MovingSince = now;
            watch.RestedFor = std::chrono::duration_cast<std::chrono::milliseconds>(now - watch.StillSince);
        }
        watch.LastMoved = now;
        watch.StillSince = now;
    }
    else if (now - watch.LastMoved > std::chrono::milliseconds(500))
    {
        watch.Reported = false;
        return false;
    }

    const auto movingFor = std::chrono::duration_cast<std::chrono::milliseconds>(now - watch.MovingSince).count();

    // After a third of a second of motion that this player's hand or blade makes, the caller asks for the body.
    // This side then becomes the one that sends it (see CharacterService::RunRemoteUpdates).
    // A hand or blade is required because a body also moves by itself, falling or settling after its owner lets go.
    bool cGrabbed = false;
    if (movingFor >= 300 && !watch.Reported)
    {
        watch.Reported = true;
        const float cHand = NearestHandToBody(pRoot, PlayerCharacter::Get());
        const float cOtherHand = NearestOtherPlayerHandToBody(pRoot);
        cGrabbed = BodyClaimRule::IsMovedByThisPlayer(cHand, cOtherHand, watch.BladeNearAt, watch.MovingSince, watch.RestedFor);
        LogBodyMovingHere(apActor->formID, cGrabbed, cHand, cOtherHand, watch.BladeNearAt, watch.MovingSince, watch.RestedFor);
    }

    return cGrabbed;
}

/**
 * Read the pose of an actor this game runs that a hand moves: a dead or knocked-down body, or a living actor in one of this player's hands.
 * A body is sent while it moves and for two seconds after; a held actor while the caller says it is held.
 *
 * @param apActor The actor.
 * @param aOutPose Set to its bones relative to its 3D root, and for a body to where that root is.
 * @param aHeldAlive True for a living actor in one of this player's hands: its place goes with its movement, and one with no humanoid skeleton sends nothing here.
 * @return False, leaving the pose empty, when there is nothing to send.
 */
bool CaptureOwnedPose(Actor* apActor, VRPose& aOutPose, const bool aHeldAlive) noexcept
{
    aOutPose.HasData = false;

    if (!apActor)
        return false;

    void* pRoot = apActor->GetNiNode();
    if (!pRoot)
        return false;

    // Bones are cached per body, as for the local player, so the skeleton is not searched at every send.
    // Entries for bodies not seen for 30 seconds are dropped.
    struct BodyCapture
    {
        void* pRoot = nullptr;
        BoneNodes Nodes{};
        std::array<void*, VRPose::kBoneCount> VTables{};
        std::chrono::steady_clock::time_point RefreshAt{};
        std::array<Quaternion_NetQuantize, VRPose::kUpperBoneCount> LastSent{};
        std::chrono::steady_clock::time_point LastChangeAt{};
        std::chrono::steady_clock::time_point TouchedAt{};
        glm::vec3 LastPosition{};
        std::chrono::steady_clock::time_point MovedAt{};
        bool Placed = false;
        bool Sent = false;
        bool Boneless = false; // a skeleton this bone search cannot read; the root position is sent on its own
        bool LegsFound = false;
    };
    static std::unordered_map<uint32_t, BodyCapture> s_bodies;

    const auto now = std::chrono::steady_clock::now();
    for (auto it = s_bodies.begin(); it != s_bodies.end();)
        it = now - it->second.TouchedAt > std::chrono::seconds(30) ? s_bodies.erase(it) : std::next(it);

    BodyCapture& capture = s_bodies[apActor->formID];
    capture.TouchedAt = now;

    bool cached = capture.pRoot == pRoot && now < capture.RefreshAt;
    for (uint32_t i = 0; cached && i < VRPose::kUpperBoneCount; ++i)
        if (capture.Nodes[i] && *static_cast<void**>(capture.Nodes[i]) != capture.VTables[i])
            cached = false;

    if (!cached)
    {
        BoneNodes nodes;
        bool legsFound = false;
        if (!FindBones(pRoot, nodes, &legsFound))
        {
            // Not a person: the bone search uses human bone names, so a Dwarven sphere, a spider or a centurion fails it.
            // Its position can still be sent, just not how it is bent (see VRPose::NoBones).
            capture.pRoot = pRoot;
            capture.Nodes = BoneNodes{};
            capture.VTables = {};
            capture.Boneless = true;
            capture.RefreshAt = now + std::chrono::seconds(5);
            capture.Sent = false;
        }
        else
        {
            capture.pRoot = pRoot;
            capture.Nodes = nodes;
            capture.Boneless = false;
            capture.LegsFound = legsFound;
            for (uint32_t i = 0; i < VRPose::kBoneCount; ++i)
                capture.VTables[i] = nodes[i] ? *static_cast<void**>(nodes[i]) : nullptr;
            capture.RefreshAt = now + std::chrono::seconds(5);
            capture.Sent = false;
        }
    }

    // Being moved is detected from the 3D root's displacement, not from the bones.
    // A settling corpse or an actor still playing an animation changes its bones without anyone touching it.
    const glm::vec3 rootPosition = ToGlm(At<NiTransform>(pRoot, kWorldOffset).translate);
    if (capture.Placed)
    {
        constexpr float cMovedSquared = 4.f * 4.f; // a settled ragdoll still twitches a little
        const glm::vec3 delta = rootPosition - capture.LastPosition;
        if (glm::dot(delta, delta) >= cMovedSquared)
            capture.MovedAt = now;
    }
    capture.LastPosition = rootPosition;
    capture.Placed = true;
    // A hand holding a living actor moves it however still its root stands, also one lying knocked down in that hand.
    if (aHeldAlive || HeldByThisPlayerFor(apActor->formID) > std::chrono::milliseconds::zero())
        capture.MovedAt = now;

    // A body hanging still from one of this player's hands has not come to rest: the others would drop it under that hand.
    // The hand is looked for only when the body would stop being sent, so a held body costs one search every two seconds.
    const bool cStill = now - capture.MovedAt >= std::chrono::seconds(2) || (!capture.Boneless && now - capture.LastChangeAt >= std::chrono::seconds(2));
    if (capture.Sent && cStill && NearestHandToBody(pRoot, PlayerCharacter::Get()) <= 40.f)
    {
        capture.MovedAt = now;
        capture.LastChangeAt = now;
    }

    // Two seconds after it comes to rest, this body stops costing anything at all.
    if (now - capture.MovedAt >= std::chrono::seconds(2))
    {
        capture.Sent = false;
        return false;
    }

    // No readable bones: the root position is the whole message.
    // It is sent every time rather than on change, because the change test below compares bones.
    if (capture.Boneless)
    {
        // A living actor's place goes with its movement, and without bones there is nothing more to send.
        if (aHeldAlive)
            return false;
        if (!capture.Sent)
            spdlog::info("VRBodySync: body {:X} is being moved here and has no humanoid skeleton; sending where it is, not how it is bent", apActor->formID);
        capture.Sent = true;

        aOutPose.NoBones = true;
        aOutPose.HasLegs = false;
        aOutPose.HasFingers = false;
        aOutPose.HasScale = false;
        aOutPose.HasRootPosition = true;
        aOutPose.RootPosition[0] = rootPosition.x;
        aOutPose.RootPosition[1] = rootPosition.y;
        aOutPose.RootPosition[2] = rootPosition.z;
        aOutPose.HasData = true;
        return true;
    }

    const glm::mat3 inverseRoot = glm::transpose(ToGlm(At<NiTransform>(pRoot, kWorldOffset).rotate));

    std::array<Quaternion_NetQuantize, VRPose::kUpperBoneCount> quantized{};
    for (uint32_t i = 0; i < VRPose::kUpperBoneCount; ++i)
    {
        const glm::mat3 boneWorld = ToGlm(At<NiTransform>(capture.Nodes[i], kWorldOffset).rotate);
        quantized[i] = glm::normalize(glm::quat_cast(inverseRoot * boneWorld));
    }

    // Sending continues for two seconds after the body comes to rest, then stops.
    // The receiver buffers only two points, so the last pose is repeated a few times to make sure it lands.
    // After that the body is left to its own ragdoll on both sides.
    const bool cChanged = !capture.Sent || quantized != capture.LastSent;
    if (cChanged)
    {
        // One line each time a body starts moving again, so the log shows whether a grab was ever sent.
        if (!capture.Sent || now - capture.LastChangeAt >= std::chrono::seconds(2))
        {
            if (aHeldAlive)
                spdlog::info("VRBodySync: NPC {:X} is held here, sending its bones to the other players", apActor->formID);
            else
                spdlog::info("VRBodySync: body {:X} is being moved here, sending its bones to the other players", apActor->formID);
        }
        capture.LastChangeAt = now;
    }
    // A held actor goes on while it is held: a hand holding it still is part of what the others see.
    else if (!aHeldAlive && now - capture.LastChangeAt >= std::chrono::seconds(2))
        return false;

    capture.LastSent = quantized;
    capture.Sent = true;

    for (uint32_t i = 0; i < VRPose::kUpperBoneCount; ++i)
        aOutPose.Bones[i] = quantized[i];

    // The legs too, encoded like the upper body.
    // Without them the receiver would pose the top half and leave the legs bent however its own ragdoll had them.
    if (capture.LegsFound)
    {
        for (uint32_t i = VRPose::kUpperBoneCount; i < VRPose::kBoneCount; ++i)
        {
            const glm::mat3 boneWorld = ToGlm(At<NiTransform>(capture.Nodes[i], kWorldOffset).rotate);
            aOutPose.Bones[i] = glm::normalize(glm::quat_cast(inverseRoot * boneWorld));
        }
    }
    aOutPose.HasLegs = capture.LegsFound;
    aOutPose.HasFingers = false;
    aOutPose.HasScale = false;

    // Where the body is, not just how it is bent.
    // The receiver cannot use the reference position: a corpse moves with its ragdoll, not with its reference.
    // A living actor stands on its reference, which its movement sends, and its copy puts these bones onto its own animation.
    aOutPose.HasRootPosition = !aHeldAlive;
    if (aOutPose.HasRootPosition)
    {
        aOutPose.RootPosition[0] = rootPosition.x;
        aOutPose.RootPosition[1] = rootPosition.y;
        aOutPose.RootPosition[2] = rootPosition.z;
    }

    aOutPose.HasData = true;
    return true;
}

bool CaptureBodyPose(Actor* apActor, VRPose& aOutPose) noexcept
{
    return CaptureOwnedPose(apActor, aOutPose, false);
}

bool CaptureHeldPose(Actor* apActor, VRPose& aOutPose) noexcept
{
    return CaptureOwnedPose(apActor, aOutPose, true);
}

std::chrono::milliseconds HeldByThisPlayerFor(const uint32_t aFormId) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    std::lock_guard lock(s_holdsLock);
    const auto it = s_holds.find(aFormId);
    if (it == s_holds.end() || cNow - it->second.SeenAt > cHoldGap)
        return std::chrono::milliseconds{0};
    return std::chrono::duration_cast<std::chrono::milliseconds>(cNow - it->second.Since);
}

bool WasHeldByThisPlayerWithin(const uint32_t aFormId, const std::chrono::milliseconds aAfter) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    std::lock_guard lock(s_holdsLock);
    const auto it = s_holds.find(aFormId);
    return it != s_holds.end() && cNow - it->second.SeenAt <= cHoldGap + aAfter;
}

void NoteReceivedPose(const uint32_t aFormId, const uint64_t aTick, const VRPose& acPose) noexcept
{
    if (!acPose.HasData || acPose.NoBones)
        return;
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    const ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
    if (!pExtension || !pExtension->IsRemotePlayer())
        return;
    WatchPoseSteps(aFormId, aTick, ReadingOf(acPose), nullptr, "copy", std::chrono::seconds(10));
}

/**
 * Give a copy the pose its owner had, drawn at each frame end until the next one; a pose without data clears it.
 *
 * @param apActor The copy.
 * @param acPose The pose.
 * @param aShownTick The moment of its owner's game the pose is of, on the server's clock.
 */
void SetRemotePose(Actor* apActor, const VRPose& acPose, const double aShownTick) noexcept
{
    if (!apActor)
        return;

    // TEMPORARY, see WatchPoseSteps: the updates at which a remote player's copy had no pose, so its arms followed the animation.
    // Logged every 10 s for a copy that had a pose at some updates and not at others.
    if (apActor->GetExtension()->IsRemotePlayer() && !apActor->actorState.IsDeadOrDying())
    {
        struct PoseUpdateCount
        {
            uint32_t Updates = 0;
            uint32_t Missing = 0;
            std::chrono::steady_clock::time_point NextLog{};
        };
        static std::unordered_map<uint32_t, PoseUpdateCount> s_poseUpdateCounts;
        PoseUpdateCount& count = s_poseUpdateCounts[apActor->formID];
        const auto cNow = std::chrono::steady_clock::now();
        if (count.NextLog == std::chrono::steady_clock::time_point{})
            count.NextLog = cNow + std::chrono::seconds(10);
        else if (cNow >= count.NextLog)
        {
            if (count.Missing && count.Missing < count.Updates)
                spdlog::info("PoseFlipDiag: copy {:X} had no pose at {} of {} updates in 10 s, its arms followed the animation there", apActor->formID, count.Missing,
                             count.Updates);
            count = PoseUpdateCount{};
            count.NextLog = cNow + std::chrono::seconds(10);
        }
        ++count.Updates;
        if (!acPose.HasData)
            ++count.Missing;
    }

    if (!acPose.HasData)
    {
        // Without pose data the arms follow the animation, for example a sword held up in the vanilla idle.
        // Only VR players send a pose, so this is logged for remote players that had one, at most every 10 s each.
        bool hadPose = false;
        {
            std::shared_lock lock(s_posesLock);
            hadPose = s_poses.find(apActor->formID) != s_poses.end();
        }
        if (hadPose && apActor->GetExtension()->IsRemotePlayer() && !apActor->actorState.IsDeadOrDying())
        {
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextNote;
            const auto now = std::chrono::steady_clock::now();
            auto& next = s_nextNote[apActor->formID];
            if (now >= next)
            {
                next = now + std::chrono::seconds(10);
                spdlog::warn("VRBodySync: no VR pose data for remote actor {:X}, its arms follow the animation", apActor->formID);
            }
        }
        ClearRemotePose(apActor->formID);
        return;
    }

    std::unique_lock lock(s_posesLock);
    RemotePose& pose = s_poses[apActor->formID];
    pose.ShownTick = aShownTick;
    pose.NoBones = acPose.NoBones;
    pose.HasLegs = acPose.NoBones ? false : acPose.HasLegs;
    if (!acPose.NoBones)
        for (uint32_t i = 0; i < (acPose.HasLegs ? VRPose::kBoneCount : VRPose::kUpperBoneCount); ++i)
            pose.Bones[i] = acPose.Bones[i];
    if (acPose.HasFingers)
    {
        pose.HasFingers = true;
        for (size_t i = 0; i < VRPose::kFingerBoneCount; ++i)
            pose.Fingers[i] = acPose.Fingers[i];
    }
    if (acPose.HasScale)
    {
        const float scale = acPose.RootScale / 1000.f;
        if (!pose.HasScale || std::fabs(pose.RootScale - scale) > 0.0005f)
            spdlog::info("VRBodySync: body scale of remote actor {:X} is {:.3f}", apActor->formID, scale);
        pose.HasScale = true;
        pose.RootScale = scale;
    }

    // Not sticky: the sender fills this only while a dead body is being moved.
    // When it stops, the body settles on its own ragdoll instead of staying where it was last dragged.
    pose.HasRootPosition = acPose.HasRootPosition;
    if (acPose.HasRootPosition)
        pose.RootPosition = glm::vec3{acPose.RootPosition[0], acPose.RootPosition[1], acPose.RootPosition[2]};

    pose.HasHips = acPose.HasHips;
    if (acPose.HasHips)
        pose.HipOffset = glm::vec3{acPose.HipOffset[0], acPose.HipOffset[1], acPose.HipOffset[2]};

    pose.HasHandCheck = acPose.HasHandCheck;
    if (acPose.HasHandCheck)
    {
        pose.HandOffsets[0] = glm::vec3{acPose.LeftHandOffset[0], acPose.LeftHandOffset[1], acPose.LeftHandOffset[2]};
        pose.HandOffsets[1] = glm::vec3{acPose.RightHandOffset[0], acPose.RightHandOffset[1], acPose.RightHandOffset[2]};
    }

    if (acPose.HasWeapons)
    {
        pose.HasWeapons = true;
        pose.LeftHanded = acPose.LeftHanded;
        for (size_t side = 0; side < 2; ++side)
        {
            pose.WeaponHeld[side] = acPose.WeaponHeld[side];
            pose.WeaponRotation[side] = acPose.WeaponRotation[side];
            pose.WeaponOffset[side] = glm::vec3{acPose.WeaponOffset[side][0], acPose.WeaponOffset[side][1], acPose.WeaponOffset[side][2]};
        }
    }

    pose.HasSpellAim = acPose.HasSpellAim;
    if (acPose.HasSpellAim)
    {
        pose.SpellAim[0] = acPose.SpellAim[0];
        pose.SpellAim[1] = acPose.SpellAim[1];
    }
}

void ClearRemotePose(uint32_t aFormId) noexcept
{
    std::unique_lock lock(s_posesLock);
    s_poses.erase(aFormId);
}
uint64_t SkeletonMotionFingerprint(Actor* apActor) noexcept
{
    void* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot)
        return 0;

    // The same walk the pose code uses; every NiAVObject below the root carries a local transform at kLocalOffset.
    std::vector<void*> nodes;
    CollectNodeDescendants(pRoot, nodes);

    uint64_t hash = 1469598103934665603ull;
    size_t hashed = 0;
    for (void* pNode : nodes)
    {
        const auto* pBytes = reinterpret_cast<const uint8_t*>(&At<NiTransform>(pNode, kLocalOffset));
        for (size_t i = 0; i < sizeof(NiTransform); ++i)
        {
            hash ^= pBytes[i];
            hash *= 1099511628211ull;
        }
        if (++hashed >= 64)
            break;
    }
    return hash;
}
} // namespace VRBodySync
