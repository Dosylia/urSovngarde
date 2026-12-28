import { Overlay } from '@angular/cdk/overlay';
import { Component, OnInit, ViewChild } from '@angular/core';
import {
  faArrowRightToBracket,
  faCheck,
  faEye,
  faFlag,
  faGear,
  faList,
  faPowerOff,
  faRotateRight,
  faUserPlus,
  faUsers,
} from '@fortawesome/free-solid-svg-icons';
import { TranslocoService } from '@ngneat/transloco';
import { combineLatest, pairwise, takeUntil } from 'rxjs';
import { environment } from '../../../environments/environment';
import { fadeInOutActiveAnimation } from '../../animations/fade-in-out-active.animation';
import { PlayerManagerTab } from '../../models/player-manager-tab.enum';
import { View } from '../../models/view.enum';
import { ClientService } from '../../services/client.service';
import { CurseGiftService } from '../../services/curse-gift.service';
import { DestroyService } from '../../services/destroy.service';
import { ErrorService } from '../../services/error.service';
import { GroupService } from '../../services/group.service';
import { PlayerListService } from '../../services/player-list.service';
import { PopupNotificationService } from '../../services/popup-notification.service';
import {
  SettingService,
  fontSizeToPixels,
} from '../../services/setting.service';
import { Sound, SoundService } from '../../services/sound.service';
import { StoreService } from '../../services/store.service';
import { UiRepository } from '../../store/ui.repository';
import { ChatComponent } from '../chat/chat.component';
import { GroupComponent } from '../group/group.component';
import { controlsAnimation } from './controls.animation';
import { notificationsAnimation } from './notifications.animation';
import { map } from 'rxjs/operators';
import { VoiceService } from '../../services/voice.service';
import { TradeService } from '../../services/trade.service';
import { PopupNotification } from '../../models/popup-notification';
import { JoinService } from '../../services/join.service';

const REVEAL_EFFECT_DURATION_MS = 10000 // todo: pass value from C++?

@Component({
  selector: 'app-root',
  templateUrl: './root.component.html',
  styleUrls: ['./root.component.scss'],
  animations: [
    controlsAnimation,
    fadeInOutActiveAnimation,
    notificationsAnimation,
  ],
  host: { 'data-app-root-game': environment.game.toString() },
  providers: [DestroyService],
})
export class RootComponent implements OnInit {
  /* ### ENUMS ### */
  readonly RootView = View;
  readonly PlayerManagerTab = PlayerManagerTab;

  readonly icons = {
    join: faUserPlus,
    rejoin: faRotateRight,
    connect: faArrowRightToBracket,
    servers: faList,
    settings: faGear,
    players: faUsers,
    party: faFlag,
    reveal: faEye,
    done: faCheck,
    disconnect: faPowerOff,
  };

  view$ = this.uiRepository.view$;

  connected$ = this.client.connectionStateChange.asObservable();
  menuOpen$ = this.client.openingMenuChange.asObservable();
  inGame$ = this.client.inGameStateChange.asObservable();
  active$ = this.client.activationStateChange.asObservable();
  // Where the open menu is shown, for styles that differ per surface; null while closed.
  openSurface$ = combineLatest([this.active$, this.client.surfaceChange]).pipe(
    map(([active, surface]) => (active && surface ? surface : null)),
  );
  connectionInProgress$ = this.client.isConnectionInProgressChange.asObservable();
  version$ = this.client.versionSet.asObservable();
  hasError$ = this.errorService.error$.pipe(map(error => !!error));
  // While this player hosts from the launcher, the code friends need.
  hostingCode$ = this.joinService.state.pipe(map(state => state?.hosting?.code ?? ''));
  revealing = false;

