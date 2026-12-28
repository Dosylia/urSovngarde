#include <Services/TurningPieceService.h>
#include <Services/TransportService.h>

#include <World.h>
#include <Events/ActivateEvent.h>
#include <Events/CellChangeEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyTurningPiece.h>

#include <ExtraData/ExtraActivateRef.h>
#include <Forms/TESObjectCELL.h>
#include <Games/ActorExtension.h>
#include <Games/Skyrim/VR/VRBodySync.h>
#include <Misc/ScriptStates.h>
#include <PlayerCharacter.h>

using std::chrono::steady_clock;
using TurningPieceRules::IsTurning;
using TurningPieceRules::Kind;

namespace
{
constexpr std::chrono::milliseconds kUpdateEvery{250};
// The scripts of a cell set its pieces when it loads; it is looked at again for a piece that was still moving, or a game slow to load.
constexpr std::chrono::seconds kFirstLookAfter{3};
constexpr std::chrono::seconds kLookAgainAfter{10};
// How long a piece stands elsewhere here before it follows: another player's use turns it here before that player's game tells where it rests.
constexpr std::chrono::seconds kFollowAfter{3};
// How long a piece is left to its script after each move made to follow.
constexpr std::chrono::milliseconds kTurnTime{1500};
// How long after one pillar or ring is turned to follow the next is turned.
// A pillar's script reads, changes and writes back how many are solved, so of two turned at once one is lost and the puzzle's lever opens nothing.
constexpr std::chrono::seconds kNextTurnAfter{1};
// Two turns reach any position from any other; the rest are for turns its script did not take.
constexpr uint32_t kMostTurns = 6;
// How many objects a use is followed through, from one to the next that hangs on it; the longest chain of the game's puzzles has four.
constexpr uint32_t kLongestChain = 8;
// The part of a pillar's and a ring's 3D that a hand turns, in the 3D that Interactive Activators VR brings; the game's own has neither.
constexpr const char* kPillarInHand = "MyPillar";
constexpr const char* kRingInHand = "MyWheel";
// The empty part beside it that the game's own animations still turn; its name tells the ring's size.
constexpr const char* kLargestRing = "LargeWheel";
constexpr const char* kOtherRings[]{"MediumWheel", "SmallWheel"};
// How fast a ring's wheel is turned, in degrees a second; from one position to the next takes about two seconds.
constexpr float kWheelSpeed = 60.f;

/**
 * An object as a piece: what kind it is and where it stands here.
 */
struct Seen
{
    Kind PieceKind = Kind::None;
    uint8_t Position = TurningPieceRules::kNoPiece;
};

/**
 * Read where a gate stands.
 *
 * @param apGate The gate.
 * @return Shut, opened, or moving; no piece for one that has neither.
 */
uint8_t ReadGate(TESObjectREFR* apGate) noexcept
{
    switch (apGate->GetOpenState())
    {
    case TESObjectREFR::kOpen: return TurningPieceRules::kOpened;
    case TESObjectREFR::kClosed: return TurningPieceRules::kShut;
    case TESObjectREFR::kOpening:
    case TESObjectREFR::kClosing: return TurningPieceRules::kMoving;
    default: return TurningPieceRules::kNoPiece;
    }
}

/**
 * Look at an object as a piece of a puzzle.
 *
 * @param apObject The object, or null.
 * @return What it is and where it stands; no piece for any other object, or one whose cell is not loaded.
 */
Seen Look(TESObjectREFR* apObject) noexcept
{
    const TESObjectCELL* pCell = apObject ? apObject->GetParentCellEx() : nullptr;
    if (!pCell || !pCell->IsAttached() || !apObject->baseForm)
        return {};
    // Most levers are furniture, which the player holds on to.
    const FormType cType = apObject->baseForm->formType;
    if (cType != FormType::Activator && cType != FormType::Furniture)
        return {};

    Seen seen;
    ScriptStates::ForEach(apObject,
                          [&seen](const std::string_view aScript, const std::string_view aState)
                          {
                              // Some pillars carry a second script, which stands in no position.
                              const Kind cKind = TurningPieceRules::KindOf(aScript);
                              if (cKind != Kind::None && seen.Position == TurningPieceRules::kNoPiece)
                                  seen = {cKind, TurningPieceRules::Read(cKind, aState)};
                          });
    if (seen.PieceKind == Kind::Gate && seen.Position != TurningPieceRules::kMoving)
        seen.Position = ReadGate(apObject);
    return seen;
}

/**
 * An object that passes its use on to another, and how long after.
 */
struct UsePassedOn
{
    TESObjectREFR* pFrom;
    std::chrono::milliseconds After;
};

/**
 * List the objects that pass their use on to an object, as a gate gets its lever's.
 *
 * @param acObject The object.
 * @return Those still in the game.
 */
Vector<UsePassedOn> ListUsersOf(const TESObjectREFR& acObject) noexcept
{
    Vector<UsePassedOn> users;
    const auto* pUsers = static_cast<ExtraActivateRef*>(acObject.extraData.GetByType(ExtraDataType::ActivateRef));
    for (const auto* pEntry = pUsers ? &pUsers->parents.entry : nullptr; pEntry; pEntry = pEntry->next)
    {
        if (TESObjectREFR* pUser = pEntry->data ? TESObjectREFR::GetByHandle(pEntry->data->handle) : nullptr)
            users.push_back({pUser, std::chrono::milliseconds(static_cast<int64_t>(pEntry->data->delay * 1000.f))});
    }
    return users;
}

/**
 * Find how long after the use of one object the game uses another: a use is passed on to what hangs on the used object, and from there on.
 *
 * @param acObject The object that may hang on the used one.
 * @param aUsedId The form id of the used one.
 * @param aLinksLeft How many objects back it is still looked for.
 * @return How long after; no time for the used object itself, and none when its use never reaches the other.
 */
std::optional<std::chrono::milliseconds> FindUseDelay(const TESObjectREFR& acObject, const uint32_t aUsedId, const uint32_t aLinksLeft = kLongestChain) noexcept
{
    if (acObject.formID == aUsedId)
        return std::chrono::milliseconds{0};
    if (aLinksLeft == 0)
        return std::nullopt;
    for (const auto& [cpFrom, cAfter] : ListUsersOf(acObject))
    {
        if (const auto cReachesFrom = FindUseDelay(*cpFrom, aUsedId, aLinksLeft - 1))
            return *cReachesFrom + cAfter;
    }
    return std::nullopt;
}

/**
 * Find who may use an object: a gate mostly takes no use but that of the object its lever works through.
 *
 * @param acObject The object.
 * @return The first object it takes uses from, or this game's player when it has none.
 */
TESObjectREFR* FindUserOf(const TESObjectREFR& acObject) noexcept
{
    const auto cUsers = ListUsersOf(acObject);
    return cUsers.empty() ? PlayerCharacter::Get() : cUsers.front().pFrom;
}

/**
 * Move a piece once: a pillar or ring to its next position, a gate the other way, a shut lock open.
 * It is used past the game's hook, so this use is not sent on to the other games.
 * A lock is opened by its own script, as only a player with the claw can use it.
 *
 * @param aObject The piece.
 * @param aKind What kind it is.
 */
void MoveOnce(TESObjectREFR& aObject, const Kind aKind) noexcept
{
    if (aKind == Kind::ClawLock)
        ScriptStates::Run(&aObject, "openDoor");
    else
        aObject.Activate(FindUserOf(aObject), 0, nullptr, 1, 0);
}
} // namespace

