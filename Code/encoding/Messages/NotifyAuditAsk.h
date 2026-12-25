#pragma once

#include "Message.h"

#include <Structs/AuditRecord.h>

//! The sync audit asks a game for more about some of its records: the full list behind a digest that differed, or a kind to start reporting.
//! Each record names the kind, subject and detail asked about; a game leaves kinds it does not know alone.
struct NotifyAuditAsk final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyAuditAsk;

    NotifyAuditAsk()
        : ServerMessage(Opcode)
    {
    }

    /**
     * Write what is asked.
     *
     * @param aWriter Where to write.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { AuditRecords::Write(aWriter, Asks); }

    /**
     * Read what is asked.
     *
     * @param aReader Where to read from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        AuditRecords::Read(aReader, Asks);
    }

    bool operator==(const NotifyAuditAsk& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Asks == acRhs.Asks; }

    TiltedPhoques::Vector<AuditRecord> Asks{};
};
