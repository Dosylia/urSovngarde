#pragma once

#include "Message.h"

#include <Structs/ActorPresence.h>

//! Every character this game has loaded, sent every few seconds, so the server knows which games can see each one.
struct RequestActorPresence final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestActorPresence;

    RequestActorPresence()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the moment of the report, then its characters.
     *
     * @param aWriter Where to write.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Serialization::WriteVarInt(aWriter, SampleTick);
        ActorPresences::Write(aWriter, Actors);
    }

    /**
     * Read the moment of the report, then its characters.
     *
     * @param aReader Where to read from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        SampleTick = Serialization::ReadVarInt(aReader);
        ActorPresences::Read(aReader, Actors);
    }

    bool operator==(const RequestActorPresence& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && SampleTick == acRhs.SampleTick && Actors == acRhs.Actors; }

    //! When the game took the report, on the server's clock; 0 when the sender does not say.
    //! Games report on the same marks of that clock, so their places can be compared for one moment.
    uint64_t SampleTick{};
    TiltedPhoques::Vector<ActorPresence> Actors{};
};