/**
 * Watch the uses of objects, this player's cell and what the server says.
 *
 * @param aWorld The client's world.
 * @param aDispatcher Where the events come from.
 * @param aTransport The connection to the server.
 */
TurningPieceService::TurningPieceService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&TurningPieceService::OnDisconnected>(this);
    m_cellChangeConnection = aDispatcher.sink<CellChangeEvent>().connect<&TurningPieceService::OnCellChange>(this);
    m_activateConnection = aDispatcher.sink<ActivateEvent>().connect<&TurningPieceService::OnActivate>(this);
    m_notifyConnection = aDispatcher.sink<NotifyTurningPiece>().connect<&TurningPieceService::OnNotifyTurningPiece>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&TurningPieceService::OnUpdate>(this);
}

/**
 * List how the pieces of this player's cell stand, as last looked at; a turning one is left out.
 *
 * @return Each piece.
 */
std::vector<TurningPieceService::Standing> TurningPieceService::PiecesStandingHere() const noexcept
{
    std::vector<Standing> standing;
    for (const auto& [cFormId, cPiece] : m_pieces)
        if (TurningPiecePosition::IsValid(cPiece.Here))
            standing.push_back({cFormId, cPiece.Here, cPiece.Shared != TurningPieceRules::kNoPiece});
    return standing;
}

