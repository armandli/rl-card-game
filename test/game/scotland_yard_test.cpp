#include "game/scotland_yard/scotland_yard.h"

#include <algorithm>
#include <memory>
#include <numeric>
#include <vector>

#include <gtest/gtest.h>

#include "game/core/agent.h"
#include "game/core/play.h"
#include "game/scotland_yard/agents.h"
#include "game/scotland_yard/board.h"
#include "game/scotland_yard/board_data.h"

namespace rlcg::scotland_yard {
namespace {

std::shared_ptr<const ScotlandYardGame> make(int detectives = 5, int max_moves = 22) {
  Config config;
  config.num_detectives = detectives;
  config.max_moves = max_moves;
  return std::make_shared<ScotlandYardGame>(config);
}

std::vector<int> neighbors(int station, Transport t) {
  const auto list = Board::standard().neighbors(station, t);
  return {list.begin(), list.end()};
}

TEST(ScotlandYardBoard, LinksMatchTheMap) {
  EXPECT_EQ(data::kTaxiLinks.size(), 346u);
  EXPECT_EQ(data::kBusLinks.size(), 99u);
  EXPECT_EQ(data::kUndergroundLinks.size(), 20u);
  EXPECT_EQ(data::kFerryLinks.size(), 3u);
  EXPECT_EQ(neighbors(1, Transport::kTaxi), (std::vector<int>{8, 9}));
  EXPECT_EQ(neighbors(1, Transport::kBus), (std::vector<int>{46, 58}));
  EXPECT_EQ(neighbors(1, Transport::kUnderground), std::vector<int>{46});
  EXPECT_EQ(neighbors(157, Transport::kFerry), (std::vector<int>{115, 194}));
  std::vector<int> underground;
  for (int s = 1; s <= kNumStations; ++s) {
    if (!neighbors(s, Transport::kUnderground).empty()) underground.push_back(s);
  }
  EXPECT_EQ(underground,
            (std::vector<int>{1, 13, 46, 67, 74, 79, 89, 93, 111, 128, 140, 153, 163, 185}));
}

TEST(ScotlandYardBoard, EveryStationHasATaxiAndAllAreConnected) {
  const Board& board = Board::standard();
  for (int a = 1; a <= kNumStations; ++a) {
    EXPECT_FALSE(neighbors(a, Transport::kTaxi).empty()) << a;
    EXPECT_EQ(board.distance(a, a), 0);
    for (int b = 1; b <= kNumStations; ++b) {
      ASSERT_LT(board.distance(a, b), 20) << a << " " << b;
      ASSERT_EQ(board.distance(a, b), board.distance(b, a));
    }
  }
  EXPECT_EQ(board.distance(1, 46), 1);
  // Ferries are not detective routes.
  EXPECT_GT(board.distance(157, 194), 1);
}

TEST(ScotlandYardBoard, BlackTicketsReachEveryLink) {
  const Board& board = Board::standard();
  EXPECT_EQ(board.destinations(1, Ticket::kBlack), (std::vector<int>{8, 9, 46, 58}));
  const auto from_157 = board.destinations(157, Ticket::kBlack);
  EXPECT_TRUE(std::ranges::binary_search(from_157, 194));
  EXPECT_FALSE(std::ranges::binary_search(board.destinations(157, Ticket::kTaxi), 194));
}

TEST(ScotlandYardRules, StartsAndTickets) {
  const auto game = make(4);
  auto s = game->new_initial_state();
  auto outcomes = s->chance_outcomes();
  ASSERT_EQ(outcomes.size(), kStartCards.size());
  EXPECT_DOUBLE_EQ(outcomes[0].probability, 1.0 / 18);
  s->apply_action(13);
  EXPECT_EQ(s->chance_outcomes().size(), 17u);
  auto& state = static_cast<ScotlandYardState&>(*s);
  EXPECT_EQ(state.tickets(0), (std::array<int, kNumTickets>{4, 3, 3, 4, 2}));  // black: one per detective
  EXPECT_EQ(state.tickets(1), (std::array<int, kNumTickets>{10, 8, 4, 0, 0}));
}

TEST(ScotlandYardRules, MovesRespectTicketsAndOccupiedStations) {
  // Mr. X at 1; detectives at 8 and 46.
  auto s = make(2)->new_state({1, 8, 46});
  const auto legal = s->legal_actions();
  // Mr. X may not move onto 8 or 46; he can take the taxi to 9, the bus to 58, or
  // use black tickets for either; or move twice.
  EXPECT_EQ(legal, (std::vector<Action>{move_action(Ticket::kTaxi, 9), move_action(Ticket::kBus, 58),
                                        move_action(Ticket::kBlack, 9), move_action(Ticket::kBlack, 58),
                                        kDoubleMove}));
  s->apply_action(move_action(Ticket::kTaxi, 9));
  ASSERT_EQ(s->current_player(), 1);
  // Detective 1 at 8 takes the taxi to 1, 18 or 19 (no black tickets, no ferries).
  EXPECT_EQ(s->legal_actions(), (std::vector<Action>{move_action(Ticket::kTaxi, 1),
                                                     move_action(Ticket::kTaxi, 18),
                                                     move_action(Ticket::kTaxi, 19)}));
  s->apply_action(move_action(Ticket::kTaxi, 1));
  // Detective 2 at 46 may not move onto detective 1 at 1.
  for (Action a : s->legal_actions()) EXPECT_NE(a % kStationSlots, 1);
}

TEST(ScotlandYardRules, UsedDetectiveTicketsGoToMrX) {
  auto s = make(1)->new_state({13, 1});
  s->apply_action(move_action(Ticket::kTaxi, 4));  // X 13 -> 4
  s->apply_action(move_action(Ticket::kBus, 46));  // D1 1 -> 46
  EXPECT_EQ(s->tickets(1)[1], 7);
  EXPECT_EQ(s->tickets(0)[1], 4);  // 3 + the detective's
  EXPECT_EQ(s->tickets(0)[0], 3);
}

TEST(ScotlandYardRules, MrXIsHiddenExceptWhenHeSurfaces) {
  const auto game = make(1);
  auto a = game->new_state({13, 197});
  auto b = game->new_state({26, 197});
  // Different hidden starts, the same public moves.
  for (auto* s : {a.get(), b.get()}) {
    EXPECT_EQ(s->view(1).positions[kMrX], 0);
    const auto moves = s->legal_actions();
    s->apply_action(moves.front());  // a taxi move in both
    ASSERT_EQ(s->log().back().ticket, Ticket::kTaxi);
  }
  EXPECT_EQ(a->information_state_string(1), b->information_state_string(1));
  EXPECT_EQ(a->observation_tensor(1), b->observation_tensor(1));
  EXPECT_NE(a->observation_tensor(0), b->observation_tensor(0));
  EXPECT_TRUE(a->possible_locations()[a->position(kMrX)]);
  EXPECT_TRUE(b->possible_locations()[b->position(kMrX)]);
}

TEST(ScotlandYardRules, SurfacingOnMoveThreeNarrowsTheSearch) {
  auto s = make(1)->new_state({13, 197});
  const auto play = [&](Action x, Action d) {
    s->apply_action(x);
    s->apply_action(d);
  };
  play(move_action(Ticket::kTaxi, 4), move_action(Ticket::kTaxi, 196));
  play(move_action(Ticket::kTaxi, 3), move_action(Ticket::kTaxi, 197));
  s->apply_action(move_action(Ticket::kTaxi, 11));  // move 3: revealed
  EXPECT_EQ(s->log()[2].revealed, 11);
  EXPECT_FALSE(s->log()[1].revealed);
  EXPECT_EQ(s->possible_locations().count(), 1u);
  EXPECT_EQ(s->view(1).last_revealed, 11);
  EXPECT_EQ(s->view(1).history[4].station, 11);  // X's third move, shown
  EXPECT_EQ(s->view(1).history[2].station, 0);   // X's second move, hidden
  s->apply_action(move_action(Ticket::kTaxi, 196));
  s->apply_action(move_action(Ticket::kTaxi, 10));  // X: a taxi from 11
  // He is at a taxi neighbor of 11.
  std::bitset<kStationSlots> expected;
  for (int n : neighbors(11, Transport::kTaxi)) expected[n] = true;
  EXPECT_EQ(s->possible_locations(), expected);
}

TEST(ScotlandYardRules, CatchEndsTheGameForTheDetectives) {
  auto s = make(2)->new_state({9, 1, 33});
  s->apply_action(move_action(Ticket::kTaxi, 20));  // X 9 -> 20
  s->apply_action(move_action(Ticket::kTaxi, 9));   // D1 1 -> 9
  s->apply_action(move_action(Ticket::kTaxi, 20));  // D2 33 -> 20: caught
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->winner_side(), 1);
  EXPECT_EQ(s->returns(), (std::vector<double>{-1.0, 0.5, 0.5}));
}

TEST(ScotlandYardRules, MrXWinsWhenTheLogIsFull) {
  auto s = make(1, 2)->new_state({13, 197});
  s->apply_action(move_action(Ticket::kTaxi, 4));
  s->apply_action(move_action(Ticket::kTaxi, 196));
  s->apply_action(move_action(Ticket::kTaxi, 3));
  ASSERT_FALSE(s->is_terminal());
  s->apply_action(move_action(Ticket::kTaxi, 197));
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->returns(), (std::vector<double>{1.0, -1.0}));
}

