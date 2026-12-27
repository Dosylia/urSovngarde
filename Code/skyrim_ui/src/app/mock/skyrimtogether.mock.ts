import { createStore } from '@ngneat/elf';
import {
  addEntities,
  deleteEntities,
  getAllEntities,
  getEntity,
  selectAllEntities,
  updateEntities,
  withEntities,
} from '@ngneat/elf-entities';
import { EventEmitter } from 'events';
import { fromEvent } from 'rxjs';
import { MessageTypes } from '../services/chat.service';
import { ErrorEvents } from '../services/error.service';
import { TradeState } from '../models/trade';
import { MockPlayer } from './mock-player';

let nextPlayerId = 1;

const playerStore = createStore(
  { name: 'players' },
  withEntities<MockPlayer>(),
);

export class SkyrimtogetherMock extends EventEmitter implements SkyrimTogether {
  private connected = false;
  private active = false;
  private version = 'browser';
  private playerName = 'Local Player';
  private showEvents = true;
  private localPlayerId: number;
  private pendingConnect: ReturnType<typeof setTimeout> | undefined;
  public readonly players$ = playerStore.pipe(selectAllEntities());

  connect(host: string, port: number, password: string): void {
    if (!this.connected) {
      let error: ErrorEvents | boolean;
      switch (host) {
        case 't-port':
        case 't-host':
          error = true;
          break;
        case 't-password':
          if (password !== 'test') {
            error = { error: 'wrong_password' };
          }
          break;
        case 't-version':
          error = {
            error: 'wrong_version',
            data: {
              version: '[current-version]',
              expectedVersion: '[expected-version]',
            },
          };
          break;
        case 't-full':
          error = { error: 'server_full' };
          break;
        case 't-client-mods':
          error = { error: 'client_mods_disallowed', data: { mods: ['SKSE'] } };
          break;
        case 't-mods':
          error = {
            error: 'mods_mismatch',
            data: {
              mods: [
                ['missing.esp', '0'],
                ['remove.esp', '12'],
                ['missing_2.esp', '0'],
                ['remove_2.esp', '12'],
              ],
            },
          };
          break;
      }
      // 't-slow' answers after 8 s, long enough to see the connecting card.
      clearTimeout(this.pendingConnect);
      this.pendingConnect = setTimeout(() => {
        this.pendingConnect = undefined;
        this.emit(!!error ? 'disconnect' : 'connect');
        this.connected = !error;
        if (error && typeof error !== 'boolean') {
          this.emit('triggerError', JSON.stringify(error));
        } else {
          this.emit('setLocalPlayerId', (this.localPlayerId = nextPlayerId++));
          // A player with no curse may take a vampire's bite or a werewolf's blood (bits 0 and 2).
          this.emit('cursesToTake', 0b101);
        }
        for (const player of playerStore.query(getAllEntities())) {
          this.emit(
            'playerConnected',
            player.id,
            player.name,
            player.level,
            player.cellName,
          );
          this.emit('setPlayer3dLoaded', player.id, player.health);
          // Every other player can pass on every curse, so the rows show the asks this player may make.
          this.emit('cursesToGive', player.id, 0b111);
        }
      }, host === 't-slow' ? 8000 : 250);
    }
  }

  disconnect(): void {
    if (this.pendingConnect) {
      clearTimeout(this.pendingConnect);
      this.pendingConnect = undefined;
      this.emit('disconnect');
    }
    if (this.connected) {
      this.emit('disconnect');
      this.connected = false;
    }
  }

  reconnect(): void {
    throw new Error('NOT YET IMPLEMENTED');
  }

  revealPlayers(): void {
    this.sendMessage(MessageTypes.SYSTEM_MESSAGE, "Revealing players...");
  }

  setTime(hours: number, minutes: number): void {
    this.sendMessage(MessageTypes.SYSTEM_MESSAGE, `Setting time to "${hours}:${minutes}"!`);
  }

  sendMessage(type: MessageTypes, message: string): void {
    if (this.connected) {
      this.emit('message', type, message, this.playerName);
    }
  }

  deactivate(): void {
    throw new Error('NOT YET IMPLEMENTED');
  }

  teleportToPlayer(playerId: number): void {
    if (this.connected) {
      const player = playerStore.query(getEntity(playerId));
      if (player) {
        console.log(
          `%cTELEPORT`,
          'background: #F09688; color: #fff; padding: 3px; font-size: 9px;',
          'Teleport to player',
          JSON.stringify(player.name),
          `(${player.id})`,
          'in',
          JSON.stringify(player.cellName),
        );
      }
    }
  }