/**
 * A save was loaded: no use made before it counts any more.
 */
void TurningPieceService::OnGameLoaded() noexcept
{
    FinishWheels();
    m_pieces.clear();
}

/**
 * Forget everything of this session.
 */
void TurningPieceService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    FinishWheels();
    m_pieces.clear();
    m_lookAtCellAt.reset();
}

/**
 * This player came into a cell, or loaded a save: its pieces are looked at afresh once their scripts have set them.
 * One just used is kept, as the others are still to be told of it.
 */
void TurningPieceService::OnCellChange(const CellChangeEvent&) noexcept
{
    const auto cNow = steady_clock::now();
    for (auto it = m_pieces.begin(); it != m_pieces.end();)
        it = it->second.UsedAt && cNow - *it->second.UsedAt < TurningPieceRules::kUseOver ? std::next(it) : m_pieces.erase(it);
    m_lookAtCellAt = cNow + kFirstLookAfter;
}

/**
 * An object was used here: when one of this game's own actors did, this game decides where the pieces it moves come to stand.
 * Those are the object itself, each piece the game passes its use on to, and for a pillar or a lever the puzzle's gates.
 *
 * @param acEvent The object and who used it.
 */
void TurningPieceService::OnActivate(const ActivateEvent& acEvent) noexcept
{
    Actor* pUser = Cast<Actor>(TESObjectREFR::GetByHandle(acEvent.Activator.Handle));
    if (!pUser || pUser->GetExtension()->IsRemote())
        return;

    const auto cNow = steady_clock::now();
    const Seen cUsed = Look(TESObjectREFR::GetByHandle(acEvent.Object.Handle));
    // One used before the cell was looked at; it is mostly turning by now, and then it is told wherever it comes to rest.
    // A lever that is busy is taken for one too, until it is next looked at.
    if (cUsed.PieceKind != Kind::Gate)
        AddPiece(acEvent.Object.FormId, cUsed.PieceKind, cUsed.Position);
    bool movesPiece = false;
    for (auto it = m_pieces.begin(); it != m_pieces.end(); ++it)
    {
        TESObjectREFR* pPiece = Cast<TESObjectREFR>(TESForm::GetById(it->first));
        if (!pPiece)
            continue;
        auto after = FindUseDelay(*pPiece, acEvent.Object.FormId);
        if (it->second.Kind == Kind::Gate && cUsed.PieceKind == Kind::Pillar)
            after = after.value_or(std::chrono::milliseconds{0});
        if (!after)
            continue;
        Piece& piece = it.value();
        piece.UsedAt = cNow + *after;
        // What moved it before, such as a trap, is not this use's doing; a move still going on may be the last use's.
        piece.Moved = false;
        piece.SeenAt(Look(pPiece).Position);
        movesPiece = true;
    }
    if (movesPiece)
        spdlog::info("TurningPiece: {:X} used by {:X} of this game", acEvent.Object.FormId, acEvent.Activator.FormId);
}

/**
 * The server says where a piece stands in the other games.
 *
 * @param acMessage The piece and where it stands.
 */
