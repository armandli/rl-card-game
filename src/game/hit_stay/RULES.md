# Hit,Stay

A poker-like game for 2 to 10 players and a non-playing dealer. The hand whose card
sum is closest to a rolled limit, without going over, wins the pot.

## Cards and chips

- The deck has 35 cards: one 7, two 6s, three 5s, four 4s, five 3s, six 2s, seven 1s
  and seven -1s. It is reshuffled for every hand.
- Each player starts with at least 30 chips (default 30). A player with 0 chips is out.
- The ante is 1 in hands 1-2, 2 in hands 3-4, and so on up to 8 in hands 15-16. From
  hand 17 it rises by 5 every two hands: 13, 13, 18, 18, ... It is never more than the
  smallest stack.

## A hand

1. **Ante.** Every player still in the game pays the ante.
2. **Deal.** Each player gets 3 face-down cards.
3. **Limit.** The dealer rolls an 8-sided die; the limit is 5 to 12.
4. **Reveal.** In turn, each player picks one of their cards to show. Choices stay
   hidden until everyone has picked, then all are turned face up together.
5. **First betting round.** Poker rules: check, bet, call, raise or fold. Folding is
   only offered when there is a bet to call. A bet or raise can be any number of chips,
   but no player may put more than the smallest stack (counted at the start of the
   hand, ante included) into the pot in one hand, so there are no side pots. If the
   ante already uses up that amount, the round is skipped.
6. **Hit or stay.** In turn, each player still in the hand draws face-up cards one at
   a time (hit) as many times as they like, then stays. Staying is final.
7. **Second betting round.** Same as the first.
8. **Showdown.** The highest sum at or below the limit wins; a sum over the limit
   ranks last. Tied winners split the pot, with odd chips going to the tied players
   nearest the starting player. If every player is over the limit, they all split
   the pot. If all but one player fold, that player takes the pot.

The first player of the first hand is chosen at random. After that, the winner of a
hand starts the next one, or a random one of the tied winners.

## End of game

The game ends when one player holds every chip, or after `max_hands` hands if that is
set. Each player's return is final chips minus starting chips.

## Choices this implementation makes

These rules were not spelled out in the original description:

- The die is rolled before players choose which card to show.
- A player who has gone over the limit may keep hitting; only they know it.
- Betting order in both rounds, the reveal order and the draw order all start at the
  starting player and go up by seat number.
