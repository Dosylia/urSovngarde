#pragma once

#include <Messages/RequestTurningPiece.h>
#include <Services/TurningPieceRules.h>

#include <chrono>
#include <optional>
#include <vector>

struct World;
struct TransportService;
struct ActivateEvent;
struct CellChangeEvent;
struct DisconnectedEvent;
struct NotifyTurningPiece;
struct TESObjectREFR;
struct UpdateEvent;

/**
 * Keeps the pieces of a puzzle (its pillars and gate, a claw door's rings and lock) standing the same in every game.
 * Each game runs their scripts itself, so a piece another save left elsewhere, or a use made while it turned, would set two games apart for good.
 * So the server keeps where each stands (ObjectService): the game that decides it (TurningPieceRules::IsDecidedHere) tells it, and the others follow.
 * A game follows by using the piece itself, so its own scripts turn it and count what is solved.
 * Gates of the same script also hang on traps and quests, so one is shared only once a player's use moved it, of the puzzle or of a chain it hangs on.
 */
class TurningPieceService
{
public:
    /**
     * Watch the uses of objects, this player's cell and what the server says.
     *
     * @param aWorld The client's world.
     * @param aDispatcher Where the events come from.
     * @param aTransport The connection to the server.
     */
    TurningPieceService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport);

    /**
     * How a piece stands here.
     */
    struct Standing
    {
        uint32_t FormId{};
        uint8_t Position{};
        bool Shared{}; // it is kept the same in every game; a gate the puzzle never moved is not
    };
    /**
     * List how the pieces of this player's cell stand, as last looked at; a turning one is left out.
     *
     * @return Each piece.
     */
    [[nodiscard]] std::vector<Standing> PiecesStandingHere() const noexcept;

    /**
     * A save was loaded: no use made before it counts any more.
     */
    void OnGameLoaded() noexcept;

