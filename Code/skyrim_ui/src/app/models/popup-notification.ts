import { IconDefinition } from '@fortawesome/fontawesome-svg-core';

export interface PopupNotification {
  /** Translation Key. Plaintext should **NOT** be used */
  messageKey: string;
  messageParams?: Record<string, any>;
  imageUrl?: string;
  icon?: IconDefinition;
  /** milliseconds */
  duration?: number;
  actions?: PopupNotifactionAction[];
  /** How a toast is framed: something done, or something that failed; without a kind it has the gold frame. */
  kind?: 'ok' | 'bad';
  /** An invitation: its buttons are tall enough for the laser, the first is the gold step, and a line along its foot drains over its duration. */
  invitation?: boolean;
  /**
   * When the popup must go, in milliseconds since the epoch.
   * It counts down to this without pausing, also when it shows again after a newer popup; `duration` is then its whole length.
   */
  expiresAt?: number;
}

export interface PopupNotifactionAction {
  /** Translation Key. Plaintext should **NOT** be used */
  nameKey: string;
  callback: () => void;
}
