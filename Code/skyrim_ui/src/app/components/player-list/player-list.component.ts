import { ChangeDetectionStrategy, Component } from '@angular/core';
import { combineLatest, Observable, pluck, ReplaySubject, share } from 'rxjs';
import { map } from 'rxjs/operators';
import { ClientService } from 'src/app/services/client.service';
import {
  askableCurses,
  CurseGift,
  CurseGiftService,
} from 'src/app/services/curse-gift.service';
import { GroupService } from 'src/app/services/group.service';
import { PlayerListService } from 'src/app/services/player-list.service';
import { SettingService } from 'src/app/services/setting.service';
import { VoiceService } from 'src/app/services/voice.service';
import { Player } from '../../models/player';

@Component({
  selector: 'app-player-list',
  templateUrl: './player-list.component.html',
  styleUrls: ['./player-list.component.scss'],
  changeDetection: ChangeDetectionStrategy.OnPush,
})
export class PlayerListComponent {
  playerList$: Observable<
    (Player & {
      isMember: boolean;
      curseAsk?: CurseGift;
      askableCurses: CurseGift[];
    })[]
  >;
  readonly curseGift = CurseGift;
  playerListLength$: Observable<number>;
  isPartyLeader$: Observable<boolean>;
  voiceEnabled$ = this.settingService.settings.voiceEnabled.asObservable();
  mutedNames$ = this.voiceService.mutedNames.asObservable();

  constructor(
    private readonly playerListService: PlayerListService,
    private readonly clientService: ClientService,
    private readonly groupService: GroupService,
    private readonly settingService: SettingService,
    private readonly voiceService: VoiceService,
    private readonly curseGiftService: CurseGiftService,
  ) {
    this.playerList$ = combineLatest([
      this.playerListService.playerList.asObservable().pipe(pluck('players')),
      this.groupService.group.asObservable().pipe(pluck('members')),
      this.curseGiftService.asks.asObservable(),
      this.curseGiftService.toGive.asObservable(),
      this.curseGiftService.toTake.asObservable(),
    ]).pipe(
      map(([players, members, curseAsks, toGive, toTake]) => {
        if (!players) {
          return [];
        }
        return players.map(player => ({
          ...player,
          isMember: members.includes(player.id),
          curseAsk: curseAsks.get(player.id),
          askableCurses: askableCurses(toGive.get(player.id) ?? 0, toTake),
        }));
      }),
      share({
        connector: () => new ReplaySubject(1),
        resetOnRefCountZero: true,
      }),
    );
    this.playerListLength$ = this.playerList$.pipe(
      map(players => players?.length ?? 0),
    );
    this.isPartyLeader$ = this.groupService.group.asObservable().pipe(
      map(
        group =>
          group.isEnabled && group.owner == this.clientService.localPlayerId,
      ),
      share({
        connector: () => new ReplaySubject(1),
        resetOnRefCountZero: true,
      }),
    );
  }

  public sendPartyInvite(inviteeId: number) {
    this.playerListService.sendPartyInvite(inviteeId);
  }

  /** Ask that player for a curse; the row offers only the asks the games allow, and the game checks again. */
  public askCurse(giverId: number, kind: CurseGift) {
    this.curseGiftService.ask(giverId, kind);
  }

  /** Give or refuse the curse that player asked for. */
  public answerCurse(askerId: number, accept: boolean) {
    this.curseGiftService.answer(askerId, accept);
  }

  public toggleMute(name: string) {
    this.voiceService.toggleMute(name);
  }
}
