#include "game/holdem/holdem.h"

#include <algorithm>
#include <memory>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "game/core/agent.h"
#include "game/core/play.h"
#include "game/holdem/agents.h"

namespace rlcg::holdem {
namespace {

std::shared_ptr<const HoldemGame> make(int players, int chips = 200, int max_hands = 0,
                                       BetSizing sizing = BetSizing::kAbstract) {
  Config config;
  config.num_players = players;
  config.starting_chips = chips;
  config.max_hands = max_hands;
  config.bet_sizing = sizing;
  return std::make_shared<HoldemGame>(config);
}

Card card(std::string_view text) { return *cards::parse_card(text); }

// Deals holes[p] ("As Kd") to each seat, in whatever order the dealer goes.
void deal_holes(HoldemState& s, const std::vector<std::string>& holes) {
  ASSERT_EQ(s.phase(), Phase::kDealHole);
  std::vector<int> next(holes.size(), 0);
  while (s.phase() == Phase::kDealHole) {
    const std::string desc = s.action_to_string(kChancePlayer, 0);  // "deal 2c to P<seat>"
    const Player p = std::stoi(desc.substr(desc.rfind('P') + 1));
    s.apply_action(card(std::string_view(holes[p]).substr(3 * next[p]++, 2)));
  }
}

// Plays out the hand: board cards from `board` at chance nodes, check/call otherwise.
void check_down(HoldemState& s, std::string_view board) {
  const int hand = s.hand();
  std::size_t next = 0;
  while (!s.is_terminal() && s.hand() == hand) {
    if (s.is_chance_node()) {
      s.apply_action(card(board.substr(next, 2)));
      next += 3;
    } else {
      s.apply_action(kCheckCall);
    }
  }
}

int chips_in_play(const HoldemState& s) {
  int total = s.pot();
  for (Player p = 0; p < s.game().num_players(); ++p) total += s.chips(p);
  return total;
}

TEST(HoldemRules, BlindScheduleDoubles) {
  Config config;
  config.small_blind = 5;
  config.big_blind = 10;
  config.ante = 1;
  config.blind_increase_every = 3;
  EXPECT_EQ(blinds_for_hand(config, 3).big, 10);
  EXPECT_EQ(blinds_for_hand(config, 4).big, 20);
  EXPECT_EQ(blinds_for_hand(config, 7).small, 20);
  EXPECT_EQ(blinds_for_hand(config, 7).ante, 4);
}

TEST(HoldemRules, HeadsUpButtonPostsSmallBlindAndActsFirstPreflop) {
  auto s = make(2)->new_state({200, 200}, 1, 0);
  EXPECT_EQ(s->chips(0), 199);  // button posts the small blind
  EXPECT_EQ(s->chips(1), 198);
  deal_holes(*s, {"As Ks", "2c 7d"});
  ASSERT_EQ(s->phase(), Phase::kPreflop);
  EXPECT_EQ(s->current_player(), 0);
  s->apply_action(kCheckCall);  // complete
  EXPECT_EQ(s->current_player(), 1);
  EXPECT_EQ(s->action_to_string(1, kCheckCall), "check");  // the big blind's option
  s->apply_action(kCheckCall);
  for (std::string_view c : {"2h", "3h", "4h"}) s->apply_action(card(c));
  EXPECT_EQ(s->current_player(), 1);  // the big blind acts first after the flop
}

TEST(HoldemRules, ActionOrderAndButtonMoveWithThreePlayers) {
  auto s = make(3)->new_state({200, 200, 200}, 1, 2);
  // Button P2, small blind P0, big blind P1; P2 acts first preflop.
  EXPECT_EQ(s->view(0).small_blind_seat, 0);
  EXPECT_EQ(s->view(0).big_blind_seat, 1);
  deal_holes(*s, {"As Ks", "2c 7d", "9h 9d"});
  EXPECT_EQ(s->current_player(), 2);
  s->apply_action(kCheckCall);
  s->apply_action(kCheckCall);
  s->apply_action(kCheckCall);
  for (std::string_view c : {"2h", "3h", "4h"}) s->apply_action(card(c));
  EXPECT_EQ(s->current_player(), 0);  // left of the button
  check_down(*s, "5c 6c");
  EXPECT_EQ(s->hand(), 2);
  EXPECT_EQ(s->button(), 0);
}

TEST(HoldemRules, AbstractMenuSizesAgainstThePot) {
  auto s = make(2)->new_state({200, 200}, 1, 0);
  deal_holes(*s, {"As Ks", "2c 7d"});
  // Button faces 1 more with 3 in the pot; the pot after calling is 4.
  EXPECT_EQ(s->legal_actions(),
            (std::vector<Action>{kFold, kCheckCall, kMinRaise, kThreeQuarterPot, kPot, kTwoPot, kAllIn}));
  EXPECT_EQ(s->raise_to(kMinRaise), 4);
  EXPECT_FALSE(s->raise_to(kHalfPot));  // also 4: offered once
  EXPECT_EQ(s->raise_to(kThreeQuarterPot), 5);
  EXPECT_EQ(s->raise_to(kPot), 6);
  EXPECT_EQ(s->raise_to(kTwoPot), 10);
  EXPECT_EQ(s->raise_to(kAllIn), 200);
  EXPECT_EQ(s->action_to_string(0, kPot), "raise to 6");
  EXPECT_EQ(s->raise_action(7), kPot);
}

TEST(HoldemRules, ExactMenuOffersEveryLegalSize) {
  const auto game = make(2, 200, 0, BetSizing::kExact);
  EXPECT_EQ(game->num_distinct_actions(), kRaiseTo + 401);
  auto s = game->new_state({200, 200}, 1, 0);
  deal_holes(*s, {"As Ks", "2c 7d"});
  const auto legal = s->legal_actions();
  EXPECT_EQ(legal.size(), 2u + (200 - 4 + 1));
  EXPECT_EQ(legal[2], kRaiseTo + 4);
  EXPECT_EQ(legal.back(), kRaiseTo + 200);
}

TEST(HoldemRules, MinimumRaiseIsTheLastRaise) {
  auto s = make(2, 200, 0, BetSizing::kExact)->new_state({200, 200}, 1, 0);
  deal_holes(*s, {"As Ks", "2c 7d"});
  s->apply_action(kRaiseTo + 10);  // a raise of 8
  EXPECT_EQ(s->view(1).min_raise_to, 18);
  EXPECT_FALSE(s->raise_to(kRaiseTo + 17));
  s->apply_action(kRaiseTo + 30);  // a raise of 20
  EXPECT_EQ(s->view(0).min_raise_to, 50);
}

TEST(HoldemRules, ShortAllInDoesNotReopenBetting) {
  auto s = make(3, 200, 0, BetSizing::kExact)->new_state({200, 14, 200}, 1, 0);
  // Button P0, small blind P1 (14 chips), big blind P2.
  deal_holes(*s, {"As Ks", "Qc Qd", "9h 9d"});
  s->apply_action(kRaiseTo + 10);  // P0 raises by 8
  s->apply_action(kRaiseTo + 14);  // P1 all-in, a raise of only 4
  EXPECT_GT(s->legal_actions().size(), 2u);  // P2 has not acted and may raise
  s->apply_action(kCheckCall);
  EXPECT_EQ(s->current_player(), 0);
  EXPECT_EQ(s->legal_actions(), (std::vector<Action>{kFold, kCheckCall}));
}

TEST(HoldemRules, SidePotsGoToTheBestEligibleHand) {
  auto s = make(3)->new_state({50, 100, 150}, 1, 0);
  // P0 has the best hand but only covers the main pot; P1 beats P2 for the side pot.
  deal_holes(*s, {"As Ad", "Ks Kd", "Qs Qd"});
  s->apply_action(kAllIn);       // P0 to 50
  s->apply_action(kAllIn);       // P1 to 100
  s->apply_action(kCheckCall);   // P2 calls 100
  check_down(*s, "2c 7h 9d Jc 3s");
  const HandResult& r = *s->last_hand_result();
  ASSERT_EQ(r.pots.size(), 2u);
  EXPECT_EQ(r.pots[0].amount, 150);
  EXPECT_EQ(r.pots[0].winners, std::vector<Player>{0});
  EXPECT_EQ(r.pots[1].amount, 100);
  EXPECT_EQ(r.pots[1].winners, std::vector<Player>{1});
  EXPECT_EQ(r.chip_change, (std::vector<int>{100, 0, -100}));
  EXPECT_EQ(chips_in_play(*s), 300);
}

TEST(HoldemRules, SplitPotOddChipGoesLeftOfTheButton) {
  auto s = make(3)->new_state({200, 200, 200}, 1, 0);
  deal_holes(*s, {"2c 3d", "4c 5d", "6c 7d"});
  s->apply_action(kCheckCall);  // P0 (button) calls 2
  s->apply_action(kFold);       // P1 folds its small blind
  s->apply_action(kCheckCall);  // P2 checks
  check_down(*s, "As Ks Qs Js Ts");  // everyone plays the royal flush on the board
  const HandResult& r = *s->last_hand_result();
  EXPECT_EQ(r.pots[0].winners, (std::vector<Player>{2, 0}));
  EXPECT_EQ(r.chip_change, (std::vector<int>{0, -1, 1}));
}

TEST(HoldemRules, FoldAwardsThePotAndReturnsTheUncalledBet) {
  auto s = make(2, 200, 1)->new_state({200, 200}, 1, 0);
  deal_holes(*s, {"As Ks", "2c 7d"});
  s->apply_action(kPot);  // raise to 6
  s->apply_action(kFold);
  EXPECT_TRUE(s->is_terminal());
  EXPECT_FALSE(s->last_hand_result()->showdown);
  EXPECT_EQ(s->returns(), (std::vector<double>{2.0, -2.0}));
}

TEST(HoldemRules, AllInRunsOutTheBoardAndEndsTheGame) {
  auto s = make(2)->new_state({2, 398}, 1, 1);
  // P0 is all-in posting the big blind; P1 (button) only has to call.
  deal_holes(*s, {"2c 7d", "As Ad"});
  EXPECT_EQ(s->legal_actions(), (std::vector<Action>{kFold, kCheckCall}));
  s->apply_action(kCheckCall);
  for (std::string_view c : {"Kh", "Qh", "9s", "5c"}) {
    ASSERT_TRUE(s->is_chance_node());
    s->apply_action(card(c));
  }
  s->apply_action(card("3d"));
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->returns(), (std::vector<double>{-2.0, 2.0}));
}

TEST(HoldemRules, OpponentCardsAreHidden) {
  auto s = make(2)->new_state({200, 200}, 1, 0);
  deal_holes(*s, {"As Ks", "2c 7d"});
  auto other = make(2)->new_state({200, 200}, 1, 0);
  deal_holes(*other, {"As Ks", "Qh Qd"});
  EXPECT_EQ(s->information_state_string(0), other->information_state_string(0));
  EXPECT_EQ(s->observation_tensor(0), other->observation_tensor(0));
  EXPECT_NE(s->observation_tensor(1), other->observation_tensor(1));
  const auto obs = s->observation_tensor(0);
  EXPECT_EQ(obs[kNumPhases + card("As")], 1.0f);
  EXPECT_EQ(std::accumulate(obs.begin() + kNumPhases, obs.begin() + kNumPhases + cards::kNumCards, 0.0f), 2.0f);
}

// Plays many games between assorted agents, checking invariants at every move.
TEST(HoldemRandomPlay, InvariantsHold) {
  Rng rng(21);
  RandomAgent random;
  CallAgent call;
  EquityAgent equity(20);
  std::vector<Agent*> pool{&random, &random, &call, &equity};
  for (int index = 0; index < 120; ++index) {
    const int players = 2 + index % 6;
    Config config;
    config.num_players = players;
    config.starting_chips = 40 + 30 * (index % 4);
    config.ante = index % 3 == 0 ? 1 : 0;
    config.blind_increase_every = index % 2 == 0 ? 5 : 0;
    config.max_hands = index % 5 == 0 ? 0 : 30;
    config.bet_sizing = index % 4 == 1 ? BetSizing::kExact : BetSizing::kAbstract;
    const auto game = std::make_shared<HoldemGame>(config);
    auto state = game->new_initial_state();
    auto& s = static_cast<HoldemState&>(*state);
    std::vector<Agent*> agents;
    for (int p = 0; p < players; ++p) agents.push_back(pool[(index + p) % pool.size()]);
    int moves = 0;
    while (!s.is_terminal()) {
      ASSERT_LT(++moves, 500'000);
      ASSERT_EQ(chips_in_play(s), game->total_chips());
      int dealt = static_cast<int>(s.board().size());
      for (Player p = 0; p < players; ++p) dealt += static_cast<int>(s.hole_cards(p).size());
      std::vector<Card> all(s.board());
      for (Player p = 0; p < players; ++p) all.insert(all.end(), s.hole_cards(p).begin(), s.hole_cards(p).end());
      std::ranges::sort(all);
      ASSERT_EQ(std::ranges::adjacent_find(all), all.end()) << "a card was dealt twice";
      const Player player = s.current_player();
      Action action;
      if (player == kChancePlayer) {
        ASSERT_EQ(static_cast<int>(s.chance_outcomes().size()),
                  s.phase() == Phase::kChooseButton ? players : cards::kNumCards - dealt);
        action = sample_chance_outcome(s, rng);
      } else {
        const auto legal = s.legal_actions();
        ASSERT_FALSE(legal.empty());
        ASSERT_TRUE(std::ranges::is_sorted(legal));
        ASSERT_LT(legal.back(), game->num_distinct_actions());
        for (Action a : legal) {
          if (a >= kRaiseTo) ASSERT_TRUE(s.raise_to(a));
        }
        ASSERT_EQ(s.observation_tensor(player).size(), static_cast<std::size_t>(game->observation_size()));
        action = agents[player]->select_action(s, rng);
      }
      s.apply_action(action);
    }
    const auto returns = s.returns();
    EXPECT_NEAR(std::accumulate(returns.begin(), returns.end(), 0.0), 0.0, 1e-9);
  }
}

TEST(HoldemRandomPlay, ResampleKeepsWhatThePlayerSees) {
  Rng rng(5);
  RandomAgent agent;
  for (int index = 0; index < 30; ++index) {
    const auto game = make(2 + index % 5, 100, 8);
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
        // The copy plays on to the end of the game like a real state.
        while (!copy->is_terminal()) {
          copy->apply_action(copy->is_chance_node() ? sample_chance_outcome(*copy, rng)
                                                    : agent.select_action(*copy, rng));
        }
      }
      state->apply_action(player == kChancePlayer ? sample_chance_outcome(*state, rng)
                                                  : agent.select_action(*state, rng));
    }
    EXPECT_GT(differs, 0);
  }
}

}  // namespace
}  // namespace rlcg::holdem
