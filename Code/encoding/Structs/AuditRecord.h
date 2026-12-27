#pragma once

#include <DecodeGuard.h>

#include <TiltedCore/Serialization.hpp>

/**
 * One thing a game tells the sync audit: a state it shows now, or an event it saw.
 * What each kind means lives outside the wire format (common/AuditKinds.h), so a new kind changes no protocol.
 */
struct AuditRecord
{
    //! Which kind of thing it is (AuditKind).
    uint16_t Kind{};
    //! Whom or what it is about: a server id, a packed GameId, 0 for the game as a whole.
    uint64_t Subject{};
    //! A second key where one subject has several things: a cell, a line's file, a slot.
    uint64_t Detail{};
    //! For an event, when it happened on the server's clock; 0 for a state, which is of the report's moment.
    uint64_t Tick{};
    //! What it is, as the kind says: at most kMostNumbers.
    TiltedPhoques::Vector<int64_t> Numbers{};

    //! The most numbers one record carries.
    static constexpr uint64_t kMostNumbers = 8;

    /**
     * Tell whether two records say the same.
     *
     * @param acRhs The other record.
     * @return True when every field is the same.
     */
    bool operator==(const AuditRecord& acRhs) const noexcept
    {
        return Kind == acRhs.Kind && Subject == acRhs.Subject && Detail == acRhs.Detail && Tick == acRhs.Tick && Numbers == acRhs.Numbers;
    }
};

namespace AuditRecords
{
//! Far above what a game reports in one go.
constexpr uint64_t kMost = 16384;

/**
 * Turn a signed number into one a varint writes short whatever its sign.
 *
 * @param aValue The number.
 * @return Its zigzag form.
 */
inline uint64_t ToZigzag(const int64_t aValue) noexcept
{
    return (static_cast<uint64_t>(aValue) << 1) ^ static_cast<uint64_t>(aValue >> 63);
}

/**
 * Turn a zigzag number back into the signed one.
 *
 * @param aValue The zigzag form.
 * @return The number.
 */
inline int64_t FromZigzag(const uint64_t aValue) noexcept
{
    return static_cast<int64_t>(aValue >> 1) ^ -static_cast<int64_t>(aValue & 1);
}

/**
 * Write a list of records; numbers past kMostNumbers are left out.
 *
 * @param aWriter Where to write.
 * @param acRecords The records.
 */
inline void Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<AuditRecord>& acRecords) noexcept
{
    Serialization::WriteVarInt(aWriter, acRecords.size());
    for (const auto& record : acRecords)
    {
        Serialization::WriteVarInt(aWriter, record.Kind);
        Serialization::WriteVarInt(aWriter, record.Subject);
        Serialization::WriteVarInt(aWriter, record.Detail);
        Serialization::WriteVarInt(aWriter, record.Tick);
        const uint64_t cCount = record.Numbers.size() < AuditRecord::kMostNumbers ? record.Numbers.size() : AuditRecord::kMostNumbers;
        Serialization::WriteVarInt(aWriter, cCount);
        for (uint64_t i = 0; i < cCount; ++i)
            Serialization::WriteVarInt(aWriter, ToZigzag(record.Numbers[static_cast<size_t>(i)]));
    }
}

/**
 * Read a list of records; a count past its limit fails the message.
 *
 * @param aReader Where to read from.
 * @param aRecords The records read.
 */
inline void Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    const auto cCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cCount, kMost))
        return;
    aRecords.resize(static_cast<size_t>(cCount));
    for (auto& record : aRecords)
    {
        record.Kind = static_cast<uint16_t>(Serialization::ReadVarInt(aReader) & 0xFFFF);
        record.Subject = Serialization::ReadVarInt(aReader);
        record.Detail = Serialization::ReadVarInt(aReader);
        record.Tick = Serialization::ReadVarInt(aReader);
        const auto cNumbers = Serialization::ReadVarInt(aReader);
        if (!DecodeGuard::Within(cNumbers, AuditRecord::kMostNumbers))
            return;
        record.Numbers.resize(static_cast<size_t>(cNumbers));
        for (auto& number : record.Numbers)
            number = FromZigzag(Serialization::ReadVarInt(aReader));
    }
}
} // namespace AuditRecords
