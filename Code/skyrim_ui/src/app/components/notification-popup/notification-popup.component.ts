import {
  Component,
  EventEmitter,
  Input,
  OnDestroy,
  OnInit,
  Output,
} from '@angular/core';
import { PopupNotification } from '../../models/popup-notification';
import { DestroyService } from '../../services/destroy.service';

@Component({
  selector: 'app-notification-popup',
  templateUrl: './notification-popup.component.html',
  styleUrls: ['./notification-popup.component.scss'],
  providers: [DestroyService],
})
export class NotificationPopupComponent implements OnInit, OnDestroy {
  eraseTimer: number | null = null;
  eraseTimingStart?: number;
  eraseTTL: number;
  /** How far into its draining the time line starts, as a negative delay in milliseconds, for a popup with an end time. */
  timeLineDelay = 0;

  @Input() notification: PopupNotification;
  @Output() remove = new EventEmitter<boolean>();

  /** Start the popup's timer: until its end time when it has one, or for its duration. */
  ngOnInit() {
    const expiresAt = this.notification.expiresAt;
    if (expiresAt !== undefined) {
      const timeLeft = Math.max(0, expiresAt - Date.now());
      this.timeLineDelay = timeLeft - (this.notification.duration ?? timeLeft);
      // A popup already past its end time goes at once; 0 would mean it never goes.
      this.eraseTTL = Math.max(1, timeLeft);
    } else {
      this.eraseTTL = this.notification.duration ?? 5000;
    }
    if (this.eraseTTL !== 0) {
      this.startTimer();
    }
  }

  /** Stop the timer when the popup goes. */
  ngOnDestroy() {
    this.stopTimer();
  }

  /** The pointer rests on the popup: its timer waits, unless it counts down to an end time. */
  onEnter() {
    if (this.eraseTTL !== 0 && this.notification.expiresAt === undefined) {
      this.eraseTTL -= Date.now() - this.eraseTimingStart!;
      this.stopTimer();
    }
  }

  /** The pointer left the popup: its timer runs on, unless it never stopped. */
  onLeave() {
    if (this.eraseTTL !== 0 && this.notification.expiresAt === undefined) {
      this.startTimer();
    }
  }

  /** Start the timer that takes the popup away when its time is up. */
  startTimer() {
    this.stopTimer();
    this.eraseTimer = setTimeout(() => this.remove.emit(false), this.eraseTTL);
    this.eraseTimingStart = Date.now();
  }

  /** Stop the timer that would take the popup away, if it runs. */
  private stopTimer(): void {
    if (this.eraseTimer !== null) {
      clearTimeout(this.eraseTimer);
      this.eraseTimer = null;
    }
  }

  /** A press on the popup takes it away. */
  async clickNotification() {
    this.remove.emit(true);
  }
}
