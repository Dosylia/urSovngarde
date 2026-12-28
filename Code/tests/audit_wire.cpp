// The sync audit's messages (RequestAuditReport, NotifyAuditAsk): records of any kind, negative numbers too.

#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <Messages/NotifyAuditAsk.h>
#include <Messages/RequestAuditReport.h>
#include <Structs/ServerSettings.h>

#include "MessageRoundTrip.h"

TEST_CASE("a report keeps its moment and every record, signs and all", "[audit]")
{
    RequestAuditReport report{};
    report.SampleTick = 987654321;
    report.Records = {AuditRecord{7, 0, 0, 0, {13250, 0}}, AuditRecord{6, 0x10001A, 2, 0, {-1, 0x9B71, 0, 0x3C}}, AuditRecord{10, 99, 5, 987650000, {}}};

    const RequestAuditReport cReceived = RoundTrip(report);
    REQUIRE(cReceived == report);
    REQUIRE(cReceived.Records[1].Numbers[0] == -1);
    REQUIRE(cReceived.Records[2].Tick == 987650000);
}

TEST_CASE("a record keeps at most eight numbers", "[audit]")
{
    RequestAuditReport report{};
    report.Records = {AuditRecord{1, 2, 3, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}}};
    const RequestAuditReport cReceived = RoundTrip(report);
    REQUIRE(cReceived.Records[0].Numbers.size() == AuditRecord::kMostNumbers);
    REQUIRE(cReceived.Records[0].Numbers.back() == 8);
}

TEST_CASE("the server's asks keep what they ask about", "[audit]")
{
    NotifyAuditAsk ask{};
    ask.Asks = {AuditRecord{6, 0x10001A, 0, 0, {}}};
    REQUIRE(RoundTrip(ask) == ask);
}

TEST_CASE("the games are told whether the server compares them, and by default it does not", "[audit]")
{
    REQUIRE_FALSE(ServerSettings{}.SyncAuditEnabled);
    for (const bool cEnabled : {false, true})
    {
        ServerSettings settings{};
        settings.SyncAuditEnabled = cEnabled;
        TiltedPhoques::Buffer buffer(32);
        TiltedPhoques::Buffer::Writer writer(&buffer);
        settings.Serialize(writer);
        TiltedPhoques::Buffer::Reader reader(&buffer);
        ServerSettings back{};
        back.Deserialize(reader);
        REQUIRE(back.SyncAuditEnabled == cEnabled);
        REQUIRE(back == settings);
    }
    ServerSettings on{};
    on.SyncAuditEnabled = true;
    REQUIRE(on != ServerSettings{});
}

TEST_CASE("a count past its limit fails the message", "[audit]")
{
    for (const uint64_t cRecords : {AuditRecords::kMost + 1, uint64_t{1}})
    {
        TiltedPhoques::Buffer buffer(64);
        TiltedPhoques::Buffer::Writer writer(&buffer);
        Serialization::WriteVarInt(writer, cRecords);
        // One record whose numbers' count is past the limit, for the second round.
        for (int i = 0; i < 4; ++i)
            Serialization::WriteVarInt(writer, 1);
        Serialization::WriteVarInt(writer, AuditRecord::kMostNumbers + 1);
        TiltedPhoques::Buffer::Reader reader(&buffer);
        TiltedPhoques::Vector<AuditRecord> records;
        DecodeGuard::t_failed = false;
        AuditRecords::Read(reader, records);
        REQUIRE(DecodeGuard::t_failed);
        DecodeGuard::t_failed = false;
    }
}

TEST_CASE("signed numbers survive their zigzag form", "[audit]")
{
    for (const int64_t cValue : {int64_t{0}, int64_t{1}, int64_t{-1}, int64_t{123456789}, int64_t{-987654321}, INT64_MAX, INT64_MIN})
        REQUIRE(AuditRecords::FromZigzag(AuditRecords::ToZigzag(cValue)) == cValue);
}