void TurningPieceService::OnNotifyTurningPiece(const NotifyTurningPiece& acMessage) noexcept
{
    const uint32_t cFormId = m_world.GetModSystem().GetGameId(acMessage.Id);
    TESObjectREFR* pObject = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
    // Outdoors it may be in a cell next to this player's, which is not looked at.
    // One in this player's own cell is left to that look, which tells the server how it stands here: this game's may be the one that counts.
    if (pObject && !m_pieces.contains(cFormId) && pObject->GetParentCellEx() != PlayerCharacter::Get()->parentCell)
    {
        const Seen cSeen = Look(pObject);
        AddPiece(cFormId, cSeen.PieceKind, cSeen.Position);
    }
    const auto it = m_pieces.find(cFormId);
    // One not looked at or not loaded yet is asked about when it is.
    if (it == m_pieces.end())
        return;
    Piece& piece = it.value();
    // A move made here before another game's word no longer counts; this game's own word coming back changes nothing.
    const bool cOwnWord = piece.Shared == acMessage.Position;
    piece.Moved = piece.Moved && cOwnWord;
    piece.ToldHere = piece.ToldHere && cOwnWord;
    piece.Shared = acMessage.Position;
    piece.TurnsLeft = kMostTurns;
    piece.Heard = true;
    piece.FollowAt.reset();
    // Its script has turned already or follows soon, but neither shows on a ring that a hand turns.
    piece.ToShow = piece.ToShow || (!cOwnWord && piece.Kind == Kind::Ring);
}

/**
 * Four times a second: look at the cell just entered, and tell of each piece decided here or bring it to where the others have it.
 */
void TurningPieceService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = steady_clock::now();
    TurnWheels(std::chrono::duration<float>(cNow - m_lastFrameAt).count());
    m_lastFrameAt = cNow;
    if (cNow < m_nextUpdateAt || !m_transport.IsConnected())
        return;
    m_nextUpdateAt = cNow + kUpdateEvery;

    FindPiecesOfCell();
    for (auto it = m_pieces.begin(); it != m_pieces.end();)
    {
        TESObjectREFR* pObject = Cast<TESObjectREFR>(TESForm::GetById(it->first));
        const uint8_t cHere = Look(pObject).Position;
        if (cHere == TurningPieceRules::kNoPiece)
        {
            it = m_pieces.erase(it);
            continue;
        }
        Settle(*pObject, it.value(), cHere);
        ++it;
    }
}

/**
 * Take note of a piece not known yet, which stands here as the other games have it until they say otherwise.
 *
 * @param aFormId The piece's form id.
 * @param aKind What kind it is.
 * @param aHere Where it stands here; the piece is left out when that is no piece's.
 * @return True when it was not known.
 */
bool TurningPieceService::AddPiece(const uint32_t aFormId, const Kind aKind, const uint8_t aHere) noexcept
{
    if (aHere == TurningPieceRules::kNoPiece)
        return false;
    const uint8_t cShared = aKind == Kind::Gate ? TurningPieceRules::kNoPiece : aHere;
    return m_pieces.try_emplace(aFormId, Piece{.Kind = aKind, .Shared = cShared, .TurnsLeft = kMostTurns, .Here = aHere}).second;
}

/**
 * Every ten seconds, find the pieces of this player's cell, and tell the server where each stands that is not known yet.
 * A gate counts only in a cell with a puzzle, and is only asked about, as it may be none of the puzzle's.
 */
void TurningPieceService::FindPiecesOfCell() noexcept
{
    const TESObjectCELL* pCell = PlayerCharacter::Get()->parentCell;
    const auto cNow = steady_clock::now();
    if (!m_lookAtCellAt || cNow < *m_lookAtCellAt || !pCell)
        return;
    m_lookAtCellAt = cNow + kLookAgainAfter;

    Vector<std::pair<TESObjectREFR*, Seen>> found;
    bool puzzle = false;
    for (TESObjectREFR* pObject : pCell->GetRefsByFormTypes({FormType::Activator}))
    {
        const Seen cSeen = Look(pObject);
        if (cSeen.Position == TurningPieceRules::kNoPiece)
            continue;
        found.push_back({pObject, cSeen});
        puzzle = puzzle || cSeen.PieceKind != Kind::Gate;
    }
    for (const auto& [pObject, cSeen] : found)
    {
        if (!puzzle || !TurningPiecePosition::IsValid(cSeen.Position) || !AddPiece(pObject->formID, cSeen.PieceKind, cSeen.Position))
            continue;
        SendPosition(*pObject, cSeen.Position, cSeen.PieceKind == Kind::Gate ? RequestTurningPiece::Reason::Asked : RequestTurningPiece::Reason::Found);
        // As its door loads, that mod can leave a ring's wheel between two symbols (ShowWhereItStands).
        m_pieces.find(pObject->formID).value().ToShow = cSeen.PieceKind == Kind::Ring;
    }
}