  playerCount$ = this.playerListService.playerList.pipe(
    map(list => list?.players.length ?? 0),
  );
  playersInfo$ = this.playerCount$.pipe(
    map(count =>
      count === 0
        ? 'COMPONENT.ROOT.PLAYERS_NONE'
        : count === 1
        ? 'COMPONENT.ROOT.PLAYERS_ONE'
        : 'COMPONENT.ROOT.PLAYERS_MANY',
    ),
  );
  inviteCount$ = this.playerListService.playerList.pipe(
    map(list => list?.players.filter(player => player.hasInvitedLocalPlayer).length ?? 0),
  );
  partySize$ = this.groupService.group.pipe(map(group => group?.members.length ?? 0));
  partyInfo$ = this.groupService.group.pipe(
    map(group =>
      !group?.isEnabled
        ? 'COMPONENT.ROOT.PARTY_NONE'
        : group.owner === this.client.localPlayerId
        ? 'COMPONENT.ROOT.PARTY_LEADER'
        : 'COMPONENT.ROOT.PARTY_MEMBER',
    ),
  );

  // The other players and the round trip time, as the status chip shows them.
  connectionDetail$ = combineLatest([
    this.playerCount$,
    this.client.debugDataChange,
  ]).pipe(
    map(([count, debug]) =>
      [this.client.host, `${count + 1} ${this.translocoService.translate('COMPONENT.ROOT.STATUS.PLAYERS')}`, debug.RTT ? `${debug.RTT} ms` : '']
        .filter(part => !!part)
        .join(' · '),
    ),
  );

  @ViewChild('chat') private chatComp!: ChatComponent;
  @ViewChild(GroupComponent) private groupComponent: GroupComponent;

  public constructor(
    private readonly destroy$: DestroyService,
    public readonly client: ClientService,
    private readonly sound: SoundService,
    private readonly uiRepository: UiRepository,
    private readonly translocoService: TranslocoService,
    private readonly settingService: SettingService,
    private readonly errorService: ErrorService,
    private readonly groupService: GroupService,
    private readonly playerListService: PlayerListService,
    private readonly popupNotificationService: PopupNotificationService,
    private readonly storeService: StoreService,
    public readonly overlay: Overlay, // used for mockup
    private readonly voiceService: VoiceService, // sends the voice settings to the game from the start
    private readonly joinService: JoinService,
    private readonly tradeService: TradeService,
    private readonly curseGiftService: CurseGiftService, // keeps the asks and what each player can pass on from the start, before the player list first opens
  ) {
    this.translocoService.setActiveLang(
      this.settingService.settings.language.getValue(),
    );
  }

  /** The trade invitation popups still showing, by the inviting player's server id. */
  private readonly tradeInvitePopups = new Map<number, PopupNotification>();

  /** The last server this menu joined, for the Rejoin button. */
  public get lastServer(): string {
    return this.storeService.get('last_joined_address', '');
  }

  public ngOnInit(): void {
    this.onInGameStateSubscription();
    this.onActivationStateSubscription();
    this.onFontSizeSubscription();
    this.onConnectionToasts();
    this.onTradeSubscriptions();
  }

  /**
   * An open trade shows its window while the menu is open; one that opens while the menu is shut waits for it (the game says so on the HUD).
   * No trade closes the window. An invitation shows a popup with Accept and Decline, taken away when the invitation ends.
   * An end says why in a toast; a lost connection already has its own.
   */
  private onTradeSubscriptions(): void {
    this.tradeService.state.pipe(takeUntil(this.destroy$)).subscribe(state => {
      const showing = this.uiRepository.getView() === View.TRADE;
      if (!state && showing) {
        this.closeView();
      } else if (state && !showing && this.client.activationStateChange.value) {
        this.setView(View.TRADE);
      }
    });
    this.tradeService.invitation.pipe(takeUntil(this.destroy$)).subscribe(inviterId => {
      if (inviterId !== null) {
        this.showTradeInvite(inviterId);
      }
    });
    this.tradeService.ended.pipe(takeUntil(this.destroy$)).subscribe(end => {
      this.removeTradeInvites(end.reasonKey === 'DISCONNECTED' ? null : end.partnerId);
      if (end.reasonKey !== 'DISCONNECTED') {
        const name = this.playerNameOrStandIn(end.partnerId);
        this.popupNotificationService.addToast(`COMPONENT.TRADE.END.${end.reasonKey}`, { name }, this.tradeEndKind(end.reasonKey));
      }
    });
  }

  /** How a trade's end is framed: green when done, red when it failed, gold for every other end. */
  private tradeEndKind(reasonKey: string): 'ok' | 'bad' | null {
    if (reasonKey === 'COMPLETED') {
      return 'ok';
    }
    return reasonKey === 'FAILED' ? 'bad' : null;
  }

