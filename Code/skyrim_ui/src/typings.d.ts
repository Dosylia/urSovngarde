declare const module: NodeModule;

interface NodeModule {
  id: string;
}

/** Skyim: Together type definitions */
declare namespace SkyrimTogetherTypes {
  /** Client initialization callback */
  type InitCallback = () => void;

  /** UI activation callback */
  type ActivateCallback = () => void;

  /** UI deactivation callback */
  type DeactivateCallback = () => void;

  /** Where the menu is shown: 'dashboard' (SteamVR's tab), 'panel' (inside the game, in VR) or 'screen' (over a flat game). */
  type SurfaceCallback = (surface: string) => void;

  /** Player game entry callback */
  type EnterGameCallback = () => void;

  /** Player game exit callback */
  type ExitGameCallback = () => void;

  /** Player open/close game menu callback */
  type OpeningMenuCallback = (openingMenu: boolean) => void;

  /** Chat message reception callback */
  type MessageCallback = (
    type: number,
    content: string,
    sender: string,
  ) => void;

  /** Connection callback */
  type ConnectCallback = () => void;

  /** Disconnection callback */
  type DisconnectCallback = (isError: boolean) => void;

  /** Name change callback */
  type SetNameCallback = (name: string) => void;

  /** Version set callback */
  type SetVersionCallback = (version: string) => void;

  /**  */
  type OnDebugCallback = (isDebug: boolean) => void;

  type UpdateDebugCallback = (
    numPacketsSent: number,
    numPacketsReceived: number,
    RTT: number,
    packetLoss: number,
    sentBandwidth: number,
    receivedBandwidth: number,
  ) => void;

  type UserDataSetCallback = (password: string, username: string) => void;

  type PlayerConnectedCallback = (
    playerId: number,
    username: string,
    level: number,
    cellName: string,
  ) => void;

  type PlayerDisconnectedCallback = (
    playerId: number,
    username: string,
  ) => void;

  type SetHealthCallback = (playerId: number, health: number) => void;

  type SetLevelCallback = (playerId: number, level: number) => void;

  type SetCellCallback = (playerId: number, cellName: string) => void;

  type SetPlayer3dLoadedCallback = (playerId: number, health: number) => void;

  type SetPlayer3dUnloadedCallback = (playerId: number) => void;

  type SetLocalPlayerIdCallback = (playerId: number) => void;

  type ProtocolMismatch = () => void;

  type TriggerError = () => void;

  type DummyDataCallback = (data: Array<number>) => void;

  type PartyInfoCallback = (playerIds: Array<number>, leaderId: number) => void;

  type PartyCreatedCallback = () => void;

  type PartyLeftCallback = (inviterId: number) => void;

  type PartyInviteReceivedCallback = (inviterId: number) => void;

  /** Another player asks for one of this player's curses; kind is the client's CurseGift value. */
  type CurseGiftAskedCallback = (askerId: number, kind: number) => void;

  /** An ask for this player's curse no longer waits. */
  type CurseGiftEndedCallback = (askerId: number) => void;

  /** The curses another player can pass on now; bit n stands for the client's CurseGift value n. */
  type CursesToGiveCallback = (playerId: number, curses: number) => void;

  /** The curses this player may take now; bit n stands for the client's CurseGift value n. */
  type CursesToTakeCallback = (curses: number) => void;

  /** The launcher's launcher.json as it is, or an empty text once the file is gone. */
  type LauncherStateCallback = (text: string) => void;

  /** Steam friends playing urSovngarde, as JSON: { friends: [{ id, name, hosting, onServer, reachable, password, code }] }. */
  type SteamFriendsCallback = (text: string) => void;

  /** A player asks to trade: their server id. */
  type TradeInvitedCallback = (inviterId: number) => void;

  /** The open trade's state, as JSON: { tradeId, partnerId, revision, own, partner, ownConfirmed, partnerConfirmed, tradable }. */
  type TradeStateCallback = (text: string) => void;

  /** The exchange started: the window locks until the trade ends. */
  type TradeExchangingCallback = () => void;

