#include <Messages/RequestSceneActionDone.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the scene and the action.
 *
 * @param aWriter Where the message goes.
 */
void RequestSceneActionDone::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    SceneId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, ActionIndex);
}

/**
 * Read the scene and the action.
 *
 * @param aReader Where the message comes from.
 */
void RequestSceneActionDone::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    SceneId.Deserialize(aReader);
    ActionIndex = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
}
