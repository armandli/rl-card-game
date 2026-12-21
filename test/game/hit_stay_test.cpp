#include "game/hit_stay/hit_stay.h"

#include <algorithm>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "game/core/agent.h"
#include "game/core/play.h"
#include "game/hit_stay/agents.h"

namespace rlcg::hit_stay {
namespace {

std::shared_ptr<const HitStayGame> make(int players = 2, int max_hands = 0) {
  return std::make_shared<HitStayGame>(Config{players, kMinStartingChips, max_hands});
}

// Deals hole[p] to each seat (round-robin from the starter, as the dealer does),
// then rolls `limit`.
void deal(HitStayState& s, const std::vector<std::vector<int>>& hole, int limit) {
  ASSERT_EQ(s.phase(), Phase::kDeal);
  // action_to_string names the seat the next card goes to.
  std::vector<std::size_t> next(hole.size(), 0);
  while (s.phase() == Phase::kDeal) {
    const std::string desc = s.action_to_string(kChancePlayer, 0);  // "deal X to P<seat>"
    const Player p = std::stoi(desc.substr(desc.rfind('P') + 1));
    s.apply_action(kind_of(hole[p][next[p]++]));
  }
  ASSERT_EQ(s.phase(), Phase::kRollLimit);
  s.apply_action(limit - kMinLimit);
}

// The current player shows a card worth `value`.
void reveal(HitStayState& s, int value) {
  const auto& hole = s.hole_cards(s.current_player());
  const auto it = std::ranges::find(hole, value);
  ASSERT_NE(it, hole.end());
  s.apply_action(kReveal + static_cast<int>(it - hole.begin()));
}

Action bet(int k) { return kBet + k - 1; }

// Total chips in stacks and the pot.
int chips_in_play(const HitStayState& s) {
  int total = s.pot();
  for (Player p = 0; p < s.game().num_players(); ++p) total += s.chips(p);
  return total;
}

TEST(HitStayRules, DeckHas35CardsOfEightKinds) {
  EXPECT_EQ(std::accumulate(kKindCopies.begin(), kKindCopies.end(), 0), kDeckSize);
  int total_value = 0;
  for (int k = 0; k < kNumKinds; ++k) {
    EXPECT_EQ(kind_of(kKindValue[k]), k);
    total_value += kKindValue[k] * kKindCopies[k];
  }
  EXPECT_EQ(total_value, 7 + 12 + 15 + 16 + 15 + 12 + 7 - 7);
  EXPECT_THROW(kind_of(0), std::invalid_argument);
}

TEST(HitStayRules, AnteSchedule) {
  const std::vector<int> expected{1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 13, 13, 18, 18, 23};
  for (int hand = 1; hand <= static_cast<int>(expected.size()); ++hand) {
    EXPECT_EQ(scheduled_ante(hand), expected[hand - 1]) << "hand " << hand;
  }
}

TEST(HitStayRules, ConfigIsValidated) {
  EXPECT_THROW(HitStayGame(Config{1, 30, 0}), std::invalid_argument);
  EXPECT_THROW(HitStayGame(Config{kMaxPlayers + 1, 30, 0}), std::invalid_argument);
  EXPECT_THROW(HitStayGame(Config{2, 29, 0}), std::invalid_argument);
}

TEST(HitStayRules, FirstStarterIsRandomAmongPlayers) {
  auto s = make(3)->new_initial_state();
  ASSERT_TRUE(s->is_chance_node());
  const auto outcomes = s->chance_outcomes();
  ASSERT_EQ(outcomes.size(), 3u);
  for (const auto& o : outcomes) EXPECT_DOUBLE_EQ(o.probability, 1.0 / 3);
}

TEST(HitStayRules, AnteIsPostedAndDealProbabilitiesFollowTheDeck) {
  auto s = make(2)->new_state({30, 30}, 1, 1);
  EXPECT_EQ(s->phase(), Phase::kDeal);
  EXPECT_EQ(s->pot(), 2);
  EXPECT_EQ(s->chips(0), 29);
  double total = 0.0;
  for (const auto& o : s->chance_outcomes()) {
    EXPECT_DOUBLE_EQ(o.probability, kKindCopies[o.action] / 35.0);
    total += o.probability;
  }
  EXPECT_DOUBLE_EQ(total, 1.0);
  // The starter is dealt first.
  EXPECT_EQ(s->action_to_string(kChancePlayer, 0), "deal 7 to P1");
}

TEST(HitStayRules, AnteAndBetsAreCappedBySmallestStack) {
  auto s = make(2)->new_state({3, 57}, 17, 0);  // the schedule says 13
  EXPECT_EQ(s->ante(), 3);
  EXPECT_EQ(s->cap(), 3);
  deal(*s, {{5, 4, 1}, {6, 3, 2}}, 9);
  reveal(*s, 1);
  reveal(*s, 2);
  // Nobody can bet beyond 3, so the betting round is skipped.
  EXPECT_EQ(s->phase(), Phase::kDraw);
}

TEST(HitStayRules, RevealStaysHiddenUntilEveryoneHasChosen) {
  auto s = make(2)->new_state({30, 30}, 1, 0);
  deal(*s, {{7, 4, 2}, {6, 3, 1}}, 10);
  EXPECT_EQ(s->phase(), Phase::kReveal);
  EXPECT_EQ(s->current_player(), 0);

  auto shows_high = s->clone();
  auto shows_low = s->clone();
  shows_high->apply_action(kReveal + 0);
  shows_low->apply_action(kReveal + 2);
  // P1 cannot tell the two choices apart...
  EXPECT_EQ(shows_high->information_state_string(1), shows_low->information_state_string(1));
  EXPECT_EQ(shows_high->observation_tensor(1), shows_low->observation_tensor(1));
  // ...but P0 can.
  EXPECT_NE(shows_high->information_state_string(0), shows_low->information_state_string(0));

  shows_high->apply_action(kReveal + 1);
  auto& after = static_cast<HitStayState&>(*shows_high);
  EXPECT_EQ(after.phase(), Phase::kBet1);
  EXPECT_EQ(after.face_up_cards(0), std::vector<int>{7});
  EXPECT_EQ(after.face_up_cards(1), std::vector<int>{3});
  EXPECT_EQ(after.view(1).seats[0].face_up, std::vector<int>{7});
}

TEST(HitStayRules, EqualCardsOfferOneRevealAction) {
  auto s = make(2)->new_state({30, 30}, 1, 0);
  deal(*s, {{4, 4, 1}, {3, 3, 3}}, 10);
  EXPECT_EQ(s->legal_actions(), (std::vector<Action>{kReveal + 0, kReveal + 2}));
  s->apply_action(kReveal);
  EXPECT_EQ(s->legal_actions(), std::vector<Action>{kReveal});
}

TEST(HitStayRules, BettingActionsAndFoldWins) {
  auto s = make(2)->new_state({30, 30}, 1, 0);
  deal(*s, {{7, 4, 2}, {6, 3, 1}}, 10);
  reveal(*s, 2);
  reveal(*s, 1);
  ASSERT_EQ(s->phase(), Phase::kBet1);
  ASSERT_EQ(s->current_player(), 0);
  // No fold without a bet to face; bets up to the smallest stack (30) less the ante.
  auto legal = s->legal_actions();
  EXPECT_EQ(legal.front(), kCall);
  EXPECT_EQ(legal.back(), bet(29));
  EXPECT_EQ(legal.size(), 30u);

  s->apply_action(bet(4));
  EXPECT_EQ(s->current_player(), 1);
  legal = s->legal_actions();
  EXPECT_EQ(legal.front(), kFold);
  EXPECT_EQ(legal.back(), bet(25));
  EXPECT_EQ(s->action_to_string(1, kCall), "call 4");

  s->apply_action(kFold);
  // P0 takes the 6-chip pot and starts hand 2.
  EXPECT_EQ(s->chips(0), 31 - 1);  // won 1 net, then posted the next ante
  EXPECT_EQ(s->chips(1), 29 - 1);
  EXPECT_EQ(s->hand(), 2);
  ASSERT_TRUE(s->last_hand_result());
  EXPECT_FALSE(s->last_hand_result()->showdown);
  EXPECT_EQ(s->last_hand_result()->winners, std::vector<Player>{0});
  EXPECT_EQ(s->last_hand_result()->chip_change, (std::vector<int>{1, -1}));
  EXPECT_EQ(s->action_to_string(kChancePlayer, 0), "deal 7 to P0");  // winner starts
}

TEST(HitStayRules, RaisesReopenActionAndStopAtCap) {
  auto s = make(3)->new_state({10, 30, 30}, 1, 0);
  deal(*s, {{7, 4, 2}, {6, 3, 1}, {5, 5, 4}}, 10);
  reveal(*s, 2);
  reveal(*s, 1);
  reveal(*s, 4);
  s->apply_action(kCall);    // P0 checks
  s->apply_action(bet(3));   // P1 bets to 4
  s->apply_action(kCall);    // P2 calls
  ASSERT_EQ(s->current_player(), 0);
  s->apply_action(bet(6));   // P0 raises to the cap of 10
  ASSERT_EQ(s->current_player(), 1);
  EXPECT_EQ(s->legal_actions(), (std::vector<Action>{kFold, kCall}));
  s->apply_action(kCall);
  s->apply_action(kCall);
  EXPECT_EQ(s->phase(), Phase::kDraw);
  EXPECT_EQ(s->pot(), 30);
  EXPECT_EQ(s->chips(0), 0);  // all in, still playing
}

TEST(HitStayRules, HitsAreFaceUpAndStayIsFinal) {
  auto s = make(2)->new_state({30, 30}, 1, 0);
  deal(*s, {{4, 2, 1}, {6, 3, 1}}, 12);
  reveal(*s, 1);
  reveal(*s, 1);
  s->apply_action(kCall);
  s->apply_action(kCall);
  ASSERT_EQ(s->phase(), Phase::kDraw);
  ASSERT_EQ(s->current_player(), 0);
  EXPECT_EQ(s->legal_actions(), (std::vector<Action>{kHit, kStay}));

  s->apply_action(kHit);
  ASSERT_TRUE(s->is_chance_node());
  s->apply_action(kind_of(3));
  EXPECT_EQ(s->current_player(), 0);  // P0 may hit again
  s->apply_action(kHit);
  s->apply_action(kind_of(-1));
  EXPECT_EQ(s->view(1).seats[0].face_up, (std::vector<int>{1, 3, -1}));
  s->apply_action(kStay);
  EXPECT_EQ(s->current_player(), 1);
  s->apply_action(kStay);
  EXPECT_EQ(s->phase(), Phase::kBet2);
}

// Plays a hand to showdown: everyone checks, the given seats hit the given cards.
void check_down(HitStayState& s, std::vector<std::vector<int>> hits) {
  while (s.phase() == Phase::kBet1 || s.phase() == Phase::kDraw || s.phase() == Phase::kBet2) {
    if (s.phase() == Phase::kDraw) {
      auto& mine = hits[s.current_player()];
      if (!mine.empty()) {
        s.apply_action(kHit);
        s.apply_action(kind_of(mine.front()));
        mine.erase(mine.begin());
      } else {
        s.apply_action(kStay);
      }
    } else {
      s.apply_action(kCall);
    }
  }
}

TEST(HitStayRules, ClosestToLimitWinsAndBustRanksLast) {
  auto s = make(3)->new_state({30, 30, 30}, 1, 0);
  deal(*s, {{7, 5, 1}, {6, 3, 1}, {5, 4, 2}}, 10);
  for (int card : {1, 1, 2}) reveal(*s, card);
  // P0 13 (bust), P1 10 + 1 = 11 (bust after a hit), P2 11 - 1 = 10.
  check_down(*s, {{}, {1}, {-1}});
  const auto& r = *s->last_hand_result();
  EXPECT_TRUE(r.showdown);
  EXPECT_EQ(r.sums[0], 13);
  EXPECT_EQ(r.sums[1], 11);
  EXPECT_EQ(r.sums[2], 10);
  EXPECT_EQ(r.winners, std::vector<Player>{2});
  EXPECT_EQ(r.chip_change, (std::vector<int>{-1, -1, 2}));
}

TEST(HitStayRules, TiesSplitWithOddChipsToTheStarterSide) {
  // Hand 3 has ante 2: P0 and P2 tie on 9, P1 folds after betting 1 more.
  auto s = make(3)->new_state({30, 30, 30}, 3, 2);
  deal(*s, {{5, 3, 1}, {6, 3, 1}, {4, 4, 1}}, 9);
  for (int card : {1, 1, 1}) reveal(*s, card);  // P2, P0, P1 reveal in hand order
  s->apply_action(kCall);    // P2
  s->apply_action(bet(1));   // P0 bets to 3
  s->apply_action(kFold);    // P1
  s->apply_action(kCall);    // P2
  check_down(*s, {{}, {}, {}});
  const auto& r = *s->last_hand_result();
  EXPECT_EQ(r.pot, 8);
  EXPECT_EQ(r.winners, (std::vector<Player>{2, 0}));
  EXPECT_EQ(r.chip_change, (std::vector<int>{1, -2, 1}));
  // The next starter is drawn from the tied winners.
  EXPECT_EQ(s->phase(), Phase::kTieBreak);
  const auto outcomes = s->chance_outcomes();
  ASSERT_EQ(outcomes.size(), 2u);
  EXPECT_EQ(outcomes[0].action, 2);
  EXPECT_EQ(outcomes[1].action, 0);
}

TEST(HitStayRules, OddChipGoesToFirstWinnerInHandOrder) {
  auto s = make(3)->new_state({30, 30, 30}, 1, 1);
  deal(*s, {{5, 3, 1}, {6, 3, 1}, {4, 4, 1}}, 9);
  for (int card : {1, 1, 1}) reveal(*s, card);  // P1, P2, P0
  s->apply_action(bet(1));  // P1 bets to 2
  s->apply_action(kCall);   // P2
  s->apply_action(kFold);   // P0: pot is 2 + 2 + 1 = 5
  check_down(*s, {{}, {-1}, {}});  // P1 10 - 1 = 9 ties P2 on 9
  const auto& r = *s->last_hand_result();
  EXPECT_EQ(r.pot, 5);
  EXPECT_EQ(r.winners, (std::vector<Player>{1, 2}));
  EXPECT_EQ(r.chip_change, (std::vector<int>{-1, 1, 0}));  // 3 and 2 back from 2 each
}

TEST(HitStayRules, EveryoneBustSplitsThePot) {
  auto s = make(2)->new_state({30, 30}, 1, 0);
  deal(*s, {{7, 6, 1}, {6, 5, 1}}, 5);
  reveal(*s, 1);
  reveal(*s, 1);
  check_down(*s, {{}, {}});
  const auto& r = *s->last_hand_result();
  EXPECT_EQ(r.winners, (std::vector<Player>{0, 1}));
  EXPECT_EQ(r.chip_change, (std::vector<int>{0, 0}));
}

TEST(HitStayRules, GameEndsWhenOnePlayerHasEveryChip) {
  auto s = make(2)->new_state({1, 59}, 1, 1);
  deal(*s, {{7, 6, 5}, {3, 2, 1}}, 6);
  reveal(*s, 1);
  reveal(*s, 5);
  check_down(*s, {{}, {}});  // P0 busts on 18, P1 has 6
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->returns(), (std::vector<double>{-1.0, 1.0}));
}

TEST(HitStayRules, MaxHandsEndsTheGame) {
  auto s = make(2, 1)->new_state({30, 30}, 1, 0);
  deal(*s, {{7, 4, 2}, {6, 3, 1}}, 10);
  reveal(*s, 2);
  reveal(*s, 1);
  s->apply_action(bet(1));
  s->apply_action(kFold);
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->returns(), (std::vector<double>{1.0, -1.0}));
}

