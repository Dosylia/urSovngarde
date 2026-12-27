#pragma once

#include <DecodeGuard.h>

#include <TiltedCore/Serialization.hpp>

#include <glm/vec3.hpp>

//! How a game has a character loaded.
enum class ActorPresenceKind : uint8_t
{
    Own,     //!< this game runs it
    Copy,    //!< a copy of its owner's
    StandIn, //!< a copy standing in for this game's own reference, which rolled as another kind
};

//! A character with a server id that a game has loaded, with its 3D.
struct ActorPresence
{
    uint32_t ServerId{};
    ActorPresenceKind Kind{ActorPresenceKind::Own};
    bool Dead{};
    //! Whom the character fights here, by server id; 0 when it fights nobody or is not this game's own.
    uint32_t CombatTarget{};
    //! Whether Position and Health hold what this game shows; a sender that does not know them leaves this false.
    bool Measured{};
    //! Where the character stands in this game.
    glm::vec3 Position{};
    //! Its health in this game.
    float Health{};

    bool operator==(const ActorPresence& acRhs) const noexcept
    {
        return ServerId == acRhs.ServerId && Kind == acRhs.Kind && Dead == acRhs.Dead && CombatTarget == acRhs.CombatTarget && Measured == acRhs.Measured &&
               Position == acRhs.Position && Health == acRhs.Health;
    }
};

namespace ActorPresences
{
//! Far above what one game's loaded cells hold.
constexpr uint64_t kMax = 4096;

/**
 * Write a game's list of loaded characters; place and health only for an entry that holds them.
 *
 * @param aWriter Where to write.
 * @param acActors The characters.
 */
inline void Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<ActorPresence>& acActors) noexcept
{
    Serialization::WriteVarInt(aWriter, acActors.size());
    for (const auto& actor : acActors)
    {
        Serialization::WriteVarInt(aWriter, actor.ServerId);
        aWriter.WriteBits(static_cast<uint8_t>(actor.Kind), 2);
        Serialization::WriteBool(aWriter, actor.Dead);
        Serialization::WriteVarInt(aWriter, actor.CombatTarget);
        Serialization::WriteBool(aWriter, actor.Measured);
        if (!actor.Measured)
            continue;
        Serialization::WriteFloat(aWriter, actor.Position.x);
        Serialization::WriteFloat(aWriter, actor.Position.y);
        Serialization::WriteFloat(aWriter, actor.Position.z);
        Serialization::WriteFloat(aWriter, actor.Health);
    }
}

/**
 * Read a game's list of loaded characters; a count past kMax leaves the list empty.
 *
 * @param aReader Where to read from.
 * @param aActors The characters read.
 */
inline void Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<ActorPresence>& aActors) noexcept
{
    const auto cCount = Serialization::ReadVarInt(aReader);
    if (!DecodeGuard::Within(cCount, kMax))
        return;
    aActors.resize(static_cast<size_t>(cCount));
    for (auto& actor : aActors)
    {
        actor.ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        uint64_t kind{};
        aReader.ReadBits(kind, 2);
        actor.Kind = static_cast<ActorPresenceKind>(kind);
        actor.Dead = Serialization::ReadBool(aReader);
        actor.CombatTarget = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        actor.Measured = Serialization::ReadBool(aReader);
        if (!actor.Measured)
            continue;
        actor.Position.x = Serialization::ReadFloat(aReader);
        actor.Position.y = Serialization::ReadFloat(aReader);
        actor.Position.z = Serialization::ReadFloat(aReader);
        actor.Health = Serialization::ReadFloat(aReader);
    }
}
} // namespace ActorPresences
