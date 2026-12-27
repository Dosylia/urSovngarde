#include <Structs/Factions.h>
#include <TiltedCore/Serialization.hpp>
#include <DecodeGuard.h>

using TiltedPhoques::Serialization;

bool Factions::operator==(const Factions& acRhs) const noexcept
{
    return NpcFactions == acRhs.NpcFactions && ExtraFactions == acRhs.ExtraFactions;
}

bool Factions::operator!=(const Factions& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void Factions::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    // Limit the number of factions to send
    Serialization::WriteVarInt(aWriter, NpcFactions.size() & 0x1FF);

    for (auto& entry : NpcFactions)
    {
        entry.Serialize(aWriter);
    }

    Serialization::WriteVarInt(aWriter, ExtraFactions.size() & 0x1FF);

    for (auto& entry : ExtraFactions)
    {
        entry.Serialize(aWriter);
    }
}

void Factions::Deserialize(TiltedPhoques::Buffer::Reader& aReader)
{
    const uint64_t cNpcCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cNpcCount, 0x1FF))
        return;

    NpcFactions.resize(cNpcCount);
    for (auto& entry : NpcFactions)
    {
        entry.Deserialize(aReader);
    }

    const uint64_t cExtraCount = Serialization::ReadVarInt(aReader) & 0x1FF;
    ExtraFactions.resize(cExtraCount);
    for (auto& entry : ExtraFactions)
    {
        entry.Deserialize(aReader);
    }
}
