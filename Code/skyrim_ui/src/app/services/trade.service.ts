import { Injectable, NgZone, OnDestroy } from '@angular/core';
import { BehaviorSubject, Subject } from 'rxjs';
import { TradeState } from '../models/trade';

/** A trade or invitation that ended, as the game said. */
export interface TradeEnd {
  /** Why, as a text key under COMPONENT.TRADE.END. */
  reasonKey: string;
  partnerId: number;
  /** The trade that ended; 0 for an invitation. */
  tradeId: number;
}

/**
 * The menu's side of player trades: it hears invitations, the open trade's state and its end from the game,
 * and passes the player's answer, offer, acceptance and cancel back to it.
 */
@Injectable({
  providedIn: 'root',
})
export class TradeService implements OnDestroy {
  /** The open trade, or null when there is none. */
  public readonly state = new BehaviorSubject<TradeState | null>(null);

  /** True while the exchange runs: the window is locked. */
  public readonly exchanging = new BehaviorSubject<boolean>(false);

  /** The server id of the player whose invitation came last, or null once answered or ended. */
  public readonly invitation = new BehaviorSubject<number | null>(null);

  /** Each trade or invitation that ended. */
  public readonly ended = new Subject<TradeEnd>();

  /** The trade this menu cancelled, whose late states are ignored until its end arrives. */
  private cancelledTradeId = 0;

  /** Listen for the game's trade events. */
  public constructor(private readonly zone: NgZone) {
    skyrimtogether.on('tradeInvited', inviterId => this.zone.run(() => this.invitation.next(inviterId)));
    skyrimtogether.on('tradeState', text => this.zone.run(() => this.onState(text)));
    skyrimtogether.on('tradeExchanging', () => this.zone.run(() => this.exchanging.next(true)));
    skyrimtogether.on('tradeEnded', (reasonKey, partnerId, tradeId) => this.zone.run(() => this.onEnded({ reasonKey, partnerId, tradeId })));
  }

  /** Stop hearing the game's trade events. */
  public ngOnDestroy(): void {
    skyrimtogether.off('tradeInvited');
    skyrimtogether.off('tradeState');
    skyrimtogether.off('tradeExchanging');
    skyrimtogether.off('tradeEnded');
  }

  /** Ask a player to trade. */
  public invite(playerId: number): void {
    skyrimtogether.tradeInvite(playerId);
  }

  /** Answer one player's invitation. */
  public answer(inviterId: number, accept: boolean): void {
    skyrimtogether.tradeAnswer(inviterId, accept);
    if (this.invitation.value === inviterId) {
      this.invitation.next(null);
    }
  }

  /**
   * Send the whole offer: how many of each listed stack, by its index.
   *
   * @param picks The count picked per stack index; stacks at 0 are left out.
   */
  public setOffer(picks: Map<number, number>): void {
    const text = [...picks.entries()]
      .filter(([, count]) => count > 0)
      .map(([index, count]) => `${index}:${count}`)
      .join(',');
    skyrimtogether.tradeOffer(text);
  }

  /** Accept both offers as they stand, or take the acceptance back. */
  public confirm(confirmed: boolean): void {
    skyrimtogether.tradeConfirm(confirmed);
  }

  /** Cancel the open trade; its states that arrive before the end no longer reopen the window. */
  public cancel(): void {
    this.cancelledTradeId = this.state.value?.tradeId ?? 0;
    skyrimtogether.tradeCancel();
  }

  /** Keep the open trade's state the game sent as JSON, unless it belongs to the trade this menu cancelled. */
  private onState(text: string): void {
    let state: TradeState;
    try {
      state = JSON.parse(text) as TradeState;
    } catch {
      // A broken text keeps the last state: the next change sends it whole again.
      return;
    }
    if (state.tradeId !== this.cancelledTradeId) {
      this.state.next(state);
    }
  }

  /**
   * An open trade's end clears it and the lock; an invitation's end clears only that invitation, never an open trade.
   * Who listens hears every end, to say why.
   */
  private onEnded(end: TradeEnd): void {
    if (end.tradeId !== 0 && this.state.value?.tradeId === end.tradeId) {
      this.state.next(null);
      this.exchanging.next(false);
    }
    if (end.tradeId === this.cancelledTradeId) {
      this.cancelledTradeId = 0;
    }
    // A lost connection ends every invitation, whoever sent it.
    if (this.invitation.value === end.partnerId || end.reasonKey === 'DISCONNECTED') {
      this.invitation.next(null);
    }
    this.ended.next(end);
  }
}
