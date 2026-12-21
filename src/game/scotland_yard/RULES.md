# Scotland Yard

[Wikipedia](https://en.wikipedia.org/wiki/Scotland_Yard_(board_game)), with the numbers from
the Ravensburger rulebook. Mr. X (player 0) moves in secret across a map of London; 1 to 5
detectives (players 1..N, default 5) try to land on his station.

## Board

199 stations joined by taxi (346 links), bus (99), underground (20) and ferry (3) links.
The data is in `board_data.h`; its header says where it comes from and how it was checked.
Ferries along the Thames (108–115–157–194) take only Mr. X's black tickets.

## Setup

- Everyone draws a start card, Mr. X first, from 18 cards: 13, 26, 29, 34, 50, 53, 91,
  94, 103, 112, 117, 132, 138, 141, 155, 174, 197, 198. Mr. X's start is secret.
- Each detective has 10 taxi, 8 bus and 4 underground tickets.
- Mr. X has 4 taxi, 3 bus, 3 underground, 2 double-move tickets and one black ticket
  per detective. Every ticket a detective uses goes to Mr. X.

## A round

1. **Mr. X** moves along one link, paying the ticket for its transport, or a black
   ticket for any link including ferries. The ticket goes into his travel log for
   everyone to see; the station does not, except on log entries 3, 8, 13 and 18 (and
   24 in a 24-move game), when he surfaces. With a double-move ticket he moves twice
   in one turn, filling two log entries; if the first is a surfacing entry, that
   station is shown. A double move needs two log entries left. If he has no legal
   move for the second half, his turn ends.
2. **Detectives** then move in seat order, one link each, using taxi, bus or
   underground tickets. A detective with no legal move sits out.

Nobody may move onto a detective. A detective who moves onto Mr. X catches him.

## End of game

- The detectives win when one catches Mr. X, or when Mr. X cannot move at the start
  of his turn.
- Mr. X wins when his log is full (22 entries by default) and the detectives have
  moved without catching him, or when no detective can move after his turn.

Returns: +1 to the winning side, -1 to the losing side; the detectives split theirs
equally, so returns sum to zero.

## What players see

Mr. X sees everything. Detectives see their positions, every ticket count, Mr. X's log
(tickets, and stations when he surfaced), and `possible`: every station Mr. X could be
at given all of that, starting from the unused start cards. The bus or underground
"bypass" of occupied stations found in some editions is not used.

## Actions

A move on ticket t (0 taxi, 1 bus, 2 underground, 3 black) to station s is
t * 200 + s; action 800 plays a double-move ticket. Chance outcomes are the station
numbers of the start cards.
