#include <Structs/CurseGift.h>

#include <TiltedCore/Serialization.hpp>

/**
 * Name a curse in words, for logs and the players' messages.
 *
 * @param aKind The curse; an unknown value is named as such.
 * @return A short phrase such as "a vampire's bite".
 */
const char* CurseGiftName(const CurseGift aKind) noexcept
{
    switch (aKind)
    {
    case CurseGift::kVampireBite: return "a vampire's bite";
    case CurseGift::kVampireLordBite: return "a Vampire Lord's bite";
    case CurseGift::kWerewolfBlood: return "a werewolf's blood";
    case CurseGift::kCount: break;
    }
    return "an unknown curse";
}

/**
 * Name a step in words, for the logs.
 *
 * @param aStep The step; an unknown value is named as such.
 * @return A short phrase such as "accepted".
 */
const char* DescribeCurseGiftStep(const CurseGiftStep aStep) noexcept
{
    switch (aStep)
    {
    case CurseGiftStep::kAsk: return "asked";
    case CurseGiftStep::kAccepted: return "accepted";
    case CurseGiftStep::kDeclined: return "declined";
    case CurseGiftStep::kCannotGive: return "has none to give";
    case CurseGiftStep::kTurnedOff: return "turned off by the server's setting";
    case CurseGiftStep::kTooFar: return "too far apart";
    case CurseGiftStep::kAlreadyAsked: return "already waiting for an answer";
    case CurseGiftStep::kNotAvailable: return "nobody to ask, or no ask waiting";
    case CurseGiftStep::kCount: break;
    }
    return "an unknown step";
}

/**
 * Write the fields both curse messages carry: the other player, the curse and the step.
 *
 * @param aWriter Where the message is written.
 * @param aPlayerId Player id of the other player.
 * @param aKind The curse.
 * @param aStep The step.
 */
void WriteCurseGiftFields(TiltedPhoques::Buffer::Writer& aWriter, const uint32_t aPlayerId, const CurseGift aKind, const CurseGiftStep aStep) noexcept
{
    TiltedPhoques::Serialization::WriteVarInt(aWriter, aPlayerId);
    aWriter.WriteBits(static_cast<uint8_t>(aKind), 8);
    aWriter.WriteBits(static_cast<uint8_t>(aStep), 8);
}

/**
 * Read the fields both curse messages carry, as WriteCurseGiftFields wrote them.
 *
 * @param aReader Where the message is read from.
 * @param aPlayerId Set to the other player's id.
 * @param aKind Set to the curse; an unknown value is kept as it came, for the receiver to refuse.
 * @param aStep Set to the step; an unknown value is kept as it came, for the receiver to refuse.
 */
void ReadCurseGiftFields(TiltedPhoques::Buffer::Reader& aReader, uint32_t& aPlayerId, CurseGift& aKind, CurseGiftStep& aStep) noexcept
{
    aPlayerId = TiltedPhoques::Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    uint64_t kind = 0;
    aReader.ReadBits(kind, 8);
    aKind = static_cast<CurseGift>(kind);
    uint64_t step = 0;
    aReader.ReadBits(step, 8);
    aStep = static_cast<CurseGiftStep>(step);
}
