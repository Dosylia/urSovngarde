#include <Messages/RequestOwnershipClaim.h>

void RequestOwnershipClaim::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ServerId);
    Serialization::WriteVarInt(aWriter, ExpectedOwnershipEpoch);
    Serialization::WriteBool(aWriter, Follower);
    Serialization::WriteBool(aWriter, KillingBlow);
    Serialization::WriteBool(aWriter, Held);
}

void RequestOwnershipClaim::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    ExpectedOwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Follower = Serialization::ReadBool(aReader);
    KillingBlow = Serialization::ReadBool(aReader);
    Held = Serialization::ReadBool(aReader);
}