  /**
   * The trade or invitation ended: why, as a text key under COMPONENT.TRADE.END, the other player's server id (0 when unknown),
   * and the trade's id (0 for an invitation, which leaves an open trade alone).
   */
  type TradeEndedCallback = (reasonKey: string, partnerId: number, tradeId: number) => void;
}

/** Global Skyrim: Together object. */
declare const skyrimtogether: SkyrimTogether;

/** Global Skyrim: Together object type. */
interface SkyrimTogether {
  /** Add listener to when the UI is first initialized. */
  on(event: 'init', callback: SkyrimTogetherTypes.InitCallback): void;

  /** Add listener to when the UI is activated. */
  on(event: 'activate', callback: SkyrimTogetherTypes.ActivateCallback): void;

  /** Add listener to when the UI is deactivated. */
  on(
    event: 'deactivate',
    callback: SkyrimTogetherTypes.DeactivateCallback,
  ): void;

  /** Add listener to where the menu is shown, sent before it is activated there. */
  on(event: 'setSurface', callback: SkyrimTogetherTypes.SurfaceCallback): void;

  /** Add listener to when the player enters a game. */
  on(event: 'enterGame', callback: SkyrimTogetherTypes.EnterGameCallback): void;

  /** Add listener to when the player exits a game. */
  on(event: 'exitGame', callback: SkyrimTogetherTypes.ExitGameCallback): void;

  /** Add listener to when the player open/close a game menu. */
  on(
    event: 'openingMenu',
    callback: SkyrimTogetherTypes.OpeningMenuCallback,
  ): void;

  /** Add listener to when a player message is received. */
  on(event: 'message', callback: SkyrimTogetherTypes.MessageCallback): void;

  /** Add listener to when the player connects to a server. */
  on(event: 'connect', callback: SkyrimTogetherTypes.ConnectCallback): void;

  /** Add listener to when the player disconnects from a server. */
  on(
    event: 'disconnect',
    callback: SkyrimTogetherTypes.DisconnectCallback,
  ): void;

  /** Add listener to when the player's name changes. */
  on(event: 'setName', callback: SkyrimTogetherTypes.SetNameCallback): void;

  /** Add listener to when the client's version is set. */
  on(
    event: 'setVersion',
    callback: SkyrimTogetherTypes.SetVersionCallback,
  ): void;

  /** Add listener to when the player's press the F3 key */
  on(event: 'debug', callback: SkyrimTogetherTypes.OnDebugCallback): void;

  on(
    event: 'debugData',
    callback: SkyrimTogetherTypes.UpdateDebugCallback,
  ): void;

  /** Add listener to when the player's is connected with the launcher */
  on(
    event: 'userDataSet',
    callback: SkyrimTogetherTypes.UserDataSetCallback,
  ): void;

  /** Add listener to when one player connect in server. */
  on(
    event: 'playerConnected',
    callback: SkyrimTogetherTypes.PlayerConnectedCallback,
  ): void;

  /** Add listener to when one player disconnect in server. */
  on(
    event: 'playerDisconnected',
    callback: SkyrimTogetherTypes.PlayerDisconnectedCallback,
  ): void;

  on(event: 'setHealth', callback: SkyrimTogetherTypes.SetHealthCallback): void;

  /** Add listener to when one player change level in server. */
  on(event: 'setLevel', callback: SkyrimTogetherTypes.SetLevelCallback): void;

  /** Add listener to when one player change cell in server. */
  on(event: 'setCell', callback: SkyrimTogetherTypes.SetCellCallback): void;

  /** Add listener to when a player is loaded or unloaded in 3D.  */
  on(
    event: 'setPlayer3dLoaded',
    callback: SkyrimTogetherTypes.SetPlayer3dLoadedCallback,
  ): void;

  on(
    event: 'setPlayer3dUnloaded',
    callback: SkyrimTogetherTypes.SetPlayer3dUnloadedCallback,
  ): void;

  on(
    event: 'setLocalPlayerId',
    callback: SkyrimTogetherTypes.SetLocalPlayerIdCallback,
  ): void;

  on(
    event: 'protocolMismatch',
    callback: SkyrimTogetherTypes.ProtocolMismatch,
  ): void;