  /** A connected player's name by server id, or "The other player" when the list does not hold them yet, to start a sentence. */
  private playerNameOrStandIn(playerId: number): string {
    const name = this.playerListService.playerList.value?.players.find(p => p.id === playerId)?.name;
    return name || this.translocoService.translate('COMPONENT.TRADE.THE_OTHER_PLAYER_START');
  }

  /** Show a player's invitation as a popup whose buttons answer that player. */
  private showTradeInvite(inviterId: number): void {
    this.removeTradeInvites(inviterId);
    const name = this.playerNameOrStandIn(inviterId);
    const answer = (accept: boolean) => {
      this.tradeInvitePopups.delete(inviterId);
      this.tradeService.answer(inviterId, accept);
    };
    const popup = this.popupNotificationService.addTradeInvite(name, () => answer(true), () => answer(false));
    this.tradeInvitePopups.set(inviterId, popup);
  }

  /** Take away the invitation popup of one player, or of every player when null. */
  private removeTradeInvites(inviterId: number | null): void {
    for (const [id, popup] of [...this.tradeInvitePopups]) {
      if (inviterId === null || id === inviterId) {
        this.popupNotificationService.removeMessage(popup);
        this.tradeInvitePopups.delete(id);
      }
    }
  }

  public onInGameStateSubscription() {
    this.client.inGameStateChange
      .pipe(takeUntil(this.destroy$))
      .subscribe(state => {
        if (!state) {
          this.closeView();
        }
      });
  }

  public onActivationStateSubscription() {
    this.client.activationStateChange
      .pipe(takeUntil(this.destroy$))
      .subscribe(state => {
        if (
          this.client.inGameStateChange.getValue() &&
          state &&
          !this.uiRepository.isViewOpen()
        ) {
          setTimeout(() => this.chatComp.focus(), 100);
        }
        if (!state) {
          this.closeView();
        } else if (this.tradeService.state.value) {
          // A trade that opened while the menu was shut shows as soon as the menu opens.
          this.setView(View.TRADE);
        }
      });
  }

  public onFontSizeSubscription() {
    this.settingService.settings.fontSize
      .pipe(
        takeUntil(this.destroy$),
        map(size => fontSizeToPixels[size]),
      )
      .subscribe(size => {
        document.documentElement.setAttribute('style', `font-size: ${size}px;`);
      });
  }

  // Joining and leaving show at the top of the panel, whichever window started them.
  public onConnectionToasts() {
    this.client.connectionStateChange
      .pipe(pairwise(), takeUntil(this.destroy$))
      .subscribe(([was, now]) => {
        if (!was && now) {
          this.popupNotificationService.addToast(
            this.client.host ? 'COMPONENT.ROOT.TOAST.CONNECTED_TO' : 'COMPONENT.ROOT.TOAST.CONNECTED',
            { address: this.client.host },
          );
        } else if (was && !now) {
          this.popupNotificationService.addToast('COMPONENT.ROOT.TOAST.DISCONNECTED');
        }
      });
  }

  public setView(view: View | null) {
    this.uiRepository.openView(view);

    if (view) {
      this.sound.play(Sound.Focus);
    } else if (this.chatComp) {
      this.chatComp.focus();
    }
  }

  public openPlayerManager(tab: PlayerManagerTab) {
    this.uiRepository.openPlayerManagerTab(tab);
    this.setView(View.PLAYER_MANAGER);
  }

  public rejoin() {
    this.uiRepository.openConnectNow(this.lastServer);
    this.sound.play(Sound.Focus);
  }

  public closeView() {
    this.uiRepository.openView(null);
  }

  public reconnect(): void {
    this.client.reconnect();
  }

  public revealPlayers(): void {
    if (this.revealing)
      return;

    this.revealing = true;
    setTimeout(() => { this.revealing = false }, REVEAL_EFFECT_DURATION_MS);

    this.sound.play(Sound.Focus);
    this.popupNotificationService.addToast('COMPONENT.ROOT.TOAST.REVEALING');
    this.client.revealPlayers();
  }
}