TEST(ScotlandYardRules, DoubleMove) {
  auto s = make(1, 4)->new_state({13, 197});
  s->apply_action(kDoubleMove);
  EXPECT_EQ(s->tickets(kMrX)[static_cast<int>(Ticket::kDouble)], 1);
  EXPECT_EQ(s->current_player(), kMrX);
  EXPECT_FALSE(std::ranges::binary_search(s->legal_actions(), kDoubleMove));
  s->apply_action(move_action(Ticket::kTaxi, 4));
  EXPECT_EQ(s->current_player(), kMrX);
  s->apply_action(move_action(Ticket::kTaxi, 3));
  EXPECT_EQ(s->current_player(), 1);
  EXPECT_TRUE(s->log()[0].double_move);
  EXPECT_TRUE(s->log()[1].double_move);
  s->apply_action(move_action(Ticket::kTaxi, 196));
  // Entry 3 is a reveal; a double move covering entries 3 and 4 shows the first stop.
  s->apply_action(kDoubleMove);
  s->apply_action(move_action(Ticket::kTaxi, 11));
  s->apply_action(move_action(Ticket::kTaxi, 22));
  EXPECT_EQ(s->log()[2].revealed, 11);
  EXPECT_FALSE(s->log()[3].revealed);
  EXPECT_FALSE(s->possible_locations()[11]);
  EXPECT_TRUE(s->possible_locations()[22]);
}