  on(event: 'triggerError', callback: SkyrimTogetherTypes.TriggerError): void;

  on(event: 'dummyData', callback: SkyrimTogetherTypes.DummyDataCallback): void;

  on(event: 'partyInfo', callback: SkyrimTogetherTypes.PartyInfoCallback): void;

  on(
    event: 'partyCreated',
    callback: SkyrimTogetherTypes.PartyCreatedCallback,
  ): void;

  on(event: 'partyLeft', callback: SkyrimTogetherTypes.PartyLeftCallback): void;

  on(
    event: 'partyInviteReceived',
    callback: SkyrimTogetherTypes.PartyInviteReceivedCallback,
  ): void;

  /** Add listener to trade invitations. */
  on(event: 'tradeInvited', callback: SkyrimTogetherTypes.TradeInvitedCallback): void;

  /** Add listener to the open trade's state. */
  on(event: 'tradeState', callback: SkyrimTogetherTypes.TradeStateCallback): void;

  /** Add listener to the start of a trade's exchange. */
  on(event: 'tradeExchanging', callback: SkyrimTogetherTypes.TradeExchangingCallback): void;

  /** Add listener to the end of a trade or invitation. */
  on(event: 'tradeEnded', callback: SkyrimTogetherTypes.TradeEndedCallback): void;

  on(
    event: 'curseGiftAsked',
    callback: SkyrimTogetherTypes.CurseGiftAskedCallback,
  ): void;

  on(
    event: 'curseGiftEnded',
    callback: SkyrimTogetherTypes.CurseGiftEndedCallback,
  ): void;

  on(
    event: 'cursesToGive',
    callback: SkyrimTogetherTypes.CursesToGiveCallback,
  ): void;

  on(
    event: 'cursesToTake',
    callback: SkyrimTogetherTypes.CursesToTakeCallback,
  ): void;

  /** Add listener to when the urSovngarde launcher's state changes. */
  on(
    event: 'launcherState',
    callback: SkyrimTogetherTypes.LauncherStateCallback,
  ): void;

  /** Add listener to the Steam friends playing urSovngarde, sent every few seconds. */
  on(
    event: 'steamFriends',
    callback: SkyrimTogetherTypes.SteamFriendsCallback,
  ): void;

  /** Add listener to a Steam friend's join the game could not start: no way to their server from here. */
  on(event: 'steamJoinFailed', callback: (reason: string) => void): void;

  /** Remove listener from when the application is first initialized. */
  off(event: 'init', callback?: SkyrimTogetherTypes.InitCallback): void;

  /** Remove listener from when the UI is activated. */
  off(event: 'activate', callback?: SkyrimTogetherTypes.ActivateCallback): void;

  /** Remove listener from where the menu is shown. */
  off(event: 'setSurface', callback?: SkyrimTogetherTypes.SurfaceCallback): void;

  /** Remove listener from when the UI is deactivated. */
  off(
    event: 'deactivate',
    callback?: SkyrimTogetherTypes.DeactivateCallback,
  ): void;

  /** Remove listener from when the player enters a game. */
  off(
    event: 'enterGame',
    callback?: SkyrimTogetherTypes.EnterGameCallback,
  ): void;

  /** Remove listener from when the player exits a game. */
  off(event: 'exitGame', callback?: SkyrimTogetherTypes.ExitGameCallback): void;

  /** Add listener to when the player open/close a game menu. */
  off(
    event: 'openingMenu',
    callback?: SkyrimTogetherTypes.OpeningMenuCallback,
  ): void;

  /** Remove listener from when a player message is received. */
  off(event: 'message', callback?: SkyrimTogetherTypes.MessageCallback): void;

  /** Remove listener from when the player connects to a server. */
  off(event: 'connect', callback?: SkyrimTogetherTypes.ConnectCallback): void;

  /** Remove listener from when the player disconnects from a server. */
  off(
    event: 'disconnect',
    callback?: SkyrimTogetherTypes.DisconnectCallback,
  ): void;

  /** Remove listener from when the player's name changes. */
  off(event: 'setName', callback?: SkyrimTogetherTypes.SetNameCallback): void;

