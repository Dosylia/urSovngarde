import { Component, EventEmitter, OnDestroy, Output } from '@angular/core';
import { IconDefinition } from '@fortawesome/fontawesome-svg-core';
import {
  faCheck,
  faCoins,
  faFlask,
  faHammer,
  faMagnifyingGlass,
  faSkullCrossbones,
  faWandMagicSparkles,
} from '@fortawesome/free-solid-svg-icons';
import { Subscription, combineLatest, map } from 'rxjs';
import { TradableItem, TradeItem, TradeState } from '../../models/trade';
import { PlayerListService } from '../../services/player-list.service';
import { TradeService } from '../../services/trade.service';

/** The categories the window filters the player's items by; "all" first. */
export const TRADE_CATEGORIES = ['all', 'weapons', 'apparel', 'potions', 'ingredients', 'books', 'misc'] as const;

/** The marks the game puts on a stack, in the order the key lists them, each with its icon. */
export const TRADE_MARK_ICONS: Record<string, IconDefinition> = {
  tempered: faHammer,
  enchanted: faWandMagicSparkles,
  poisoned: faSkullCrossbones,
  brewed: faFlask,
};

/** How long Accept stays locked after any change of either offer, in milliseconds: no one accepts what they did not see. */
const ACCEPT_LOCK_MS = 2000;

/** How long picks just sent win over states that do not show them yet, in milliseconds; after that the game's list wins. */
const SENT_PICKS_MS = 2000;

/**
 * What Accept shows: off when nothing is offered, locked just after a change, ready (the partner has or has not accepted),
 * or accepted by this player, when it takes the acceptance back.
 */
export type AcceptLook = 'off' | 'locked' | 'ready' | 'partnerReady' | 'accepted';

/** The value and weight of a side's offer; stacks whose value is unknown are left out of the value, and `partial` says so. */
export interface TradeTotals {
  value: number;
  weight: number;
  partial: boolean;
}

/** A row of "You give": the offered entry as the game listed it, and the stack it can be pressed as, or null when it is read only. */
export interface GivenRow {
  item: TradeItem;
  stack: TradableItem | null;
}

/**
 * The trade window: the player's items to pick from, both offers, and Accept or Cancel.
 * Every change of the offer is sent whole to the game, which sends back the state both players see.
 */
@Component({
  selector: 'app-trade',
  templateUrl: './trade.component.html',
  styleUrls: ['./trade.component.scss'],
})
export class TradeComponent implements OnDestroy {
  @Output() public done = new EventEmitter<void>();

  public readonly categories = TRADE_CATEGORIES;
  public readonly markIcons = TRADE_MARK_ICONS;
  public readonly markNames = Object.keys(TRADE_MARK_ICONS);
  public readonly icons = { accept: faCheck, search: faMagnifyingGlass, gold: faCoins };
  public category: (typeof TRADE_CATEGORIES)[number] = 'all';
  public search = '';

  /** How many of each listed stack the player picked, by its index. */
  public readonly picks = new Map<number, number>();

  /** The stack whose "How many?" is open, or null. */
  public choosing: TradableItem | null = null;
  public choosingCount = 0;

  /** The rows of "You give", drawn from the game's own offer list at each state. */
  public given: GivenRow[] = [];

  public acceptLocked = false;
  /** Counts the locks, so the draining line under Accept starts again at each one. */
  public lockRun = 0;

  public readonly state$ = this.tradeService.state.asObservable();
  public readonly exchanging$ = this.tradeService.exchanging.asObservable();
  public readonly partnerName$ = combineLatest([this.tradeService.state, this.playerListService.playerList]).pipe(
    map(([state, list]) => list?.players.find(p => p.id === state?.partnerId)?.name ?? ''),
  );

  private lastRevision = -1;
  /** The partner's offer as the last revision showed it, to tell which rows the next one added or changed. */
  private lastPartner: TradeItem[] | null = null;
  /** The partner's rows the latest revision added or changed, by their key, while Accept is locked. */
  private newPartnerKeys = new Set<string>();
  /** The picks last sent and when, kept until a state shows them, so a late state cannot drop a fresh pick. */
  private sentPicks: Map<number, number> | null = null;
  private sentAt = 0;
  private lockTimer: ReturnType<typeof setTimeout> | null = null;
  private readonly subscriptions = new Subscription();

  /** Follow the open trade; the window closes when its trade ends. */
  public constructor(
    private readonly tradeService: TradeService,
    private readonly playerListService: PlayerListService,
  ) {
    this.subscriptions.add(this.tradeService.state.subscribe(state => this.onState(state)));
  }