private:
    using TimePoint = std::chrono::steady_clock::time_point;

    /**
     * What is known of a piece loaded here.
     */
    struct Piece
    {
        TurningPieceRules::Kind Kind{};
        uint8_t Shared{}; // where the other games have it, as last told or heard; none for a gate until then, as it may belong to no puzzle
        uint32_t TurnsLeft{}; // how often it is still moved to follow them
        bool Moved{}; // it was seen moving here since its last use, and since another game had it elsewhere
        bool Heard{}; // the other games said where it stands, and it has not stood there here since
        bool ToldHere{}; // what the other games have was last told by this game
        std::optional<TimePoint> UsedAt{}; // when the use of this game's own actor reaches it (Facts::SinceUse), until that was told
        std::optional<TimePoint> FollowAt{}; // when it is moved next, while it stands elsewhere here
        uint8_t Here{}; // where it was last seen here
        uint8_t LastStood{}; // the last position it was seen standing in here
        std::optional<TimePoint> MovingSince{}; // since when it is seen moving here
        bool ToShow{}; // it is yet to be shown where it stands (ShowWhereItStands), once its script stands there
        /**
         * A ring's wheel on its way to a position.
         */
        struct WheelTurn
        {
            float Angle{}; // how far it is turned now, in degrees
            float To{};    // how far it is turned at that position
        };
        std::optional<WheelTurn> Wheel{}; // while TurnWheels turns it

        /**
         * Take in where it is seen now: it moved when it is moving, or stands elsewhere than when last seen, as a pillar turns quicker than it is looked at.
         *
         * @param aHere Where it is now.
         */
        void SeenAt(const uint8_t aHere) noexcept
        {
            Moved = Moved || aHere == TurningPieceRules::kMoving || aHere != Here;
            Here = aHere;
            if (TurningPiecePosition::IsValid(aHere))
                LastStood = aHere;
        }
    };

    /**
     * Forget everything of this session.
     */
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    /**
     * This player came into a cell, or loaded a save: its pieces are looked at afresh once their scripts have set them.
     * One just used is kept, as the others are still to be told of it.
     */
    void OnCellChange(const CellChangeEvent&) noexcept;
    /**
     * An object was used here: when one of this game's own actors did, this game decides where the pieces it moves come to stand.
     * Those are the object itself, each piece the game passes its use on to, and for a pillar or a lever the puzzle's gates.
     *
     * @param acEvent The object and who used it.
     */
    void OnActivate(const ActivateEvent& acEvent) noexcept;
    /**
     * The server says where a piece stands in the other games.
     *
     * @param acMessage The piece and where it stands.
     */
    void OnNotifyTurningPiece(const NotifyTurningPiece& acMessage) noexcept;
    /**
     * Four times a second: look at the cell just entered, and tell of each piece decided here or bring it to where the others have it.
     */
    void OnUpdate(const UpdateEvent&) noexcept;

    /**
     * Take note of a piece not known yet, which stands here as the other games have it until they say otherwise.
     *
     * @param aFormId The piece's form id.
     * @param aKind What kind it is.
     * @param aHere Where it stands here; the piece is left out when that is no piece's.
     * @return True when it was not known.
     */
    bool AddPiece(uint32_t aFormId, TurningPieceRules::Kind aKind, uint8_t aHere) noexcept;
    /**
     * Every ten seconds, find the pieces of this player's cell, and tell the server where each stands that is not known yet.
     * A gate counts only in a cell with a puzzle, and is only asked about, as it may be none of the puzzle's.
     */
    void FindPiecesOfCell() noexcept;
    /**
     * Carry out what TurningPieceRules::Decide says about a piece.
     *
     * @param aObject The piece.
     * @param aPiece What is known of it.
     * @param aHere Where it stands here.
     */
    void Settle(TESObjectREFR& aObject, Piece& aPiece, uint8_t aHere) noexcept;
    /**
     * Make a pillar or ring that a hand turns (Interactive Activators VR) look as its script stands now.
     * That mod keeps a ring's own animations from its wheel, so without this only the player who turned a ring would see it turn.
     * Only once the script stands there: a wheel that comes to stand on another symbol than its script is a turn by this player to that mod, and it uses the ring.
     *
     * @param aObject The pillar or ring.
     * @param aPiece What is known of it.
     */
    static void ShowWhereItStands(TESObjectREFR& aObject, Piece& aPiece) noexcept;
    /**
     * Every frame, turn the wheels of the rings that ShowWhereItStands started a little further.
     *
     * @param aSeconds How long the last frame took.
     */
    void TurnWheels(float aSeconds) noexcept;
    /**
     * Put each wheel that TurnWheels still turns straight to where its ring's script stands.
     * Interactive Activators VR takes a ring whose wheel stops between two symbols for one being turned, and then no other game turns it any more.
     */
    void FinishWheels() const noexcept;
    /**
     * Put a pillar or ring that was left between two positions here back to the one it last stood in, once the other games have it elsewhere.
     * What its script counts as solved is still for that position, so it follows the other games from there.
     *
     * @param aObject The piece, seen moving now.
     * @param aPiece What is known of it.
     */
    void PutBackIfLeftBetween(TESObjectREFR& aObject, Piece& aPiece) const noexcept;
    /**
     * Tell where a piece stands for everyone from now on, as this game decided it.
     *
     * @param acObject The piece.
     * @param aPiece What is known of it.
     * @param aPosition Where it stands.
     */
    void Tell(const TESObjectREFR& acObject, Piece& aPiece, uint8_t aPosition) const noexcept;
    /**
     * Move a piece once to follow the other games.
     * What it and the pieces its use is passed on to do now is the other games' doing, so an earlier use here no longer decides where they stand.
     *
     * @param aObject The piece.
     * @param aPiece What is known of it.
     */
    void Follow(TESObjectREFR& aObject, Piece& aPiece) noexcept;
    /**
     * Check if a pillar or a ring that moves this piece too is still being brought to where the other games have it.
     * Any of them may move a gate or free a lock, and a pillar passes its use on to those that hang on it, so these follow after it.
     *
     * @param acObject The piece.
     * @param aKind What kind it is.
     * @return True while one stands elsewhere here and still has turns left.
     */
    [[nodiscard]] bool WaitsForOthers(const TESObjectREFR& acObject, TurningPieceRules::Kind aKind) const noexcept;
    /**
     * Send where a piece stands.
     *
     * @param acPiece The piece.
     * @param aPosition Its position, 1 to 3: here, or for one no longer shared where it last stood for everyone.
     * @param aWhy Why it is sent.
     */
    void SendPosition(const TESObjectREFR& acPiece, uint8_t aPosition, RequestTurningPiece::Reason aWhy) const noexcept;

    World& m_world;
    TransportService& m_transport;

    // The pieces loaded here, by form id.
    Map<uint32_t, Piece> m_pieces;

    // When the cell this player is in is looked at next; unset until one is entered.
    std::optional<TimePoint> m_lookAtCellAt;
    TimePoint m_nextUpdateAt{};
    TimePoint m_lastFrameAt{};
    // When the next pillar or ring may be turned to follow the other games, one at a time.
    TimePoint m_nextTurnAt{};

    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_cellChangeConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_updateConnection;
};