/**
 * Carry out what TurningPieceRules::Decide says about a piece.
 *
 * @param aObject The piece.
 * @param aPiece What is known of it.
 * @param aHere Where it stands here.
 */
void TurningPieceService::Settle(TESObjectREFR& aObject, Piece& aPiece, const uint8_t aHere) noexcept
{
    const auto cNow = steady_clock::now();
    aPiece.SeenAt(aHere);
    if (aHere == TurningPieceRules::kMoving)
    {
        PutBackIfLeftBetween(aObject, aPiece);
        return;
    }
    aPiece.MovingSince.reset();
    if (aHere == aPiece.Shared)
    {
        if (aPiece.ToShow)
            ShowWhereItStands(aObject, aPiece);
        aPiece.Heard = false;
        aPiece.FollowAt.reset();
        aPiece.TurnsLeft = kMostTurns;
    }
    else if (!aPiece.FollowAt || WaitsForOthers(aObject, aPiece.Kind))
        aPiece.FollowAt = cNow + kFollowAfter;

    TurningPieceRules::Facts facts{aPiece.Kind, aHere, aPiece.Shared};
    if (aPiece.UsedAt)
        facts.SinceUse = std::chrono::duration_cast<std::chrono::milliseconds>(cNow - *aPiece.UsedAt);
    facts.Moved = aPiece.Moved;
    facts.Heard = aPiece.Heard;
    facts.FollowDue = aPiece.FollowAt && cNow >= *aPiece.FollowAt;
    facts.ToldHere = aPiece.ToldHere;

    const TurningPieceRules::Step cStep = TurningPieceRules::Decide(facts);
    if (cStep == TurningPieceRules::Step::Tell)
    {
        spdlog::info("TurningPiece: {:X} {} here, stands at {}", aObject.formID, aPiece.UsedAt ? "used" : "moved", aHere);
        Tell(aObject, aPiece, aHere);
    }
    else if (cStep == TurningPieceRules::Step::Follow && aPiece.TurnsLeft > 0 && (!IsTurning(aPiece.Kind) || cNow >= m_nextTurnAt))
    {
        spdlog::info("TurningPiece: {:X} stands at {} here and at {} in the other games; moved, {} tries left", aObject.formID, aHere, aPiece.Shared, --aPiece.TurnsLeft);
        Follow(aObject, aPiece);
    }
    else if (cStep == TurningPieceRules::Step::Forget)
    {
        spdlog::info("TurningPiece: gate {:X} stands at {} here, moved by something else than the puzzle; no longer shared", aObject.formID, aHere);
        SendPosition(aObject, aPiece.Shared, RequestTurningPiece::Reason::Forgotten);
        aPiece.Shared = TurningPieceRules::kNoPiece;
    }
}

/**
 * Make a pillar or ring that a hand turns (Interactive Activators VR) look as its script stands now.
 * That mod keeps a ring's own animations from its wheel, so without this only the player who turned a ring would see it turn.
 * Only once the script stands there: a wheel that comes to stand on another symbol than its script is a turn by this player to that mod, and it uses the ring.
 *
 * @param aObject The pillar or ring.
 * @param aPiece What is known of it.
 */
