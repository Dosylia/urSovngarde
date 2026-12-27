#pragma once

#include "ByteEnum.h"
#include "Message.h"

#include <Structs/GameId.h>

//! Where a piece of a puzzle (a pillar or its gate, a claw door's ring or lock) stands in the sender's game.
struct RequestTurningPiece final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestTurningPiece;

    //! Why it is sent.
    enum class Reason : uint8_t
    {
        Decided,  // the sender's game decided it: every game follows
        Found,    // as found on coming in: the server keeps it, or tells the sender where it stands instead (TurningPieceRecord)
        Asked,    // the same, but nothing is kept of a piece the server does not know: a gate that may belong to no puzzle
        Forgotten // a gate no longer stands where the server has it, moved by something else than a player: the server no longer says where it stands
    };

    RequestTurningPiece()
        : ClientMessage(Opcode)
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
        CellId.Serialize(aWriter);
        aWriter.WriteBits(Position, 8);
        ByteEnum::Write(aWriter, Why);
    }

    /**
     * Read where the piece stands.
     *
     * @param aReader Where to read from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Id.Deserialize(aReader);
        CellId.Deserialize(aReader);
        uint64_t position = 0;
        aReader.ReadBits(position, 8);
        Position = position & 0xFF;
        Why = ByteEnum::Read<Reason>(aReader);
    }

    bool operator==(const RequestTurningPiece& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Id == acRhs.Id && CellId == acRhs.CellId && Position == acRhs.Position && Why == acRhs.Why;
    }

    GameId Id{};
    GameId CellId{};
    //! 1 to 3 (TurningPiecePosition); for a forgotten one where it last stood for everyone.
    uint8_t Position{};
    Reason Why{Reason::Asked};
};