  testMicrophone(): void {
    console.log('Microphone test (the game records five seconds and plays them back)');
  }

  setVoiceEnabled(enabled: boolean): void {
    console.log(`Voice ${enabled ? 'on' : 'off'}`);
  }

  setVoiceVolume(volume: number): void {
    console.log(`Voice volume ${volume}`);
  }

  setVoicePartyNearbyOnly(nearbyOnly: boolean): void {
    console.log(`Party heard ${nearbyOnly ? 'only nearby' : 'at any distance'}`);
  }

  setPlayerVoiceMuted(playerId: number, muted: boolean): void {
    console.log(`Player ${playerId} ${muted ? 'muted' : 'heard'}`);
  }

  // A stand-in launcher: 'NOCODE' does not exist, 'PASWRD' asks for a password, any other code joins.
  private launcher: Record<string, any> = {
    contract: 1,
    launcher: 'mock',
    hosting: { code: 'HST-123', password: false },
    join: null,
  };

  // Steam friends as the game reads them: one reachable, one with a password, one only through the launcher, one out of reach.
  private steamFriends = {
    friends: [
      { id: '1', name: 'A friend', hosting: true, onServer: false, reachable: true, route: 'vlan', password: false, code: '' },
      { id: '2', name: 'A friend with a password', hosting: true, onServer: false, reachable: true, route: 'public', password: true, code: '' },
      { id: '3', name: 'A friend with the launcher', hosting: true, onServer: false, reachable: false, route: '', password: false, code: 'K7M-2QX' },
      { id: '4', name: 'A friend out of reach', hosting: true, onServer: false, reachable: false, route: '', password: false, code: '' },
    ],
  };

  setShareWithSteamFriends(sharing: boolean): void {
    console.log(`Steam friends ${sharing ? 'see' : "don't see"} where this player plays`);
  }

  joinSteamFriend(friendId: string, password: string): void {
    console.log(`Joining Steam friend ${friendId}${password ? ' with a password' : ''}`);
    this.disconnect();
    this.connect('127.0.0.1', 10578, password);
  }

  private sendLauncherState(): void {
    this.launcher['written'] = Math.floor(Date.now() / 1000);
    this.emit('launcherState', JSON.stringify(this.launcher));
  }

  launcherJoin(request: string, code: string, name: string, password: string): void {
    const normalised = code.replace(/[\s-]/g, '').toUpperCase();
    const answer = (state: string, extra: Record<string, any> = {}) => {
      this.launcher['join'] = { request: Number(request), state, code: normalised, address: null, reason: null, detail: null, ...extra };
      this.sendLauncherState();
    };
    answer('joining');
    setTimeout(() => {
      if (normalised === 'NOCODE') {
        answer('failed', { reason: 'noSuchCode' });
      } else if (normalised === 'PASWRD' && !password) {
        answer('password');
      } else {
        answer('ready', { address: '127.0.0.1:10611' });
      }
    }, 600);
  }

  connectFromLauncher(): void {
    this.disconnect();
    this.connect('127.0.0.1', 10611, '');
  }

  launcherCancel(): void {
    console.log('Join request withdrawn');
  }

  showHudMessage(text: string): void {
    console.log(`HUD: ${text}`);
  }

  launchParty(): void {
    if (this.connected) {
      this.emit('partyCreated');
    }
  }

  createPartyInvite(playerId: number): void {
    playerStore.update(updateEntities(playerId, { invited: true }));
  }

  /** Shows the ask as if the other player had asked this one, so the row's answer buttons can be seen. */
  askCurseGift(giverId: number, kind: number): void {
    this.emit('curseGiftAsked', giverId, kind);
  }

  /** Takes the ask away, as the game does once it is answered. */
  answerCurseGift(askerId: number, kind: number, accept: boolean): void {
    this.emit('curseGiftEnded', askerId);
  }

  acceptPartyInvite(inviterId: number): void {
    this.emit('partyCreated');
    this.emit(
      'partyInfo',
      [
        ...playerStore
          .query(getAllEntities())
          .filter(p => p.isInGroup)
          .map(p => p.id),
      ],
      inviterId,
    );
  }

