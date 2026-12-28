#pragma once

#include <Structs/TurningPiecePosition.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

/**
 * The pieces of a puzzle: its pillars, a claw door's rings and lock, and the gate its lever opens.
 * Pure, so the unit tests check it (Code/tests/turning_pieces.cpp).
 */
namespace TurningPieceRules
{
/** What kind of piece a script makes of the object it is on. */
enum class Kind : uint8_t
{
    None,     // no piece of a puzzle
    Pillar,   // a pillar, which each use turns to its next position of three, or the lever of its puzzle, which stands in none
    Ring,     // a claw door's ring, which turns as a pillar does
    ClawLock, // a claw door's lock: only a player with the claw opens it, and it is never shut again
    Gate      // a gate: pillars and their lever open or shut it, but others of its kind hang on traps and quests
};

/** Where an object stands: one of the three positions, or one of these. */
constexpr uint8_t kNoPiece = 0;
constexpr uint8_t kMoving = 0xFF;

/** The state a piece's script is in while it moves. */
constexpr const char* kMovingState = "busy";

/** The two positions of a lock and of a gate. */
constexpr uint8_t kShut = 1;
constexpr uint8_t kOpened = 2;

/** A use is told no sooner: until its script starts, the piece still reads as it stood before. */
constexpr std::chrono::milliseconds kUseStarts{500};
/** A piece not seen moving this long after a use is not moved by it any more: a gate, which its lever or a pillar moves within a second, and any other. */
constexpr std::chrono::milliseconds kGateMovesWithin{4000};
constexpr std::chrono::milliseconds kPieceMovesWithin{1500};
/** A piece still not at rest somewhere new this long after a use was not moved by it. */
constexpr std::chrono::milliseconds kUseOver{15000};
/** No turn takes this long: a pillar or ring that still moves then was left between two positions. */
constexpr std::chrono::milliseconds kTurnOver{10000};

/** What a game does about a piece. */
enum class Step : uint8_t
{
    Nothing,
    Tell,   // this game decided where it stands: the other games follow
    Follow, // it stands elsewhere in the other games: moved here until it stands there too
    Forget  // something other than the puzzle moved this gate, such as a trap: where it last stood no longer counts
};

/** What is known of a piece when deciding about it. */
struct Facts
{
    Kind PieceKind = Kind::None;
    uint8_t Here = kNoPiece;   // where it stands here
    uint8_t Shared = kNoPiece; // where the other games have it, as last told or heard; none for a gate until then, as it may belong to no puzzle
    // How long ago one of this game's own actors used it, or an object that passes its use on to it, and for a gate the puzzle's lever or a pillar.
    // Below zero while the use is still on its way to it; none once that was told, or when none did.
    std::optional<std::chrono::milliseconds> SinceUse{};
    bool Moved = false;     // it was seen moving here since its last use, and since another game had it elsewhere
    bool Heard = false;     // the other games said where it stands, and it has not stood there here since
    bool FollowDue = false; // it has stood elsewhere here for so long that no word on it is still on its way
    bool ToldHere = false;  // what the other games have was last told by this game
};

/**
 * Turn a script's name or state to lower case: Papyrus does not tell upper from lower.
 *
 * @param aName The name.
 * @return The name in lower case.
 */
[[nodiscard]] inline std::string LowerCase(const std::string_view aName) noexcept
{
    std::string name(aName);
    std::transform(name.begin(), name.end(), name.begin(), [](const unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    return name;
}

/**
 * Tell a piece by its script.
 * The scripts of pillars and of their levers have the word in their name, but for a few.
 * Other scripts also count positions, but more than three.
 *
 * @param aScript The script's name.
 * @return The kind of piece; None for any other script.
 */
[[nodiscard]] inline Kind KindOf(const std::string_view aScript) noexcept
{
    const std::string script = LowerCase(aScript);
    if (script == "hallofstorieskeyholescript")
        return Kind::ClawLock;
    if (script == "hallofstoriesdiskscript")
        return Kind::Ring;
    if (script == "default2stateactivator")
        return Kind::Gate;
    constexpr std::string_view cOtherPillars[]{"dunshroudhearthspinner", "dunshroudhearthspinnerpuzzlecontroller", "dunskuldafnpuzzlecontrolscript"};
    const bool cPillar = script.find("pillar") != std::string::npos || std::find(std::begin(cOtherPillars), std::end(cOtherPillars), script) != std::end(cOtherPillars);
    return cPillar ? Kind::Pillar : Kind::None;
}

/**
 * Read where a pillar, a ring or a lock stands from its script's state.
 * The pillars and rings name theirs position01 to position03, and a lock is done once opened; all are busy while they move.
 *
 * @param aKind The kind of piece; a gate's script does not say where it stands.
 * @param aState The state's name.
 * @return Its position; kMoving while it moves; kNoPiece when the state is none of a piece's.
 */
[[nodiscard]] inline uint8_t Read(const Kind aKind, const std::string_view aState) noexcept
{
    constexpr std::string_view cPosition = "position0";
    const std::string state = LowerCase(aState);
    if (aKind == Kind::None)
        return kNoPiece;
    if (state == kMovingState)
        return kMoving;
    if (aKind == Kind::ClawLock)
        return state == "done" ? kOpened : kShut;
    if (aKind == Kind::Gate || state.size() != cPosition.size() + 1 || !state.starts_with(cPosition))
        return kNoPiece;
    const uint8_t cNumber = static_cast<uint8_t>(state.back() - '0');
    return TurningPiecePosition::IsValid(cNumber) ? cNumber : kNoPiece;
}

/**
 * Name the state a pillar's or a ring's script is in while it stands in a position, as Read reads it.
 *
 * @param aPosition The position, 1 to 3.
 * @return The state's name.
 */
[[nodiscard]] constexpr const char* StateOf(const uint8_t aPosition) noexcept
{
    constexpr const char* cStates[]{"position01", "position02", "position03"};
    return cStates[aPosition - 1];
}

/**
 * Tell how far a ring is turned when it shows a position's symbol, as its animations turn it.
 *
 * @param aPosition The position, 1 to 3.
 * @param aLargest Whether it is the outermost ring, whose symbols are spaced a little wider.
 * @return The angle in degrees.
 */
[[nodiscard]] constexpr float RingAngle(const uint8_t aPosition, const bool aLargest) noexcept
{
    constexpr float cLargest[]{0.f, 119.f, 242.f};
    constexpr float cOthers[]{0.f, 112.f, 235.f};
    return (aLargest ? cLargest : cOthers)[aPosition - 1];
}

/**
 * Turn a step towards an angle, by the shorter way round.
 *
 * @param aFrom The angle now, in degrees.
 * @param aTo The angle to turn to.
 * @param aMost How far it turns at most.
 * @return The next angle: the one it turns to once that is near enough.
 */
[[nodiscard]] inline float TurnTowards(const float aFrom, const float aTo, const float aMost) noexcept
{
    const float cLeft = std::remainder(aTo - aFrom, 360.f);
    return std::abs(cLeft) <= aMost ? aTo : aFrom + std::copysign(aMost, cLeft);
}

/**
 * Check if a piece is one that uses turn round its three positions.
 *
 * @param aKind What kind it is.
 * @return True for a pillar and a ring.
 */
[[nodiscard]] constexpr bool IsTurning(const Kind aKind) noexcept
{
    return aKind == Kind::Pillar || aKind == Kind::Ring;
}

/**
 * Check if a pillar or ring was left between two positions, and is to go back to the last one so that it can follow the other games.
 * With Interactive Activators VR a hand turns these, and can let go of one anywhere; its script then stays busy and takes no use.
 * Until another game says where it stands it is left alone, as the player here may still be turning it.
 *
 * @param aKind What kind it is.
 * @param aLastStood The position it last stood in here; none when it was not seen in one.
 * @param aHeard Whether the other games said where it stands, and it has not stood there here since.
 * @param aMovingFor How long it has been moving.
 * @return True when it is to go back.
 */
[[nodiscard]] constexpr bool IsLeftBetween(const Kind aKind, const uint8_t aLastStood, const bool aHeard, const std::chrono::milliseconds aMovingFor) noexcept
{
    return IsTurning(aKind) && TurningPiecePosition::IsValid(aLastStood) && aHeard && aMovingFor >= kTurnOver;
}

/**
 * Tell how long after a use a piece may still start to move.
 *
 * @param aKind The kind of piece.
 * @return That time.
 */
[[nodiscard]] constexpr std::chrono::milliseconds MovesWithin(const Kind aKind) noexcept
{
    return aKind == Kind::Gate ? kGateMovesWithin : kPieceMovesWithin;
}

/**
 * Check if this game decides where a piece stands, and the others follow.
 * That is the game whose own actor used it, once it moved.
 * A pillar can turn, and be seen where it came to stand, before its use is heard of here, and then seems not to have moved.
 * So after a while it counts as it stands, unless another game has said something newer.
 * A lock is never shut again, so any game that sees it open decides that, whatever opened it: one claw can open several doors.
 * A gate is told even when it stands as the other games last had it, as the same use may have moved theirs.
 * For that a gate known to be the puzzle's need not have moved, while any other counts only once the puzzle moved it.
 *
 * @param acPiece What is known of the piece.
 * @return True when the other games are to be told where it stands here.
 */
[[nodiscard]] constexpr bool IsDecidedHere(const Facts& acPiece) noexcept
{
    if (acPiece.PieceKind == Kind::ClawLock)
        return acPiece.Moved && acPiece.Here == kOpened && acPiece.Shared != kOpened;
    if (!acPiece.SinceUse || *acPiece.SinceUse < kUseStarts || *acPiece.SinceUse >= kUseOver)
        return false;
    const bool cStaysNow = acPiece.Shared != kNoPiece && !acPiece.Heard && *acPiece.SinceUse >= MovesWithin(acPiece.PieceKind);
    return (acPiece.Moved || cStaysNow) && (acPiece.PieceKind == Kind::Gate || acPiece.Here != acPiece.Shared);
}

/**
 * Check if a piece was used so lately that it may still start to move.
 *
 * @param acPiece What is known of the piece.
 * @return True until the use would have moved it.
 */
[[nodiscard]] constexpr bool IsAboutToMove(const Facts& acPiece) noexcept
{
    return acPiece.SinceUse && *acPiece.SinceUse < MovesWithin(acPiece.PieceKind);
}

/**
 * Decide what this game does about a piece now.
 * An opened lock cannot be shut again, and a gate moves only on another game's word.
 * A gate moved by something else, such as a trap, is told on by the game that last told it, or it would stay shut in the others; for any other game it is forgotten.
 *
 * @param acPiece What is known of the piece.
 * @return What to do; nothing while it moves.
 */
[[nodiscard]] constexpr Step Decide(const Facts& acPiece) noexcept
{
    if (!TurningPiecePosition::IsValid(acPiece.Here))
        return Step::Nothing;
    if (IsDecidedHere(acPiece))
        return Step::Tell;
    const bool cStaysOpen = acPiece.PieceKind == Kind::ClawLock && acPiece.Here == kOpened;
    if (acPiece.Here == acPiece.Shared || cStaysOpen || !acPiece.FollowDue || IsAboutToMove(acPiece))
        return Step::Nothing;
    if (acPiece.PieceKind == Kind::Gate && !acPiece.Heard)
        return acPiece.Shared == kNoPiece ? Step::Nothing : acPiece.ToldHere ? Step::Tell : Step::Forget;
    return Step::Follow;
}
} // namespace TurningPieceRules
