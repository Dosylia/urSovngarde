#include <TiltedOnlinePCH.h>

#include <Audit/ShownBody.h>

#include <Actor.h>
#include <Copies/RecentModelChanges.h>
#include <Helpers/GuardedRead.h>
#include <NetImmerse/NiGlm.h>
#include <NetImmerse/NiRead.h>
#include <NetImmerse/NiTransform.h>

#include <array>
#include <mutex>
#include <unordered_map>

namespace ShownBody
{
namespace
{
//! The most objects one search visits, so a broken tree cannot keep it going.
constexpr size_t cMostVisited = 4096;

//! The nodes a reading needs, in the order kept; the sheaths follow NiRead::kRightHandSheaths.
enum NodeIndex : size_t
{
    kPelvis,
    kLeftFoot,
    kRightFoot,
    kWeapon,
    kShield,
    kNeck,
    kLeftHand,
    kRightHand,
    kBodyNodes,
    kLeftThigh = kBodyNodes,
    kLeftCalf,
    kFirstSheath,
    kNodeCount = kFirstSheath + NiRead::kRightHandSheaths.size()
};

/**
 * Name the node kept at an index.
 *
 * @param aIndex The index.
 * @return Its name.
 */
const char* NameOfNode(const size_t aIndex) noexcept
{
    constexpr std::array<const char*, kFirstSheath> cBodyNodes{"NPC Pelvis [Pelv]", "NPC L Foot [Lft ]", "NPC R Foot [Rft ]", "WEAPON",
                                                               "SHIELD",            "NPC Neck [Neck]",   "NPC L Hand [LHnd]", "NPC R Hand [RHnd]",
                                                               "NPC L Thigh [LThg]", "NPC L Calf [LClf]"};
    return aIndex < kFirstSheath ? cBodyNodes[aIndex] : NiRead::kRightHandSheaths[aIndex - kFirstSheath];
}

/** One body's nodes, with what each looked like when found, to check it before a read. */
struct Nodes
{
    void* pRoot = nullptr;
    std::array<void*, kNodeCount> pNodes{};
    std::array<void*, kNodeCount> pVTables{};
    //! The pelvis, both feet, both hand nodes, the neck and both hands were found.
    bool Humanoid = false;
    //! This client's last change to the actor's 3D when they were found (RecentModelChanges).
    uint64_t RebuildStamp = 0;
    bool ReadSinceForget = false;
};

//! The player's own body is read in the game's update, the others between frames.
std::mutex s_lock;
std::unordered_map<uint32_t, Nodes> s_bodies;

/**
 * Find the shallowest node of each name below a root, in one breadth-first walk.
 *
 * @param apRoot The body's 3D root.
 * @param aNodes Set to the nodes found; null for a name not found.
 */
void FindNodes(void* apRoot, std::array<void*, kNodeCount>& aNodes) noexcept
{
    aNodes.fill(nullptr);
    std::vector<void*> queue{apRoot};
    for (size_t head = 0; head < queue.size() && head < cMostVisited; ++head)
    {
        void* pObject = queue[head];
        const char* pName = NiRead::GetName(pObject);
        for (size_t i = 0; pName && i < kNodeCount; ++i)
            if (!aNodes[i] && _stricmp(pName, NameOfNode(i)) == 0)
                aNodes[i] = pObject;
        void* pNode = NiRead::AsNode(pObject);
        if (!pNode)
            continue;
        const NiRead::ChildSlots cSlots = NiRead::ChildSlotsOf(pNode);
        for (uint16_t i = 0; cSlots.pSlots && i < cSlots.Count; ++i)
            if (cSlots.pSlots[i])
                queue.push_back(cSlots.pSlots[i]);
    }
}

/**
 * Tell whether a kept node still looks as it did when found: the same type and the same name.
 *
 * @param apNode The node kept.
 * @param apVTable Its type then.
 * @param aIndex Which node it is.
 * @return True when it does, or when none was found.
 */
bool StillTheSame(void* apNode, void* apVTable, const size_t aIndex) noexcept
{
    if (!apNode)
        return true;
    void* pVTableNow = nullptr;
    if (!GuardedRead::Value(apNode, pVTableNow) || pVTableNow != apVTable)
        return false;
    const char* pName = NiRead::GetName(apNode);
    return pName && _stricmp(pName, NameOfNode(aIndex)) == 0;
}

/**
 * Tell whether a body's kept nodes can be read: the same 3D root, not moved or rebuilt by this client since, and each node as it was.
 *
 * @param acNodes The kept nodes.
 * @param apRoot The actor's 3D root now.
 * @param aRebuildStamp This client's last change to the actor's 3D now.
 * @return True when they can.
 */
bool StillUsable(const Nodes& acNodes, void* apRoot, const uint64_t aRebuildStamp) noexcept
{
    if (acNodes.pRoot != apRoot || acNodes.RebuildStamp != aRebuildStamp)
        return false;
    for (size_t i = 0; i < kNodeCount; ++i)
        if (!StillTheSame(acNodes.pNodes[i], acNodes.pVTables[i], i))
            return false;
    return true;
}

/**
 * Find, or check, a body's nodes for its 3D root now.
 * A body without a humanoid skeleton is searched once for each 3D root it gets.
 *
 * @param apActor The actor.
 * @param apRoot Its 3D root.
 * @return Its nodes; null when it has no humanoid skeleton.
 */
const Nodes* NodesOf(Actor* apActor, void* apRoot) noexcept
{
    Nodes& nodes = s_bodies[apActor->formID];
    nodes.ReadSinceForget = true;
    const uint64_t cRebuildStamp = RecentModelChanges::NewestRebuildStamp(apActor);
    if (StillUsable(nodes, apRoot, cRebuildStamp))
        return nodes.Humanoid ? &nodes : nullptr;

    nodes.pRoot = apRoot;
    nodes.RebuildStamp = cRebuildStamp;
    FindNodes(apRoot, nodes.pNodes);
    nodes.Humanoid = true;
    for (size_t i = 0; i < kNodeCount; ++i)
    {
        nodes.pVTables[i] = nodes.pNodes[i] ? *static_cast<void**>(nodes.pNodes[i]) : nullptr;
        if (i < kBodyNodes && !nodes.pNodes[i])
            nodes.Humanoid = false;
    }
    return nodes.Humanoid ? &nodes : nullptr;
}

/**
 * Read where a node is in the world.
 *
 * @param apNode The node.
 * @return Its world transform.
 */
const NiTransform& WorldOf(void* apNode) noexcept
{
    return NiRead::At<NiTransform>(apNode, NiLayout::kWorldOffset);
}

/**
 * Tell whether something hangs below a node.
 *
 * @param apObject The node.
 * @return True when one of its child slots holds something.
 */
bool HoldsSomething(void* apObject) noexcept
{
    void* pNode = apObject ? NiRead::AsNode(apObject) : nullptr;
    if (!pNode)
        return false;
    const NiRead::ChildSlots cSlots = NiRead::ChildSlotsOf(pNode);
    for (uint16_t i = 0; cSlots.pSlots && i < cSlots.Count; ++i)
        if (cSlots.pSlots[i])
            return true;
    return false;
}
} // namespace

/**
 * Read what an actor's body shows now.
 *
 * @param apActor The actor, with its 3D.
 * @param aOut The reading.
 * @return False when it has no 3D or no humanoid skeleton.
 */
bool Read(Actor* apActor, Reading& aOut) noexcept
{
    std::scoped_lock lock(s_lock);
    void* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    const Nodes* pNodes = pRoot ? NodesOf(apActor, pRoot) : nullptr;
    if (!pNodes)
        return false;

    aOut = Reading{};
    const NiTransform& cPelvis = WorldOf(pNodes->pNodes[kPelvis]);
    aOut.Pelvis = ToGlm(cPelvis.translate);
    // In the pelvis's own frame, so a body turning on the spot does not read as walking.
    const glm::mat3 cIntoPelvis = glm::transpose(ToGlm(cPelvis.rotate));
    const glm::vec3 cFeet[2] = {ToGlm(WorldOf(pNodes->pNodes[kLeftFoot]).translate), ToGlm(WorldOf(pNodes->pNodes[kRightFoot]).translate)};
    for (size_t side = 0; side < 2; ++side)
    {
        const glm::vec3 cInPelvis = cIntoPelvis * (cFeet[side] - aOut.Pelvis);
        aOut.FootX[side] = cInPelvis.x;
        aOut.FootY[side] = cInPelvis.y;
    }
    aOut.PelvisAboveFoot = aOut.Pelvis.z - std::min(cFeet[0].z, cFeet[1].z);
    if (pNodes->pNodes[kLeftThigh] && pNodes->pNodes[kLeftCalf])
    {
        const glm::vec3 cKnee = ToGlm(WorldOf(pNodes->pNodes[kLeftCalf]).translate);
        aOut.LegLength = glm::distance(ToGlm(WorldOf(pNodes->pNodes[kLeftThigh]).translate), cKnee) + glm::distance(cKnee, cFeet[0]);
    }
    aOut.RightHandHolds = HoldsSomething(pNodes->pNodes[kWeapon]);
    aOut.LeftHandHolds = HoldsSomething(pNodes->pNodes[kShield]);
    for (size_t i = kFirstSheath; i < kNodeCount && !aOut.WeaponInSheath; ++i)
        aOut.WeaponInSheath = NiRead::HoldsWeaponFirst(pNodes->pNodes[i]);
    return true;
}

/**
 * Read where an actor's neck, hands, hips and feet are now.
 *
 * @param apActor The actor, with its 3D.
 * @param aOut The joints.
 * @return False when it has no 3D or no humanoid skeleton.
 */
bool ReadJoints(Actor* apActor, BodyMark::Joints& aOut) noexcept
{
    std::scoped_lock lock(s_lock);
    void* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    const Nodes* pNodes = pRoot ? NodesOf(apActor, pRoot) : nullptr;
    if (!pNodes)
        return false;
    constexpr std::array<NodeIndex, BodyMark::kJointCount> cNodeOfJoint{kNeck, kLeftHand, kRightHand, kPelvis, kLeftFoot, kRightFoot};
    for (size_t joint = 0; joint < BodyMark::kJointCount; ++joint)
        aOut[joint] = ToGlm(WorldOf(pNodes->pNodes[cNodeOfJoint[joint]]).translate);
    return true;
}

/**
 * Drop the nodes kept for bodies not read since the last call: they unloaded or left.
 */
void ForgetUnread() noexcept
{
    std::scoped_lock lock(s_lock);
    for (auto it = s_bodies.begin(); it != s_bodies.end();)
    {
        if (!it->second.ReadSinceForget)
        {
            it = s_bodies.erase(it);
            continue;
        }
        it->second.ReadSinceForget = false;
        ++it;
    }
}

/**
 * Drop every body's nodes: a loading screen frees them.
 */
void ForgetAll() noexcept
{
    std::scoped_lock lock(s_lock);
    s_bodies.clear();
}
} // namespace ShownBody