void TurningPieceService::ShowWhereItStands(TESObjectREFR& aObject, Piece& aPiece) noexcept
{
    aPiece.ToShow = false;
    if (aPiece.Kind == Kind::Pillar)
    {
        constexpr const char* cTurns[]{"Trigger01", "Trigger02", "Trigger03"};
        // That mod turns a pillar itself on this event.
        BSFixedString event(cTurns[aPiece.LastStood - 1]);
        if (aObject.FindPart(kPillarInHand))
            aObject.SendAnimationEvent(&event);
        return;
    }

    const auto cAngle = VRBodySync::PartAngle(aObject.FindPart(kRingInHand));
    if (!cAngle)
        return;
    NiAVObject* const pLargest = aObject.FindPart(kLargestRing);
    aPiece.Wheel = Piece::WheelTurn{*cAngle, TurningPieceRules::RingAngle(aPiece.LastStood, pLargest != nullptr)};
    // For 20 seconds after its door loads, that mod turns the wheel by the speed the empty part was put in place with, which that part keeps.
    // Turned to where it is, it has none.
    NiAVObject* pEmpty = pLargest;
    for (const char* pName : kOtherRings)
        pEmpty = pEmpty ? pEmpty : aObject.FindPart(pName);
    if (const auto cEmptyAngle = VRBodySync::PartAngle(pEmpty))
        VRBodySync::TurnPart(pEmpty, *cEmptyAngle);
    spdlog::info("TurningPiece: ring {:X} stands at {}; its wheel is turned there, from {:.0f} to {:.0f} degrees", aObject.formID, aPiece.LastStood, aPiece.Wheel->Angle, aPiece.Wheel->To);
}

/**
 * Every frame, turn the wheels of the rings that ShowWhereItStands started a little further.
 *
 * @param aSeconds How long the last frame took.
 */
void TurningPieceService::TurnWheels(const float aSeconds) noexcept
{
    for (auto it = m_pieces.begin(); it != m_pieces.end(); ++it)
    {
        auto& wheel = it.value().Wheel;
        if (!wheel)
            continue;
        // A long frame turns it no further than a slow one.
        wheel->Angle = TurningPieceRules::TurnTowards(wheel->Angle, wheel->To, kWheelSpeed * std::min(aSeconds, 0.1f));
        TESObjectREFR* pRing = Cast<TESObjectREFR>(TESForm::GetById(it->first));
        const bool cTurned = pRing && VRBodySync::TurnPart(pRing->FindPart(kRingInHand), wheel->Angle);
        // One that could not be turned now is tried again, so it never stays between two symbols.
        if (cTurned && wheel->Angle == wheel->To)
            wheel.reset();
    }
}

/**
 * Put each wheel that TurnWheels still turns straight to where its ring's script stands.
 * Interactive Activators VR takes a ring whose wheel stops between two symbols for one being turned, and then no other game turns it any more.
 */
void TurningPieceService::FinishWheels() const noexcept
{
    for (const auto& [cFormId, cPiece] : m_pieces)
    {
        TESObjectREFR* pRing = cPiece.Wheel ? Cast<TESObjectREFR>(TESForm::GetById(cFormId)) : nullptr;
        const uint8_t cHere = Look(pRing).Position;
        if (TurningPiecePosition::IsValid(cHere))
            VRBodySync::TurnPart(pRing->FindPart(kRingInHand), TurningPieceRules::RingAngle(cHere, pRing->FindPart(kLargestRing) != nullptr));
    }
}

/**
 * Put a pillar or ring that was left between two positions here back to the one it last stood in, once the other games have it elsewhere.
 * What its script counts as solved is still for that position, so it follows the other games from there.
 *
 * @param aObject The piece, seen moving now.
 * @param aPiece What is known of it.
 */
void TurningPieceService::PutBackIfLeftBetween(TESObjectREFR& aObject, Piece& aPiece) const noexcept
{
    const auto cNow = steady_clock::now();
    if (!aPiece.MovingSince)
        aPiece.MovingSince = cNow;
    const auto cMovingFor = std::chrono::duration_cast<std::chrono::milliseconds>(cNow - *aPiece.MovingSince);
    if (!TurningPieceRules::IsLeftBetween(aPiece.Kind, aPiece.LastStood, aPiece.Heard, cMovingFor))
        return;

    aPiece.MovingSince.reset();
    ScriptStates::Change(&aObject, TurningPieceRules::kMovingState, TurningPieceRules::StateOf(aPiece.LastStood));
    // One that is to stay there is not turned by its script any more.
    aPiece.ToShow = aPiece.ToShow || aPiece.LastStood == aPiece.Shared;
    spdlog::info("TurningPiece: {:X} was left between two positions here; back to {}, and at {} in the other games", aObject.formID, aPiece.LastStood, aPiece.Shared);
}

