#include <Structs/ActorValues.h>
#include <DecodeGuard.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

bool ActorValues::operator==(const ActorValues& acRhs) const noexcept
{
    return ActorValuesList == acRhs.ActorValuesList;
}

bool ActorValues::operator!=(const ActorValues& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void ActorValues::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ActorValuesList.size());
    for (auto& value : ActorValuesList)
    {
        Serialization::WriteVarInt(aWriter, value.first);
        Serialization::WriteFloat(aWriter, value.second);
    }

    Serialization::WriteVarInt(aWriter, ActorMaxValuesList.size());
    for (auto& value : ActorMaxValuesList)
    {
        Serialization::WriteVarInt(aWriter, value.first);
        Serialization::WriteFloat(aWriter, value.second);
    }
}

void ActorValues::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    const uint64_t cCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cCount, DecodeGuard::kMostListEntries))
        return;
    for (uint64_t i = 0; i < cCount; i++)
    {
        auto key = Serialization::ReadVarInt(aReader);
        auto value = Serialization::ReadFloat(aReader);
        ActorValuesList.insert({key, value});
    }

    const uint64_t cMaxCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cMaxCount, DecodeGuard::kMostListEntries))
        return;
    for (uint64_t i = 0; i < cMaxCount; i++)
    {
        auto key = Serialization::ReadVarInt(aReader);
        auto value = Serialization::ReadFloat(aReader);
        ActorMaxValuesList.insert({key, value});
    }
}
