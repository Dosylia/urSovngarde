/** One stack in an offer, as the trade window shows it. */
export interface TradeItem {
  name: string;
  count: number;
  /** What its extra data makes it: tempered, enchanted, poisoned, brewed. */
  marks: string[];
  /** The gold value of one, from its base form in this game; -1 when it has none to read (potions, ingredients). */
  value: number;
  /** The weight of one, from its base form in this game; 0 when unknown. */
  weight: number;
  /** True for the game's gold, whatever its name in the game's language. */
  gold: boolean;
}

/** One stack the player could offer; `index` is how the window names it back to the game. */
export interface TradableItem extends TradeItem {
  index: number;
  /** How many of this stack the player's offer holds, as the game last said. */
  offered: number;
  /** weapons, apparel, potions, ingredients, books or misc. */
  category: string;
}

/** Where the open trade stands, as the game last said. */
export interface TradeState {
  tradeId: number;
  partnerId: number;
  revision: number;
  own: TradeItem[];
  partner: TradeItem[];
  ownConfirmed: boolean;
  partnerConfirmed: boolean;
  tradable: TradableItem[];
}
