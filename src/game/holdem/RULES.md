# No-limit Texas hold'em

Standard rules, as on [Wikipedia](https://en.wikipedia.org/wiki/Texas_hold_%27em), for 2 to
10 players. A game is played hand after hand until one player has every chip, or until
`max_hands` hands. Each player's return is final chips minus starting chips.

## A hand

1. **Button and blinds.** The button starts at a random seat and moves one live seat
   left after each hand. The player left of the button posts the small blind and the
   next one the big blind. Heads-up, the button posts the small blind. If `ante` is
   set, everyone antes first. Blinds and ante double every `blind_increase_every`
   hands if that is set. A player who cannot cover a blind or ante posts all they have.
2. **Deal.** Two hole cards each, then betting.
3. **Preflop betting** starts left of the big blind (heads-up: the button). The big
   blind may raise if everyone only calls.
4. **Flop** (3 cards), **turn** (1) and **river** (1), each followed by betting that
   starts with the first live player left of the button (heads-up: the big blind).
5. **Showdown.** Each remaining player's best five of their seven cards counts; the
   board may play. Equal hands split the pot.

## Betting

- No limit: a player may bet or raise up to all their chips.
- The minimum bet is the big blind. A raise must add at least as much as the last
  full bet or raise in the round.
- An all-in that is less than a full raise does not reopen betting: players who
  already acted may only call or fold, unless raises since they acted add up to a
  full raise.
- A player may fold only when facing a bet, and may not raise when no other player
  could answer it (everyone else is all-in or folded).
- When at most one player can still bet, the remaining board is dealt without betting.

## Pots

- Side pots: a pot for each all-in amount, which only players who put in at least that
  much can win. Chips a player bets that nobody can match come back to them.
- Odd chips in a split pot go to the winners nearest the button's left.

## Actions

Action 0 is fold and 1 is check/call. Raises depend on `bet_sizing`:

- `kAbstract` (default): min raise, 1/2, 3/4, 1 and 2 times the pot, and all-in (ids
  2 to 7). A pot-sized raise is a call plus the pot after calling. Sizes below the
  minimum are raised to it, and sizes at or above the stack become the all-in action.
  Sizes that come to the same amount are offered once.
- `kExact`: id 2 + n bets or raises to a total of n chips this round, for every
  legal n.

## Simplifications

- No burn cards: they do not change the odds of any card coming.
- A big blind posted short (all-in) still sets the minimum raise to a full big blind.
- The button simply moves to the next seat that still has chips (no dead-button rule).
- Every remaining player shows at showdown; nobody mucks.