TEST(ScotlandYardRules, NoDoubleMoveWithOneLogEntryLeft) {
  auto s = make(1, 1)->new_state({13, 197});
  EXPECT_FALSE(std::ranges::binary_search(s->legal_actions(), kDoubleMove));
}

TEST(ScotlandYardRules, CorneredMrXLoses) {
  // Station 2's only links are taxis to 10 and 20.
  auto s = make(2)->new_state({2, 10, 20});
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->winner_side(), 1);
}

TEST(ScotlandYardRules, MrXWinsWhenNoDetectiveCanMove) {
  Config config;
  config.num_detectives = 1;
  config.detective_tickets = {0, 0, 0, 0, 0};
  auto s = std::make_shared<ScotlandYardGame>(config)->new_state({13, 197});
  s->apply_action(move_action(Ticket::kTaxi, 4));
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->winner_side(), kMrX);
}

// Plays many games, checking invariants at every move.
TEST(ScotlandYardRandomPlay, InvariantsHold) {
  Rng rng(9);
  RandomAgent random;
  EvasiveMrX evasive;
  GreedyDetective greedy;
  for (int index = 0; index < 120; ++index) {
    const int detectives = 1 + index % 5;
    const auto game = make(detectives, index % 3 == 0 ? 24 : 22);
    auto state = game->new_initial_state();
    auto& s = static_cast<ScotlandYardState&>(*state);
    Agent* mrx = index % 2 == 0 ? static_cast<Agent*>(&evasive) : &random;
    Agent* detective = index % 4 < 2 ? static_cast<Agent*>(&greedy) : &random;
    while (!s.is_terminal()) {
      const Player player = s.current_player();
      if (player == kChancePlayer) {
        s.apply_action(sample_chance_outcome(s, rng));
        continue;
      }
      // Mr. X is always somewhere the detectives think he may be.
      ASSERT_TRUE(s.possible_locations()[s.position(kMrX)]);
      for (Player p = 0; p <= detectives; ++p) {
        for (int t = 0; t < kNumTickets; ++t) ASSERT_GE(s.tickets(p)[t], 0);
        for (Player q = p + 1; q <= detectives; ++q) ASSERT_NE(s.position(p), s.position(q));
      }
      const auto legal = s.legal_actions();
      ASSERT_FALSE(legal.empty());
      ASSERT_TRUE(std::ranges::is_sorted(legal));
      ASSERT_LT(legal.back(), game->num_distinct_actions());
      ASSERT_EQ(s.observation_tensor(player).size(), static_cast<std::size_t>(game->observation_size()));
      if (player != kMrX) {
        const auto copy = s.resample_from_infostate(player, rng);
        ASSERT_EQ(copy->information_state_string(player), s.information_state_string(player));
        ASSERT_EQ(copy->observation_tensor(player), s.observation_tensor(player));
      }
      s.apply_action((player == kMrX ? mrx : detective)->select_action(s, rng));
    }
    const auto returns = s.returns();
    EXPECT_NEAR(std::accumulate(returns.begin(), returns.end(), 0.0), 0.0, 1e-9);
    EXPECT_LE(s.moves_made(), game->config().max_moves);
  }
}

}  // namespace
}  // namespace rlcg::scotland_yard