  kickPartyMember(playerId: number): void {
    playerStore.update(updateEntities(playerId, { isInGroup: false }));
    this.emit(
      'partyInfo',
      playerStore
        .query(getAllEntities())
        .filter(p => p.isInGroup)
        .map(p => p.id),
      this.localPlayerId,
    );
  }

  leaveParty(): void {
    if (this.connected) {
      this.emit('partyInfo', [], -1);
      this.emit('partyLeft');
    }
  }

  changePartyLeader(playerId: number): void {
    playerStore.update(updateEntities(playerId, { hasOwnParty: true }));
    this.emit(
      'partyInfo',
      [
        ...playerStore
          .query(getAllEntities())
          .filter(p => p.isInGroup)
          .map(p => p.id),
      ],
      playerId,
    );
  }

  initMock() {
    Object.keys((this as any)._events).forEach(e => {
      this.on(e, (...params) => {
        if (this.showEvents) {
          const eventName = e
            .replace(/(\G(?!^)|\b[a-zA-Z][a-z]*)([A-Z][a-z]*|\d+)/gm, `$1_$2`)
            .toUpperCase();
          console.log(
            `%cEVENT`,
            'background: #009688; color: #fff; padding: 3px; font-size: 9px;',
            `[${eventName}]`,
            ...params.map(v => JSON.stringify(v)),
          );
        }
      });
    });
    this.emit('init');
    this.emit('enterGame');
    this.emit('setVersion', this.version);
    this.emit('setName', this.playerName);
    this.sendLauncherState();
    setInterval(() => this.sendLauncherState(), 5000);
    this.emit('steamFriends', JSON.stringify(this.steamFriends));
    const tradeScene = new URLSearchParams(window.location.search).get('trade');
    if (tradeScene) {
      this.playTradeScene(tradeScene);
    }

    fromEvent(window, 'keydown').subscribe((event: KeyboardEvent) => {
      if (event.ctrlKey && event.location === 2) {
        this.active = !this.active;
        this.emit(this.active ? 'activate' : 'deactivate');
        event.preventDefault();
        return;
      }
      switch (event.key) {
        case 'F2': {
          this.active = !this.active;
          this.emit(this.active ? 'activate' : 'deactivate');
          event.preventDefault();
          break;
        }
      }
    });
  }

  /** The mock's open trade, or null: the invited player answers at once. */
  private mockTrade: TradeState | null = null;

  /** True to keep the exchange running, so the window stays covered for a look at it. */
  private holdMockExchange = false;

  /** Open a trade with the invited player straight away, with a few made-up stacks; the partner adds one a moment later. */
  private openMockTrade(playerId: number): void {
    this.mockTrade = {
      tradeId: 1,
      partnerId: playerId,
      revision: 1,
      own: [],
      partner: [
        { name: 'Glass Dagger', count: 1, marks: ['enchanted'], value: 412, weight: 4.5, gold: false },
        { name: 'Gold', count: 150, marks: [], value: 1, weight: 0, gold: true },
      ],
      ownConfirmed: false,
      partnerConfirmed: false,
      tradable: [
        { index: 0, name: 'Gold', count: 1240, offered: 0, marks: [], value: 1, weight: 0, gold: true, category: 'misc' },
        { index: 1, name: 'Steel Sword', count: 1, offered: 0, marks: ['tempered', 'poisoned'], value: 45, weight: 10, gold: false, category: 'weapons' },
        { index: 2, name: 'Iron Dagger', count: 2, offered: 0, marks: ['tempered'], value: 10, weight: 2, gold: false, category: 'weapons' },
        { index: 3, name: 'Elven Gauntlets', count: 1, offered: 0, marks: ['enchanted'], value: 120, weight: 2, gold: false, category: 'apparel' },
        { index: 4, name: 'Potion of Plentiful Healing', count: 5, offered: 0, marks: ['brewed'], value: -1, weight: 0.5, gold: false, category: 'potions' },
        { index: 5, name: 'Potion of Healing', count: 4, offered: 0, marks: [], value: -1, weight: 0.5, gold: false, category: 'potions' },
        { index: 6, name: 'Deathbell', count: 12, offered: 0, marks: [], value: -1, weight: 0.1, gold: false, category: 'ingredients' },
        { index: 7, name: 'Petty Soul Gem', count: 3, offered: 0, marks: [], value: 20, weight: 0.5, gold: false, category: 'misc' },
        { index: 8, name: 'Sweetroll', count: 3, offered: 0, marks: [], value: 2, weight: 0.5, gold: false, category: 'misc' },
      ],
    };
    this.emitMockTrade();
    setTimeout(() => this.mockPartnerAdds(1), 3000);
  }