  /** Closing the window, or the whole menu, cancels a trade that has not started its exchange. */
  public ngOnDestroy(): void {
    this.subscriptions.unsubscribe();
    if (this.lockTimer) {
      clearTimeout(this.lockTimer);
    }
    if (this.tradeService.state.value && !this.tradeService.exchanging.value) {
      this.tradeService.cancel();
    }
  }

  /** The player's stacks in the chosen category whose name holds the search. */
  public visibleItems(state: TradeState): TradableItem[] {
    const search = this.search.trim().toLowerCase();
    return state.tradable.filter(
      item => (this.category === 'all' || item.category === this.category) && (!search || item.name.toLowerCase().includes(search)),
    );
  }

  /**
   * A press on a stack: one item toggles in or out; a bigger stack opens "How many?".
   * The dialog opens with no more than the stack holds, since the offer can outgrow a stack the player used from.
   */
  public pick(item: TradableItem): void {
    if (item.count === 1) {
      this.setPick(item, this.picks.get(item.index) ? 0 : 1);
      return;
    }
    this.choosing = item;
    this.setChoosingCount(this.picks.get(item.index) ?? 0);
  }

  /** Change the count in "How many?" by a step, kept between 0 and what is held. */
  public step(by: number): void {
    if (this.choosing) {
      this.setChoosingCount(this.choosingCount + by);
    }
  }

  /** Set the count in "How many?", kept between 0 and what is held; the slider sets it this way. */
  public setChoosingCount(count: number): void {
    if (this.choosing) {
      this.choosingCount = Math.max(0, Math.min(this.choosing.count, Math.round(count)));
    }
  }

  /** How far along the slider the count in "How many?" is, as a percentage, for its gold fill. */
  public choosingFill(): number {
    return this.choosing && this.choosing.count > 0 ? (100 * this.choosingCount) / this.choosing.count : 0;
  }

  /** What the button that closes "How many?" with its count says: offer some, offer none, or take out what was offered. */
  public chooseLabelKey(): string {
    if (this.choosingCount > 0) {
      return 'COMPONENT.TRADE.OFFER';
    }
    return this.choosing && this.picks.get(this.choosing.index) ? 'COMPONENT.TRADE.TAKE_OUT' : 'COMPONENT.TRADE.OFFER_NONE';
  }

  /** Close "How many?" with its count, or without it. */
  public closeChoosing(keep: boolean): void {
    if (this.choosing && keep) {
      this.setPick(this.choosing, this.choosingCount);
    }
    this.choosing = null;
  }

  /** Accept both offers as they stand, or take the acceptance back. */
  public toggleAccept(state: TradeState): void {
    this.tradeService.confirm(!state.ownConfirmed);
  }

  /** Cancel the trade for both players. */
  public cancel(): void {
    this.tradeService.cancel();
  }

  /** Which of its five looks Accept wears; it can be pressed only when ready or accepted. */
  public acceptLook(state: TradeState): AcceptLook {
    if (state.own.length === 0 && state.partner.length === 0) {
      return 'off';
    }
    if (this.acceptLocked) {
      return 'locked';
    }
    if (state.ownConfirmed) {
      return 'accepted';
    }
    return state.partnerConfirmed ? 'partnerReady' : 'ready';
  }

  /** The value and weight of a side's offer; the value is partial when any stack's value is unknown. */
  public totals(items: TradeItem[]): TradeTotals {
    return items.reduce(
      (sum, item) => ({
        value: sum.value + (item.value >= 0 ? item.value * item.count : 0),
        weight: sum.weight + item.weight * item.count,
        partial: sum.partial || item.value < 0,
      }),
      { value: 0, weight: 0, partial: false },
    );
  }

  /** True when the latest revision added or changed this row of the partner's offer, while Accept is locked. */
  public isNew(item: TradeItem): boolean {
    return this.newPartnerKeys.has(this.rowKey(item));
  }

  /** Keep each row by its stack's index, so a new state does not redraw the whole list. */
  public trackItem(_: number, item: TradableItem): number {
    return item.index;
  }

  /** Keep each row of "You give" by what it is, so a new state does not redraw the whole list. */
  public trackGiven(_: number, row: GivenRow): string {
    return row.stack ? `${row.stack.index}` : row.item.name;
  }

