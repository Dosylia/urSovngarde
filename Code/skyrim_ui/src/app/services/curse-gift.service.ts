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
 * Asking other players for vampirism or lycanthropy, and the asks for this player's curses that wait for an answer.
 * The game checks who may give and take what; the page only shows the buttons.
 */
@Injectable({
  providedIn: 'root',
})
export class CurseGiftService implements OnDestroy {
  /** Asks for this player's curses, by the asker's player id. */
  public readonly asks = new BehaviorSubject<Map<number, CurseGift>>(new Map());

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
      this.clientService.connectionStateChange.subscribe(connected => {
        if (!connected) {
          this.askStamps.clear();
          this.asks.next(new Map());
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
