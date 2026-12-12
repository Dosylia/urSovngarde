#pragma once

#include <Structs/QuestAliasKey.h>

struct World;
struct Actor;
struct CharacterSpawnRequest;

//! A quest that creates an actor for an alias as it starts creates one in each game that starts it: the intro's Headsman,
//! Priestess and Thalmor, made once by every player's own game. A party member's own actor is hidden behind the
//! leader's (QuestTwinRule), as a ghost (CopyRegistry), so everybody sees one.
namespace QuestTwins
{
/**
 * Read the quest alias that created a temporary actor in this game, for its announcement.
 * Only an alias filled by "create a reference", of a quest that is synced, that still holds this actor.
 *
 * @param aWorld The world, for the server's ids.
 * @param apActor The actor.
 * @return The key, or an empty one.
 */
[[nodiscard]] QuestAliasKey KeyOf(World& aWorld, const Actor* apActor) noexcept;

/**
 * Note a character the server sent with the quest alias that created it in its maker's game.
 *
 * @param acMessage The spawn message.
 */
void Note(const CharacterSpawnRequest& acMessage) noexcept;

//! One of this game's own actors to hide behind another game's actor for the same quest alias.
struct GiveWay
{
    uint32_t OwnFormId{};
    uint32_t TwinFormId{};
    uint32_t TwinServerId{};
};

//! What the two-second check found.
struct Changes
{
    //! Own actors to hide behind the leader's.
    TiltedPhoques::Vector<GiveWay> GiveWays;
    //! Own actors hidden before that are to be shown again: the party or its leader changed, so this game's quest leads now or is its own.
    TiltedPhoques::Vector<uint32_t> TakeBacks;
};

/**
 * Find this game's own actors that give way to the leader's (QuestTwinRule::GivesWay), and those hidden that no longer do.
 * Called every two seconds.
 *
 * @param aWorld The world.
 * @return What to hide and what to show again.
 */
[[nodiscard]] Changes FindChanges(World& aWorld) noexcept;

/**
 * Note that this game's own actor now hides behind the other game's.
 *
 * @param acGiveWay The actor and its twin.
 */
void NoteGaveWay(const GiveWay& acGiveWay) noexcept;

/**
 * Say which ghost stays switched off as the character with that server id leaves the server.
 * Only when its own game deleted it, as a quest's script does: this game's own quest switched its actor off too, while it was hidden.
 * Forgets the character's note either way.
 *
 * @param aServerId The character's server id.
 * @param aDeletedByOwner True when the game that ran it deleted it (NotifyRemoveCharacter::DeletedByOwner).
 * @return The ghost to leave switched off, or 0 to let it come back as usual.
 */
[[nodiscard]] uint32_t GhostLeftOffWhenGone(uint32_t aServerId, bool aDeletedByOwner) noexcept;

/**
 * Forget an own actor the game freed: a temporary id is given to another actor soon after, which must not be taken for a ghost.
 *
 * @param aFormId The actor's form id.
 * @return True when it was one of this game's own hidden actors.
 */
bool ForgetFreedActor(uint32_t aFormId) noexcept;

//! Forget every noted character and hidden actor, on disconnect.
void Forget() noexcept;
} // namespace QuestTwins
