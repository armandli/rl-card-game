# Liar's dice

The "single hand" game on [Wikipedia](https://en.wikipedia.org/wiki/Liar%27s_dice), the
family that includes Perudo and Dudo, for 2 to 10 players.

## A round

1. Every player with dice rolls them (default 5 six-sided dice each) and keeps them
   hidden.
2. Starting with the round's first player and going up by seat, each player either
   raises the bid or, once there is a bid, calls "liar". A bid is a quantity and a face:
   at least that many dice among all hands show that face. The first player must bid.
3. On "liar", all dice are shown. If at least the bid quantity of dice match, the bid
   stands and the challenger loses one die; otherwise the bidder loses one die.

With `wild_ones` (the default), ones also count toward a bid on any other face. A bid
on ones counts only ones.

## Raising

`bid_rule` picks one of the three rule sets Wikipedia lists. From a bid of q dice on face f:

| Rule | Allowed raises |
|---|---|
| 0 `kQuantityOrFace` (default) | more dice of any face, or q dice of a higher face |
| 1 `kSameFaceOrHigherFace` | more dice of face f, or any number of a higher face |
| 2 `kStrict` | more dice of face f, or q dice of a higher face |

Faces rank by number, so ones are the lowest face. Bids for more dice than are in play
are not offered.

## Rounds and the end of the game

The first player of the first round is chosen at random. The loser of a round starts
the next one; if they lost their last die, the next player with dice starts. A player
with no dice is out. The game ends when one player has dice left, or after
`max_rounds` rounds if that is set (`max_rounds = 1` plays one round per episode).

Returns: the players with the most dice left share 1, and every player pays
1 / players, so returns sum to zero. In a full game the winner gets 1 - 1/players.

## Not included

Wikipedia does not describe them, so these common house rules are left out: "spot on"
(calza) calls, palifico rounds, and switching to or from bids on ones at half or double
the quantity.

## Actions

A bid of q dice on face f is action (q - 1) * faces + (f - 1); the last action,
players * dice_per_player * faces, calls "liar". Chance outcomes are a face minus 1
for each die (rolled seat by seat), and a seat when choosing the first player.
