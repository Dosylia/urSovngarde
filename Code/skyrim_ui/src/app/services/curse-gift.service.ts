import { Injectable, OnDestroy } from '@angular/core';
import { BehaviorSubject, Subscription } from 'rxjs';
import { ClientService } from './client.service';

/** The curses a player can ask another for; the numbers are the client's CurseGift values. */
export enum CurseGift {
  VampireBite = 0,
  VampireLordBite = 1,
  WerewolfBlood = 2,
}

/** How long an ask waits for an answer, as the server keeps it (cCurseAskWait). */
const ASK_WAIT_MS = 60000;

/**
 * List the asks this player can make of another: each curse the other can pass on and this player may take.
 *
 * @param toGive The curses the other player can pass on, as bits of CurseGift values.
 * @param toTake The curses this player may take, as bits of CurseGift values.
 */
export function askableCurses(toGive: number, toTake: number): CurseGift[] {
  const kinds = [
    CurseGift.VampireBite,
    CurseGift.VampireLordBite,
    CurseGift.WerewolfBlood,
  ];
  return kinds.filter(kind => (toGive & toTake & (1 << kind)) !== 0);
}

/**
 * Asking other players for vampirism or lycanthropy, and the asks for this player's curses that wait for an answer.
 * The games say which curses each player can pass on and which ones this player may take, so the page offers only the asks that can work.
 * The games check again when an ask is made and when it is answered.
 */
@Injectable({
  providedIn: 'root',
})
export class CurseGiftService implements OnDestroy {
  /** Asks for this player's curses, by the asker's player id. */
  public readonly asks = new BehaviorSubject<Map<number, CurseGift>>(new Map());

  /** The curses each other player can pass on now, as bits of CurseGift values, by player id; a player not listed has none. */
  public readonly toGive = new BehaviorSubject<Map<number, number>>(new Map());

  /** The curses this player may take now, as bits of CurseGift values. */
  public readonly toTake = new BehaviorSubject<number>(0);

  /** Each waiting ask's stamp, by the asker's player id: a timer drops only the ask it was started for. */
  private readonly askStamps = new Map<number, number>();
  private nextStamp = 0;

  private readonly subscriptions: Subscription[];

  constructor(private readonly clientService: ClientService) {
    this.subscriptions = [
      this.clientService.curseGiftAskedChange.subscribe(({ askerId, kind }) =>
        this.keepAsk(askerId, kind),
      ),
      this.clientService.curseGiftEndedChange.subscribe(askerId =>
        this.dropAsk(askerId),
      ),
      this.clientService.cursesToGiveChange.subscribe(({ playerId, curses }) =>
        this.keepCursesToGive(playerId, curses),
      ),
      this.clientService.cursesToTakeChange.subscribe(curses =>
        this.toTake.next(curses),
      ),
      this.clientService.playerDisconnectedChange.subscribe(player =>
        this.keepCursesToGive(player.id, 0),
      ),
      this.clientService.connectionStateChange.subscribe(connected => {
        if (!connected) {
          this.askStamps.clear();
          this.asks.next(new Map());
          this.toGive.next(new Map());
          this.toTake.next(0);
        }
      }),
    ];
  }

  /** Stops listening to the game. */
  ngOnDestroy() {
    this.subscriptions.forEach(subscription => subscription.unsubscribe());
  }

  /** Ask another player for a curse. */
  public ask(giverId: number, kind: CurseGift) {
    this.clientService.askCurseGift(giverId, kind);
  }

  /** Answer the ask that waits from that player; nothing when none waits. */
  public answer(askerId: number, accept: boolean) {
    const kind = this.asks.value.get(askerId);
    if (kind === undefined) {
      return;
    }
    this.dropAsk(askerId);
    this.clientService.answerCurseGift(askerId, kind, accept);
  }

  /** Show an ask until it is answered or runs out; a later ask from the same player gets its own full wait. */
  private keepAsk(askerId: number, kind: CurseGift) {
    const stamp = ++this.nextStamp;
    this.askStamps.set(askerId, stamp);
    const asks = new Map(this.asks.value);
    asks.set(askerId, kind);
    this.asks.next(asks);
    setTimeout(() => {
      if (this.askStamps.get(askerId) === stamp) {
        this.dropAsk(askerId);
      }
    }, ASK_WAIT_MS);
  }

  /** Keep which curses that player can pass on; none takes the player off the list. */
  private keepCursesToGive(playerId: number, curses: number) {
    const toGive = new Map(this.toGive.value);
    if (curses === 0) {
      toGive.delete(playerId);
    } else {
      toGive.set(playerId, curses);
    }
    this.toGive.next(toGive);
  }

  /** Take that player's ask away from the list; nothing when none waits. */
  private dropAsk(askerId: number) {
    this.askStamps.delete(askerId);
    if (!this.asks.value.has(askerId)) {
      return;
    }
    const asks = new Map(this.asks.value);
    asks.delete(askerId);
    this.asks.next(asks);
  }
}