  /** Remove listener from when the client's version is set. */
  off(
    event: 'setVersion',
    callback?: SkyrimTogetherTypes.SetVersionCallback,
  ): void;

  /** Remove listener to when the player's press the F3 key */
  off(event: 'debug', callback?: SkyrimTogetherTypes.OnDebugCallback): void;

  off(
    event: 'debugData',
    callback?: SkyrimTogetherTypes.UpdateDebugCallback,
  ): void;

  /** Add listener to when one player connect in server. */
  off(
    event: 'playerConnected',
    callback?: SkyrimTogetherTypes.PlayerConnectedCallback,
  ): void;

  /** Add listener to when one player disconnect in server. */
  off(
    event: 'playerDisconnected',
    callback?: SkyrimTogetherTypes.PlayerDisconnectedCallback,
  ): void;

  off(
    event: 'userDataSet',
    callback?: SkyrimTogetherTypes.UserDataSetCallback,
  ): void;

  off(
    event: 'setHealth',
    callback?: SkyrimTogetherTypes.SetHealthCallback,
  ): void;

  off(event: 'setLevel', callback?: SkyrimTogetherTypes.SetLevelCallback): void;

  off(event: 'setCell', callback?: SkyrimTogetherTypes.SetCellCallback): void;

  /** Add listener to when a player is loaded or unloaded in 3D.  */
  off(
    event: 'setPlayer3dLoaded',
    callback?: SkyrimTogetherTypes.SetPlayer3dLoadedCallback,
  ): void;

  off(
    event: 'setPlayer3dUnloaded',
    callback?: SkyrimTogetherTypes.SetPlayer3dUnloadedCallback,
  ): void;

  off(
    event: 'setLocalPlayerId',
    callback?: SkyrimTogetherTypes.SetLocalPlayerIdCallback,
  ): void;

  off(
    event: 'protocolMismatch',
    callback?: SkyrimTogetherTypes.ProtocolMismatch,
  ): void;

  off(event: 'triggerError', callback?: SkyrimTogetherTypes.TriggerError): void;

  off(
    event: 'dummyData',
    callback?: SkyrimTogetherTypes.DummyDataCallback,
  ): void;

  off(
    event: 'partyInfo',
    callback?: SkyrimTogetherTypes.PartyInfoCallback,
  ): void;

  off(
    event: 'partyCreated',
    callback?: SkyrimTogetherTypes.PartyCreatedCallback,
  ): void;

  off(
    event: 'partyLeft',
    callback?: SkyrimTogetherTypes.PartyLeftCallback,
  ): void;

  off(
    event: 'partyInviteReceived',
    callback?: SkyrimTogetherTypes.PartyInviteReceivedCallback,
  ): void;

  off(event: 'tradeInvited' | 'tradeState' | 'tradeExchanging' | 'tradeEnded', callback?: (...args: any[]) => void): void;

  off(
    event: 'curseGiftAsked',
    callback?: SkyrimTogetherTypes.CurseGiftAskedCallback,
  ): void;

  off(
    event: 'curseGiftEnded',
    callback?: SkyrimTogetherTypes.CurseGiftEndedCallback,
  ): void;

  off(
    event: 'cursesToGive',
    callback?: SkyrimTogetherTypes.CursesToGiveCallback,
  ): void;

  off(
    event: 'cursesToTake',
    callback?: SkyrimTogetherTypes.CursesToTakeCallback,
  ): void;

  off(
    event: 'launcherState',
    callback?: SkyrimTogetherTypes.LauncherStateCallback,
  ): void;

  off(
    event: 'steamFriends',
    callback?: SkyrimTogetherTypes.SteamFriendsCallback,
  ): void;

  off(event: 'steamJoinFailed', callback?: (reason: string) => void): void;

  /**
   * Connect to server at given address and port.
   *
   * @param host IP address or hostname.
   * @param port Port.
   * @param password Server password.
   */
  connect(host: string, port: number, password: string): void;

  /**
   * Disconnect from server or cancel connection.
   */
  disconnect(): void;

