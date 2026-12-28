import { Injectable, OnDestroy } from '@angular/core';
import { TranslocoService } from '@ngneat/transloco';
import { BehaviorSubject, Subscription } from 'rxjs';
import { Player } from '../models/player';
import { PlayerList } from '../models/player-list';
import { PlayerManagerTab } from '../models/player-manager-tab.enum';
import { View } from '../models/view.enum';
import { UiRepository } from '../store/ui.repository';
import { ClientService } from './client.service';
import { PopupNotificationService } from './popup-notification.service';

/** How long the server keeps a party invite before dropping it (PartyService::OnPartyInvite on the server). */
const cPartyInviteLifetimeMs = 60_000;

@Injectable({
  providedIn: 'root',
})
export class PlayerListService implements OnDestroy {
  public playerList = new BehaviorSubject<PlayerList | undefined>(undefined);

  private debugSubscription: Subscription;
  private connectionSubscription: Subscription;
  private playerConnectedSubscription: Subscription;
  private playerDisconnectedSubscription: Subscription;
  private memberKickedSubscription: Subscription;
  private cellSubscription: Subscription;
  private partyInviteReceivedSubscription: Subscription;

  private isConnect = false;

  /** One timer per invited player id, firing when the server drops that invite. */
  private inviteExpiryTimers = new Map<number, ReturnType<typeof setTimeout>>();

  constructor(
    private readonly clientService: ClientService,
    private readonly popupNotificationService: PopupNotificationService,
    private readonly uiRepository: UiRepository,
    private readonly translocoService: TranslocoService,
  ) {
    this.onDebug();
    this.onConnectionStateChanged();
    this.onPlayerConnected();
    this.onPlayerDisconnected();
    this.onMemberKicked();
    this.onCellChange();
    this.onPartyInviteReceived();
  }

  ngOnDestroy() {
    this.debugSubscription.unsubscribe();
    this.connectionSubscription.unsubscribe();
    this.playerConnectedSubscription.unsubscribe();
    this.playerDisconnectedSubscription.unsubscribe();
    this.cellSubscription.unsubscribe();
    this.partyInviteReceivedSubscription.unsubscribe();
  }

  private onDebug() {
    this.debugSubscription = this.clientService.debugChange.subscribe(() => {
      console.log(this.playerList);
    });
  }

  private onConnectionStateChanged() {
    this.connectionSubscription =
      this.clientService.connectionStateChange.subscribe((connect: boolean) => {
        if (this.isConnect == connect) {
          return;
        }
        this.isConnect = connect;
        this.playerList.next(undefined);

        this.updatePlayerList();
      });
  }

  private onPlayerConnected() {
    this.playerConnectedSubscription =
      this.clientService.playerConnectedChange.subscribe((player: Player) => {
        const playerList = this.getPlayerList();

        if (playerList) {
          playerList.players.push(player);

          this.playerList.next(playerList);
        }
      });
  }

  private onPlayerDisconnected() {
    this.playerDisconnectedSubscription =
      this.clientService.playerDisconnectedChange.subscribe(
        (playerDisco: Player) => {
          const playerList = this.getPlayerList();

          if (playerList) {
            playerList.players = playerList.players.filter(
              player => player.id !== playerDisco.id,
            );

            this.playerList.next(playerList);
          }
        },
      );
  }

  private onMemberKicked() {
    this.memberKickedSubscription =
      this.clientService.memberKickedChange.subscribe((playerId: number) => {
        const kickedPlayer = this.getPlayerById(playerId);
        if (kickedPlayer) {
          kickedPlayer.hasBeenInvited = false;
          this.updatePlayerList();
        }
      });
  }

  private onCellChange() {
    this.cellSubscription = this.clientService.cellChange.subscribe(
      (player: Player) => {
        const playerList = this.getPlayerList();

        if (playerList) {
          const p = this.getPlayerById(player.id);
          if (p) {
            p.cellName = player.cellName;
          }
        }
      },
    );
  }

  private onPartyInviteReceived() {
    this.partyInviteReceivedSubscription =
      this.clientService.partyInviteReceivedChange.subscribe(
        async (inviterId: number) => {
          const playerList = this.getPlayerList();

          if (playerList) {
            const invitingPlayer = this.getPlayerById(inviterId);
            invitingPlayer.hasInvitedLocalPlayer = true;
            this.playerList.next(playerList);
            this.popupNotificationService.addPartyInvite(
              invitingPlayer.name,
              () => this.acceptPartyInvite(inviterId),
            );
          }
        },
      );
  }

  public getLocalPlayer(): Player {
    let localPlayerId = this.clientService.localPlayerId;
    return this.getPlayerById(localPlayerId);
  }

  public getPlayerList() {
    return this.createPlayerList(this.playerList.getValue());
  }

  public getListLength(): number {
    return this.getPlayerList() ? this.getPlayerList().players.length : 0;
  }

  private createPlayerList(playerList: PlayerList | undefined) {
    if (!playerList) {
      playerList = new PlayerList();
      this.playerList.next(playerList);
    }
    return this.playerList.getValue();
  }

  public updatePlayerList() {
    this.playerList.next(this.playerList.getValue());
  }

  public sendPartyInvite(inviteeId: number) {
    const playerList = this.getPlayerList();

    if (playerList) {
      this.getPlayerById(inviteeId).hasBeenInvited = true;

      this.updatePlayerList();

      this.clientService.createPartyInvite(inviteeId);
      this.restartInviteExpiry(inviteeId);
    }
  }

  /** Re-enables the invitee's Invite button once the server has dropped the invite, so a declined or missed invite can be sent again. */
  private restartInviteExpiry(inviteeId: number) {
    clearTimeout(this.inviteExpiryTimers.get(inviteeId));
    this.inviteExpiryTimers.set(
      inviteeId,
      setTimeout(() => this.endInvite(inviteeId), cPartyInviteLifetimeMs),
    );
  }

  /** Marks the invitee as no longer invited, if they are still on the server. */
  private endInvite(inviteeId: number) {
    this.inviteExpiryTimers.delete(inviteeId);
    const invitee = this.getPlayerById(inviteeId);
    if (invitee) {
      invitee.hasBeenInvited = false;
      this.updatePlayerList();
    }
  }

  public acceptPartyInvite(inviterId: number) {
    const playerList = this.getPlayerList();

    if (playerList) {
      this.getPlayerById(inviterId).hasInvitedLocalPlayer = false;

      this.clientService.acceptPartyInvite(inviterId);

      this.playerList.next(playerList);
    }
  }

  public getPlayerById(playerId: number): Player {
    return this.getPlayerList().players.find(player => player.id === playerId);
  }

  public resetHasBeenInvitedFlags() {
    const playerList = this.getPlayerList();

    if (playerList) {
      for (const player of playerList.players) {
        player.hasBeenInvited = false;
      }

      this.updatePlayerList();
    }
  }
}