/**
 * Tell where a piece stands for everyone from now on, as this game decided it.
 *
 * @param acObject The piece.
 * @param aPiece What is known of it.
 * @param aPosition Where it stands.
 */
void TurningPieceService::Tell(const TESObjectREFR& acObject, Piece& aPiece, const uint8_t aPosition) const noexcept
{
    SendPosition(acObject, aPosition, RequestTurningPiece::Reason::Decided);
    aPiece.Shared = aPosition;
    aPiece.ToldHere = true;
    aPiece.Moved = false;
    aPiece.UsedAt.reset();
}

/**
 * Move a piece once to follow the other games.
 * What it and the pieces its use is passed on to do now is the other games' doing, so an earlier use here no longer decides where they stand.
 *
 * @param aObject The piece.
 * @param aPiece What is known of it.
 */
void TurningPieceService::Follow(TESObjectREFR& aObject, Piece& aPiece) noexcept
{
    // A lever used here, with pillars that stood wrong, may have moved the gate in the other games: they are told again where it stands.
    if (aPiece.Kind == Kind::Gate && aPiece.UsedAt)
        Tell(aObject, aPiece, aPiece.Shared);
    for (auto it = m_pieces.begin(); it != m_pieces.end(); ++it)
    {
        const TESObjectREFR* pPiece = Cast<TESObjectREFR>(TESForm::GetById(it->first));
        if (pPiece && it->second.UsedAt && FindUseDelay(*pPiece, aObject.formID))
            it.value().UsedAt.reset();
    }
    MoveOnce(aObject, aPiece.Kind);
    const auto cNow = steady_clock::now();
    aPiece.FollowAt = cNow + kTurnTime;
    if (IsTurning(aPiece.Kind))
        m_nextTurnAt = cNow + kNextTurnAfter;
}

/**
 * Check if a pillar or a ring that moves this piece too is still being brought to where the other games have it.
 * Any of them may move a gate or free a lock, and a pillar passes its use on to those that hang on it, so these follow after it.
 *
 * @param acObject The piece.
 * @param aKind What kind it is.
 * @return True while one stands elsewhere here and still has turns left.
 */
bool TurningPieceService::WaitsForOthers(const TESObjectREFR& acObject, const Kind aKind) const noexcept
{
    const auto cHoldsUp = [&acObject, aKind](const auto& acEntry)
    {
        const auto& [cFormId, cOther] = acEntry;
        const bool cFollowing = IsTurning(cOther.Kind) && cOther.FollowAt && cOther.TurnsLeft > 0;
        return cFollowing && (!IsTurning(aKind) || (cFormId != acObject.formID && FindUseDelay(acObject, cFormId)));
    };
    return std::any_of(m_pieces.begin(), m_pieces.end(), cHoldsUp);
}

/**
 * Send where a piece stands.
 *
 * @param acPiece The piece.
 * @param aPosition Its position, 1 to 3: here, or for one no longer shared where it last stood for everyone.
 * @param aWhy Why it is sent.
 */
void TurningPieceService::SendPosition(const TESObjectREFR& acPiece, const uint8_t aPosition, const RequestTurningPiece::Reason aWhy) const noexcept
{
    const TESObjectCELL* pCell = acPiece.GetParentCellEx();
    RequestTurningPiece request{};
    request.Position = aPosition;
    request.Why = aWhy;
    auto& modSystem = m_world.GetModSystem();
    if (pCell && modSystem.GetServerModId(acPiece.formID, request.Id) && modSystem.GetServerModId(pCell->formID, request.CellId))
        m_transport.Send(request);
}