TEST(HitStayRules, IllegalActionsAreRejected) {
  auto s = make(2)->new_state({30, 30}, 1, 0);
  EXPECT_THROW(s->apply_action(99), std::invalid_argument);  // no such card kind
  deal(*s, {{7, 4, 2}, {6, 3, 1}}, 10);
  EXPECT_THROW(s->apply_action(kFold), std::invalid_argument);  // must reveal
}

// Plays many random and rule-based games, checking invariants at every move.
TEST(HitStayRandomPlay, InvariantsHold) {
  Rng rng(7);
  RandomAgent random;
  ThresholdAgent threshold;
  for (int game_index = 0; game_index < 300; ++game_index) {
    const int players = 2 + game_index % 5;
    const auto game = make(players, game_index % 3 == 0 ? 0 : 20);
    auto state = game->new_initial_state();
    auto& s = static_cast<HitStayState&>(*state);
    std::vector<Agent*> agents;
    for (int p = 0; p < players; ++p) agents.push_back(p % 2 == 0 ? static_cast<Agent*>(&random) : &threshold);
    int moves = 0;
    while (!s.is_terminal()) {
      ASSERT_LT(++moves, 200'000);
      ASSERT_EQ(chips_in_play(s), game->total_chips());
      const Player player = s.current_player();
      Action action;
      if (player == kChancePlayer) {
        double total = 0.0;
        for (const auto& o : s.chance_outcomes()) total += o.probability;
        ASSERT_NEAR(total, 1.0, 1e-9);
        action = sample_chance_outcome(s, rng);
      } else {
        const auto legal = s.legal_actions();
        ASSERT_FALSE(legal.empty());
        ASSERT_TRUE(std::ranges::is_sorted(legal));
        ASSERT_LT(legal.back(), game->num_distinct_actions());
        ASSERT_EQ(s.observation_tensor(player).size(), static_cast<std::size_t>(game->observation_size()));
        // Every card is somewhere.
        int cards = std::accumulate(s.deck().begin(), s.deck().end(), 0);
        for (Player p = 0; p < players; ++p) {
          cards += static_cast<int>(s.hole_cards(p).size() + s.face_up_cards(p).size());
        }
        ASSERT_EQ(cards, kDeckSize);
        action = agents[player]->select_action(s, rng);
      }
      s.apply_action(action);
    }
    const auto returns = s.returns();
    EXPECT_NEAR(std::accumulate(returns.begin(), returns.end(), 0.0), 0.0, 1e-9);
    for (double r : returns) {
      EXPECT_GE(r, game->min_return());
      EXPECT_LE(r, game->max_return());
    }
  }
}

// A resampled state must look the same to the player it was resampled for.
TEST(HitStayRandomPlay, ResampleKeepsWhatThePlayerSees) {
  Rng rng(11);
  RandomAgent agent;
  for (int game_index = 0; game_index < 30; ++game_index) {
    const auto game = make(2 + game_index % 4, 10);
    auto state = game->new_initial_state();
    int differs = 0;
    while (!state->is_terminal()) {
      const Player player = state->current_player();
      if (player >= 0) {
        const auto copy = state->resample_from_infostate(player, rng);
        ASSERT_EQ(copy->information_state_string(player), state->information_state_string(player));
        ASSERT_EQ(copy->observation_tensor(player), state->observation_tensor(player));
        ASSERT_EQ(copy->legal_actions(), state->legal_actions());
        differs += copy->to_string() != state->to_string() ? 1 : 0;
        // The copy plays on like a real state.
        auto& hs_copy = static_cast<HitStayState&>(*copy);
        int cards = std::accumulate(hs_copy.deck().begin(), hs_copy.deck().end(), 0);
        for (Player p = 0; p < game->num_players(); ++p) {
          cards += static_cast<int>(hs_copy.hole_cards(p).size() + hs_copy.face_up_cards(p).size());
        }
        ASSERT_EQ(cards, kDeckSize);
        copy->apply_action(agent.select_action(*copy, rng));
      }
      state->apply_action(player == kChancePlayer ? sample_chance_outcome(*state, rng)
                                                  : agent.select_action(*state, rng));
    }
    EXPECT_GT(differs, 0) << "resampling never changed hidden cards";
  }
}

TEST(HitStayRandomPlay, CloneIsIndependent) {
  Rng rng(3);
  auto state = make(3)->new_initial_state();
  for (int i = 0; i < 40 && !state->is_terminal(); ++i) {
    state->apply_action(state->is_chance_node() ? sample_chance_outcome(*state, rng)
                                                : state->legal_actions().front());
  }
  const auto copy = state->clone();
  EXPECT_EQ(copy->to_string(), state->to_string());
  EXPECT_EQ(copy->history().size(), state->history().size());
  const std::string before = state->to_string();
  copy->apply_action(copy->is_chance_node() ? sample_chance_outcome(*copy, rng)
                                            : copy->legal_actions().front());
  EXPECT_EQ(state->to_string(), before);
}

}  // namespace
}  // namespace rlcg::hit_stay