  /** Accepting opens a trade with the inviter; declining ends the invitation. */
  tradeAnswer(inviterId: number, accept: boolean): void {
    if (accept) {
      this.openMockTrade(inviterId);
    } else {
      this.emit('tradeEnded', 'DECLINED', inviterId, 0);
    }
  }

  /** Put the picked stacks in the offer; any change takes both acceptances back. */
  tradeOffer(picks: string): void {
    if (!this.mockTrade) {
      return;
    }
    const tradable = this.mockTrade.tradable;
    const chosen = picks
      .split(',')
      .filter(pick => pick.length > 0)
      .map(pick => pick.split(':').map(Number))
      .filter(([index, count]) => index >= 0 && index < tradable.length && count > 0);
    tradable.forEach(item => (item.offered = 0));
    chosen.forEach(([index, count]) => (tradable[index].offered = Math.min(count, tradable[index].count)));
    this.mockTrade.own = tradable
      .filter(item => item.offered > 0)
      .map(item => ({ name: item.name, count: item.offered, marks: item.marks, value: item.value, weight: item.weight, gold: item.gold }));
    this.changeMockTrade();
  }

  /** The partner accepts a second after the player does, then the exchange runs and completes. */
  tradeConfirm(confirmed: boolean): void {
    if (!this.mockTrade) {
      return;
    }
    this.mockTrade.ownConfirmed = confirmed;
    this.emitMockTrade();
    if (confirmed) {
      setTimeout(() => this.finishMockTrade(), 1000);
    }
  }

  /** End the open trade as cancelled. */
  tradeCancel(): void {
    if (this.mockTrade) {
      const partnerId = this.mockTrade.partnerId;
      const tradeId = this.mockTrade.tradeId;
      this.mockTrade = null;
      this.emit('tradeEnded', 'CANCELLED', partnerId, tradeId);
    }
  }

  /** Send the open trade's state to the menu, as the game would. */
  private emitMockTrade(): void {
    this.emit('tradeState', JSON.stringify(this.mockTrade));
  }

  /** A change of either offer: a new revision, and both acceptances taken back. */
  private changeMockTrade(): void {
    if (this.mockTrade) {
      this.mockTrade.revision++;
      this.mockTrade.ownConfirmed = false;
      this.mockTrade.partnerConfirmed = false;
      this.emitMockTrade();
    }
  }

  /** The partner adds a stack to their offer, if the same trade is still open, so the window marks it as new. */
  private mockPartnerAdds(tradeId: number): void {
    if (this.mockTrade?.tradeId === tradeId) {
      this.mockTrade.partner = [...this.mockTrade.partner, { name: 'Elven Arrows', count: 24, marks: [], value: 3, weight: 0, gold: false }];
      this.changeMockTrade();
    }
  }

  /** The partner accepts the offers as they stand. */
  private mockPartnerAccepts(): void {
    if (this.mockTrade) {
      this.mockTrade.partnerConfirmed = true;
      this.emitMockTrade();
    }
  }

  /** The partner accepts too, then the exchange runs for a second and completes, unless it is held for a look. */
  private finishMockTrade(): void {
    if (!this.mockTrade?.ownConfirmed) {
      return;
    }
    this.mockTrade.partnerConfirmed = true;
    this.emitMockTrade();
    this.emit('tradeExchanging');
    if (this.holdMockExchange) {
      return;
    }
    const { partnerId, tradeId } = this.mockTrade;
    setTimeout(() => {
      this.mockTrade = null;
      this.emit('tradeEnded', 'COMPLETED', partnerId, tradeId);
    }, 1000);
  }

