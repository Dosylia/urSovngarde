#include <TiltedOnlinePCH.h>

#include <NetImmerse/NiAVObject.h>
#include <Misc/BSFixedString.h>

/**
 * Find the part of this name in the 3D below this node, this node included, as the game looks a part up.
 *
 * @param acName The part's name.
 * @return The part; null when there is none.
 */
NiAVObject* NiAVObject::FindByName(const BSFixedString& acName) noexcept
{
    using TGetObjectByName = NiAVObject*(NiAVObject*, const char* const*, char);
    POINTER_SKYRIMSE(TGetObjectByName, GetObjectByName, 76207, 76207);
    return GetObjectByName(this, &acName.data, 1);
}
