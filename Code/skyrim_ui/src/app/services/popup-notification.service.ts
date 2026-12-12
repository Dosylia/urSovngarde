import { Injectable } from '@angular/core';
import { faCheck, faHandshakeSimple, faXmark } from '@fortawesome/free-solid-svg-icons';
import { Subject } from 'rxjs';
import { PopupNotification } from '../models/popup-notification';
import { Sound, SoundService } from './sound.service';

/** How long a trade invitation lasts, in milliseconds, as on the server. */
const TRADE_INVITE_MS = 30000;

@Injectable({
  providedIn: 'root',
})
export class PopupNotificationService {
  private message = new Subject<PopupNotification>();
  public message$ = this.message.asObservable();
  private messagesCleared = new Subject<void>();
  public messagesCleared$ = this.messagesCleared.asObservable();
  private messageRemoved = new Subject<PopupNotification>();
  public messageRemoved$ = this.messageRemoved.asObservable();

  constructor(private readonly soundService: SoundService) {}

  public addMessage(notification: PopupNotification) {
    this.message.next(notification);
    this.soundService.play(Sound.Focus);
  }

  public addPartyInvite(from: string, callback: () => void) {
    this.addMessage({
      messageKey: 'SERVICE.PLAYER_LIST.PARTY_INVITE',
      messageParams: { from },
      icon: faHandshakeSimple,
      // Short: the invite also waits in the party tab, and the Party button counts it.
      duration: 8000,
      actions: [
        {
          nameKey: 'COMPONENT.NOTIFICATIONS.ACCEPT',
          callback,
        },
      ],
    });
  }

  /** Take one popup away before its time, such as an invitation that has ended. */
  public removeMessage(notification: PopupNotification) {
    this.messageRemoved.next(notification);
  }

  /**
   * A player asks to trade: Accept opens the trade window, Decline says no; the popup is returned so it can be taken away.
   * It lasts as long as the invitation, counted from now, and goes when that time is up, even while a newer popup hides it.
   */
  public addTradeInvite(from: string, accept: () => void, decline: () => void): PopupNotification {
    const notification: PopupNotification = {
      messageKey: 'SERVICE.TRADE.INVITE',
      messageParams: { from },
      icon: faHandshakeSimple,
      duration: TRADE_INVITE_MS,
      expiresAt: Date.now() + TRADE_INVITE_MS,
      invitation: true,
      actions: [
        { nameKey: 'COMPONENT.NOTIFICATIONS.ACCEPT', callback: accept },
        { nameKey: 'COMPONENT.NOTIFICATIONS.DECLINE', callback: decline },
      ],
    };
    this.addMessage(notification);
    setTimeout(() => this.removeMessage(notification), TRADE_INVITE_MS);
    return notification;
  }

  /**
   * A short line at the top of the panel saying that something was done or failed; the action plays its own sound.
   * A null kind gives the gold frame, for an end that is neither done nor failed.
   */
  public addToast(messageKey: string, messageParams?: Record<string, any>, kind: 'ok' | 'bad' | null = 'ok') {
    this.message.next({
      messageKey,
      messageParams,
      icon: kind === 'ok' ? faCheck : faXmark,
      duration: 4000,
      kind: kind ?? undefined,
    });
  }

  public clearMessages() {
    this.messagesCleared.next();
  }
}