  /**
   * Reveal other players in the immediate area.
   */
  revealPlayers(): void;

  /**
   * Send message to server.
   */
  sendMessage(type: number, message: string): void;

  /**
   * Send a request to the server for changing the in-game time.
   */
  setTime(hours: number, minutes: number): void;

  /**
   * Deactivate UI and release control.
   */
  deactivate(): void;

  /**
   * Teleport to given player
   *
   * @param playerId Id of the player to which the requester should be teleported to
   */
  teleportToPlayer(playerId: number): void;

  /**
   * Record five seconds from the microphone through Steam's voice and play them back.
   */
  testMicrophone(): void;

  /**
   * Voice chat on or off. Off, the microphone is closed and nobody is heard.
   */
  setVoiceEnabled(enabled: boolean): void;

  /**
   * Volume of other players' voices, 0 to 2 (1 is as recorded).
   */
  setVoiceVolume(volume: number): void;

  /**
   * Hear the party only within 30 m, like other players, instead of at any distance.
   */
  setVoicePartyNearbyOnly(nearbyOnly: boolean): void;

  /**
   * Stop or start hearing one player.
   */
  setPlayerVoiceMuted(playerId: number, muted: boolean): void;

  /**
   * Ask the urSovngarde launcher to join a friend's code; it answers in the launcher state.
   *
   * @param request A number that tells this request's answer apart, as text.
   * @param code The code as the player typed it.
   * @param name The friend's name when chosen from the list, otherwise empty.
   * @param password The server's password, or empty.
   */
  launcherJoin(request: string, code: string, name: string, password: string): void;

  /**
   * Connect to the server the launcher just set, leaving any server the game is on.
   */
  connectFromLauncher(): void;

  /**
   * Withdraw the join request, if the launcher has not taken it yet.
   */
  launcherCancel(): void;

  /**
   * Show a line on the game's HUD, seen with the dashboard closed.
   */
  showHudMessage(text: string): void;

  /**
   * Whether Steam friends see where this player plays.
   */
  setShareWithSteamFriends(sharing: boolean): void;

  /**
   * Join the server a Steam friend is on or hosts, straight from the game.
   *
   * @param friendId The friend's Steam id, as text.
   * @param password The server's password, or empty.
   */
  joinSteamFriend(friendId: string, password: string): void;

  /**
   * Reconnect the client.
   */
  reconnect(): void;

  /**
   * Launch a party.
   */
  launchParty(): void;

  /**
   * Send a party invite to player with player id.
   *
   * @param playerId Id of the player to which the invite should be sent.
   */
  createPartyInvite(playerId: number): void;

  /** Accept or decline one player's trade invitation. */
  tradeAnswer(inviterId: number, accept: boolean): void;

  /** Set the trade offer: "index:count,..." of the listed tradable stacks. */
  tradeOffer(picks: string): void;

  /** Accept both offers as they stand, or take the acceptance back. */
  tradeConfirm(confirmed: boolean): void;

  /** Cancel the open trade. */
  tradeCancel(): void;

  /**
   * Accept a party invite.
   *
   * @param inviterId Id of the player who sent the invite.
   */
  acceptPartyInvite(inviterId: number): void;

  /**
   * Ask another player for a curse; they must accept.
   *
   * @param giverId Id of the player asked.
   * @param kind The client's CurseGift value: 0 a vampire's bite, 1 a Vampire Lord's bite, 2 a werewolf's blood.
   */
  askCurseGift(giverId: number, kind: number): void;

  /**
   * Answer another player's ask for a curse.
   *
   * @param askerId Id of the player who asked.
   * @param kind The curse they asked for.
   * @param accept True to give it.
   */
  answerCurseGift(askerId: number, kind: number, accept: boolean): void;

  /**
   * As a party leader, kick a member from the party.
   *
   * @param playerId Id of the player who gets kicked.
   */
  kickPartyMember(playerId: number): void;

  /**
   * Leave the currently joined party.
   */
  leaveParty(): void;

  /**
   * As a party leader, make someone else the leader.
   *
   * @param playerId Id of the new leader.
   */
  changePartyLeader(playerId: number): void;
}
