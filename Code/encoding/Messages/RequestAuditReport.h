#pragma once

#include "Message.h"

#include <Structs/AuditRecord.h>

//! What this game shows and saw, for the sync audit: its states at one mark of the server's clock, and its events since the last report.
struct RequestAuditReport final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestAuditReport;

    RequestAuditReport()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the moment of the report, then its records.
     *
     * @param aWriter Where to write.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Serialization::WriteVarInt(aWriter, SampleTick);
        AuditRecords::Write(aWriter, Records);
    }

    /**
     * Read the moment of the report, then its records.
     *
     * @param aReader Where to read from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        SampleTick = Serialization::ReadVarInt(aReader);
        AuditRecords::Read(aReader, Records);
    }

    bool operator==(const RequestAuditReport& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && SampleTick == acRhs.SampleTick && Records == acRhs.Records; }

    //! When the game took its states, on the server's clock; games report on the same marks of that clock.
    uint64_t SampleTick{};
    TiltedPhoques::Vector<AuditRecord> Records{};
};
