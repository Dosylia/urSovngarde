#pragma once

#include "Message.h"

#include <Structs/GameId.h>

//! Where a piece of a puzzle (a pillar or its gate, a claw door's ring or lock) stands for everyone; a game that has it elsewhere turns it there.
struct NotifyTurningPiece final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTurningPiece;

    NotifyTurningPiece()
        : ServerMessage(Opcode)
    {
    }

    /**
     * Write where the piece stands.
     *
     * @param aWriter Where to write.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Id.Serialize(aWriter);
        aWriter.WriteBits(Position, 8);
    }

    /**
     * Read where the piece stands.
     *
     * @param aReader Where to read from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        Id.Deserialize(aReader);
        uint64_t position = 0;
        aReader.ReadBits(position, 8);
        Position = position & 0xFF;
    }

    bool operator==(const NotifyTurningPiece& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Id == acRhs.Id && Position == acRhs.Position; }

    GameId Id{};
    //! 1 to 3 (TurningPiecePosition).
    uint8_t Position{};
};
