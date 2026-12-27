#pragma once

#include <Structs/GameId.h>

//! The quest alias that made a temporary actor ("create a reference" when the quest starts), the same in every game.
//! Each game that starts such a quest makes its own actor for that alias, so the key tells which of them are one.
struct QuestAliasKey
{
    //! Whether both keys name the same alias of the same quest.
    bool operator==(const QuestAliasKey& acRhs) const noexcept;

    //! Whether an alias is named at all.
    [[nodiscard]] bool IsSet() const noexcept;

    //! Writes the quest id, and the alias id only when a quest is named.
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    //! Reads what Serialize wrote.
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    GameId QuestId{};
    uint32_t AliasId{};
};