  /** Set how many of a stack the player offers, then send the whole offer to the game. */
  private setPick(item: TradableItem, count: number): void {
    if (count > 0) {
      this.picks.set(item.index, count);
    } else {
      this.picks.delete(item.index);
    }
    this.sentPicks = new Map(this.picks);
    this.sentAt = Date.now();
    this.tradeService.setOffer(this.picks);
  }

  /**
   * Every state sets the picks from the game's list, redraws "You give" and checks the stack in "How many?".
   * A new revision also marks the partner's changed rows and locks Accept for a moment.
   * No trade closes the window.
   */
  private onState(state: TradeState | null): void {
    if (!state) {
      this.done.next();
      return;
    }
    this.followOffer(state);
    this.given = this.matchGiven(state);
    this.followChoosing(state);
    if (state.revision !== this.lastRevision) {
      this.lastRevision = state.revision;
      this.markNewPartnerRows(state.partner);
      this.lockAccept();
    }
  }

  /**
   * Set the picks to what the game says is offered, since the list's indexes change with the inventory.
   * Picks just sent stay while states that do not show them yet arrive, for a short while.
   */
  private followOffer(state: TradeState): void {
    if (this.sentPicks && !this.shows(state, this.sentPicks) && Date.now() - this.sentAt < SENT_PICKS_MS) {
      return;
    }
    this.sentPicks = null;
    this.picks.clear();
    for (const item of state.tradable) {
      if (item.offered > 0) {
        this.picks.set(item.index, item.offered);
      }
    }
  }

  /**
   * Draw "You give" from the game's own offer list, which keeps entries the stacks no longer show, such as an item equipped since.
   * Each entry is matched to a listed stack of the same kind, an offered one first, only to make its row pressable.
   */
  private matchGiven(state: TradeState): GivenRow[] {
    const unused = [...state.tradable].sort((a, b) => Number(b.offered > 0) - Number(a.offered > 0));
    return state.own.map(item => {
      const at = unused.findIndex(stack => this.rowKey(stack) === this.rowKey(item));
      return { item, stack: at < 0 ? null : unused.splice(at, 1)[0] };
    });
  }

  /**
   * Keep "How many?" on the stack the game lists now, found again by its index.
   * It closes when that stack is gone or its name or count changed, so a pick never uses an old index or count.
   */
  private followChoosing(state: TradeState): void {
    if (!this.choosing) {
      return;
    }
    const index = this.choosing.index;
    const stack = state.tradable.find(item => item.index === index);
    if (!stack || stack.name !== this.choosing.name || stack.count !== this.choosing.count) {
      this.choosing = null;
      return;
    }
    this.choosing = stack;
  }

  /** True when the state's list offers exactly these picks. */
  private shows(state: TradeState, picks: Map<number, number>): boolean {
    const offered = state.tradable.filter(item => item.offered > 0);
    return offered.length === picks.size && offered.every(item => picks.get(item.index) === item.offered);
  }

  /**
   * Mark the partner's rows whose count differs from the previous revision's, new rows included.
   * Rows marked by an earlier change stay marked while Accept is still locked; the lock's end clears them all.
   * The first state marks nothing: the whole window is new then.
   */
  private markNewPartnerRows(partner: TradeItem[]): void {
    const now = this.countsByKey(partner);
    const before = this.lastPartner ? this.countsByKey(this.lastPartner) : now;
    const changed = [...now.keys()].filter(key => now.get(key) !== before.get(key));
    this.newPartnerKeys = new Set([...(this.acceptLocked ? this.newPartnerKeys : []), ...changed]);
    this.lastPartner = partner;
  }

  /** The count of each kind of row in an offer, by its key. */
  private countsByKey(items: TradeItem[]): Map<string, number> {
    const counts = new Map<string, number>();
    for (const item of items) {
      const key = this.rowKey(item);
      counts.set(key, (counts.get(key) ?? 0) + item.count);
    }
    return counts;
  }

  /** What tells one kind of stack from another across revisions and lists: its name, its marks, and whether it is gold. */
  private rowKey(item: TradeItem): string {
    return `${item.name}|${item.marks.join(',')}|${item.gold}`;
  }

  /** Lock Accept for a moment, so no one accepts an offer that just changed; the partner's new rows stay marked as long. */
  private lockAccept(): void {
    this.acceptLocked = true;
    this.lockRun++;
    if (this.lockTimer) {
      clearTimeout(this.lockTimer);
    }
    this.lockTimer = setTimeout(() => {
      this.acceptLocked = false;
      this.newPartnerKeys = new Set();
    }, ACCEPT_LOCK_MS);
  }
}