  /**
   * Show the trade window in one of its states as soon as the page loads, for a look or a screenshot.
   * Read from the page's address: ?trade=empty (nothing offered yet), new (the partner just added a stack),
   * offer (both offer, the partner accepted), choose ("How many?"), exchanging, or invite (the invitation).
   * The menu opens connected, with one other player.
   */
  private playTradeScene(scene: string): void {
    const partner = this.addMockPlayer();
    this.connect('127.0.0.1', 10578, '');
    setTimeout(() => {
      if (scene === 'invite') {
        this.emit('tradeInvited', partner.id);
        return;
      }
      this.active = true;
      this.emit('activate');
      this.openMockTrade(partner.id);
      if (scene === 'empty' && this.mockTrade) {
        this.mockTrade.partner = [];
        this.emitMockTrade();
      }
    }, 500);
    // The partner adds a stack 3 s after the trade opens; the offers below come after that.
    const offerAt = 4000;
    if (['offer', 'choose', 'exchanging'].includes(scene)) {
      setTimeout(() => this.tradeOffer('0:300,3:1,4:2'), offerAt);
    }
    if (scene === 'offer') {
      setTimeout(() => this.mockPartnerAccepts(), offerAt + 2500);
    }
    if (scene === 'choose') {
      setTimeout(() => document.querySelectorAll<HTMLButtonElement>('.trade-row')[4]?.click(), offerAt + 2500);
    }
    if (scene === 'exchanging') {
      this.holdMockExchange = true;
      setTimeout(() => this.tradeConfirm(true), offerAt + 2500);
    }
  }

  setMockVersion(version: string): void {
    this.version = version;
  }

  setMockPlayerName(name: string): void {
    this.playerName = name;
  }

  setShowEvents(show: boolean): void {
    this.showEvents = show;
  }

  addMockPlayer() {
    const newPlayerId = nextPlayerId++;
    const cities = [
      'Whiterun',
      'Dawnstar',
      'Falkreath',
      'Markarth',
      'Morthal',
      'Riften',
      'Solitude',
      'Windhelm',
    ];
    const newPlayer: MockPlayer = {
      name: 'Player ' + newPlayerId,
      id: newPlayerId,
      level: Math.floor(Math.random() * 100),
      health: Math.floor(Math.random() * 100),
      cellName: cities[Math.floor(Math.random() * cities.length)],
      hasOwnParty: false,
      isInGroup: false,
      invited: false,
      invitedLocalPlayer: false,
    };
    playerStore.update(addEntities(newPlayer));
    if (this.connected) {
      this.emit(
        'playerConnected',
        newPlayer.id,
        newPlayer.name,
        newPlayer.level,
        newPlayer.cellName,
      );
      this.emit('setPlayer3dLoaded', newPlayer.id, newPlayer.health);
    }
    // this.emit('setHealth', newPlayer.id, newPlayer.health);
    return newPlayer;
  }

  disconnectMockPlayer(playerId: number) {
    const mockPlayer = playerStore.query(getEntity(playerId));
    if (mockPlayer) {
      if (this.connected) {
        this.emit('playerDisconnected', mockPlayer.id, mockPlayer.name);
      }
      playerStore.update(deleteEntities(mockPlayer.id));
    }
  }

  accteptMockPlayerInvite(playerId: number) {
    playerStore.update(
      updateEntities(playerId, { invited: false, isInGroup: true }),
    );
    this.emit(
      'partyInfo',
      playerStore
        .query(getAllEntities())
        .filter(p => p.isInGroup)
        .map(p => p.id),
      this.localPlayerId,
    );
  }

  inviteToPlayerMockParty(playerId: number) {
    playerStore.update(updateEntities(playerId, { invitedLocalPlayer: true }));
    this.emit('partyInviteReceived', playerId);
  }

  startPlayerMockParty(playerId: number) {
    playerStore.update(
      updateEntities(playerId, { hasOwnParty: true, isInGroup: true }),
    );
  }

  mockPlayerLeaveParty(playerId: number) {
    const player = playerStore.query(getEntity(playerId));

    playerStore.update(
      updateEntities(playerId, {
        hasOwnParty: false,
        invitedLocalPlayer: false,
        isInGroup: false,
      }),
    );
    if (this.connected) {
      if (player.isInGroup) {
        this.emit(
          'partyInfo',
          playerStore
            .query(getAllEntities())
            .filter(p => p.isInGroup)
            .map(p => p.id),
          this.localPlayerId,
        );
      } else if (player.hasOwnParty) {
        this.emit('partyInfo', [], -1);
      }
    }
  }

  updateMockDebugData() {
    const debugData = [
      Math.floor(Math.random() * 100),
      Math.floor(Math.random() * 100),
      Math.floor(Math.random() * 100),
      Math.floor((Math.random() / 4) * 100),
      Math.random() * 100,
      Math.random() * 100,
    ];
    this.emit('debugData', ...debugData);
    return debugData;
  }
}

export function mockSkyrimTogether() {
  (globalThis as any).skyrimtogether = new SkyrimtogetherMock();
}
