#include <Structs/QuestAliasKey.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

// Whether both keys name the same alias of the same quest.
bool QuestAliasKey::operator==(const QuestAliasKey& acRhs) const noexcept
{
    return QuestId == acRhs.QuestId && AliasId == acRhs.AliasId;
}

// Whether an alias is named at all.
bool QuestAliasKey::IsSet() const noexcept
{
    return static_cast<bool>(QuestId);
}

// Writes the quest id, and the alias id only when a quest is named.
void QuestAliasKey::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    QuestId.Serialize(aWriter);
    if (IsSet())
        Serialization::WriteVarInt(aWriter, AliasId);
}

// Reads what Serialize wrote.
void QuestAliasKey::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    QuestId.Deserialize(aReader);
    AliasId = IsSet() ? Serialization::ReadVarInt(aReader) & 0xFFFFFFFF : 0;
}
