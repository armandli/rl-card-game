#include "game/liars_dice/liars_dice.h"

#include <algorithm>
#include <memory>
#include <numeric>
#include <vector>

#include <gtest/gtest.h>

#include "game/core/agent.h"
#include "game/core/play.h"
#include "game/liars_dice/agents.h"

namespace rlcg::liars_dice {
namespace {

std::shared_ptr<const LiarsDiceGame> make(int players = 2, int dice = 5, bool wild = true,
                                          BidRule rule = BidRule::kQuantityOrFace, int max_rounds = 0) {
  return std::make_shared<LiarsDiceGame>(Config{players, dice, 6, wild, rule, max_rounds});
}

// Rolls the given dice; seats are rolled in seat order.
void roll(LiarsDiceState& s, const std::vector<std::vector<int>>& dice) {
  ASSERT_EQ(s.phase(), Phase::kRoll);
  for (const auto& hand : dice) {
    for (int d : hand) s.apply_action(d - 1);
  }
  ASSERT_EQ(s.phase(), Phase::kBid);
}

Action bid(const LiarsDiceState& s, int quantity, int face) {
  return static_cast<const LiarsDiceGame&>(s.game()).bid_action({quantity, face});
}

Action liar(const LiarsDiceState& s) {
  return static_cast<const LiarsDiceGame&>(s.game()).liar_action();
}

TEST(LiarsDiceRules, BidEncodingRoundTrips) {
  const auto game = make(3, 5);
  EXPECT_EQ(game->num_distinct_actions(), 15 * 6 + 1);
  for (Action a = 0; a < game->liar_action(); ++a) EXPECT_EQ(game->bid_action(game->bid_of(a)), a);
  EXPECT_EQ(game->bid_of(0), (Bid{1, 1}));
  EXPECT_EQ(game->bid_of(game->liar_action() - 1), (Bid{15, 6}));
}

TEST(LiarsDiceRules, BidRules) {
  const Bid two_threes{2, 3};
  // More dice of any face, or as many of a higher face.
  EXPECT_TRUE(is_raise(BidRule::kQuantityOrFace, two_threes, {3, 1}));
  EXPECT_TRUE(is_raise(BidRule::kQuantityOrFace, two_threes, {2, 4}));
  EXPECT_FALSE(is_raise(BidRule::kQuantityOrFace, two_threes, {1, 6}));
  // More of the same face, or any number of a higher face.
  EXPECT_TRUE(is_raise(BidRule::kSameFaceOrHigherFace, two_threes, {1, 6}));
  EXPECT_FALSE(is_raise(BidRule::kSameFaceOrHigherFace, two_threes, {3, 2}));
  // More of the same face, or as many of a higher face; never both.
  EXPECT_TRUE(is_raise(BidRule::kStrict, two_threes, {3, 3}));
  EXPECT_TRUE(is_raise(BidRule::kStrict, two_threes, {2, 5}));
  EXPECT_FALSE(is_raise(BidRule::kStrict, two_threes, {3, 4}));
  EXPECT_FALSE(is_raise(BidRule::kStrict, two_threes, {2, 3}));
}

TEST(LiarsDiceRules, StarterIsRandomAndDiceAreFair) {
  auto s = make(3)->new_initial_state();
  ASSERT_EQ(s->chance_outcomes().size(), 3u);
  s->apply_action(2);
  const auto outcomes = s->chance_outcomes();
  ASSERT_EQ(outcomes.size(), 6u);
  for (const auto& o : outcomes) EXPECT_DOUBLE_EQ(o.probability, 1.0 / 6);
  EXPECT_EQ(s->action_to_string(kChancePlayer, 4), "P0 rolls 5");
}

TEST(LiarsDiceRules, FirstBidderMustBidAnyBid) {
  auto s = make(2, 2)->new_state({2, 2}, 1);
  roll(*s, {{3, 5}, {2, 6}});
  EXPECT_EQ(s->current_player(), 1);
  const auto legal = s->legal_actions();
  EXPECT_EQ(legal.size(), 4u * 6);  // up to 4 dice of any face, no liar yet
  EXPECT_EQ(s->dice(0), (std::vector<int>{3, 5}));
}

TEST(LiarsDiceRules, OnesAreWildAndAChallengerWhoIsWrongLosesADie) {
  auto s = make(2, 2)->new_state({2, 2}, 0);
  roll(*s, {{4, 1}, {6, 4}});
  s->apply_action(bid(*s, 3, 4));  // two 4s and a wild 1: true
  s->apply_action(liar(*s));
  const RoundResult& r = *s->last_round();
  EXPECT_EQ(r.count, 3);
  EXPECT_EQ(r.loser, 1);
  EXPECT_EQ(r.dice[0], (std::vector<int>{1, 4}));
  EXPECT_EQ(s->dice_count(1), 1);
  EXPECT_EQ(s->round(), 2);
  roll(*s, {{2, 2}, {3}});
  EXPECT_EQ(s->current_player(), 1);  // the loser starts
}

TEST(LiarsDiceRules, WithoutWildsAnOverbidLoses) {
  auto s = make(2, 2, false)->new_state({2, 2}, 0);
  roll(*s, {{4, 1}, {6, 4}});
  s->apply_action(bid(*s, 3, 4));
  s->apply_action(liar(*s));
  EXPECT_EQ(s->last_round()->count, 2);
  EXPECT_EQ(s->last_round()->loser, 0);
}

TEST(LiarsDiceRules, ABidOnOnesCountsOnlyOnes) {
  auto s = make(2, 2)->new_state({2, 2}, 0);
  roll(*s, {{1, 3}, {3, 3}});
  s->apply_action(bid(*s, 2, 1));
  s->apply_action(liar(*s));
  EXPECT_EQ(s->last_round()->count, 1);
  EXPECT_EQ(s->last_round()->loser, 0);
}

TEST(LiarsDiceRules, LastPlayerWithDiceWins) {
  auto s = make(2, 2)->new_state({1, 2}, 0);
  roll(*s, {{5}, {2, 3}});
  s->apply_action(bid(*s, 2, 5));
  s->apply_action(liar(*s));
  EXPECT_TRUE(s->is_terminal());
  EXPECT_EQ(s->returns(), (std::vector<double>{-0.5, 0.5}));
}

TEST(LiarsDiceRules, EliminatedPlayersAreSkipped) {
  auto s = make(3, 2)->new_state({1, 2, 2}, 0);
  roll(*s, {{5}, {2, 3}, {4, 4}});
  s->apply_action(bid(*s, 4, 5));
  EXPECT_EQ(s->current_player(), 1);
  s->apply_action(liar(*s));  // P0 is out; the next seat starts
  EXPECT_EQ(s->dice_count(0), 0);
  roll(*s, {{}, {6, 6}, {1, 2}});
  EXPECT_EQ(s->current_player(), 1);
  s->apply_action(bid(*s, 1, 2));
  EXPECT_EQ(s->current_player(), 2);
  s->apply_action(bid(*s, 1, 3));
  EXPECT_EQ(s->current_player(), 1);  // P0 is skipped
}

TEST(LiarsDiceRules, MaxRoundsEndsTheGameAndSplitsTheWin) {
  auto s = make(3, 2, true, BidRule::kQuantityOrFace, 1)->new_state({2, 2, 2}, 0);
  roll(*s, {{2, 3}, {4, 5}, {5, 6}});
  s->apply_action(bid(*s, 6, 6));
  s->apply_action(liar(*s));
  ASSERT_TRUE(s->is_terminal());
  const auto r = s->returns();
  EXPECT_NEAR(r[0], -1.0 / 3, 1e-12);
  EXPECT_NEAR(r[1], 0.5 - 1.0 / 3, 1e-12);
  EXPECT_NEAR(r[2], 0.5 - 1.0 / 3, 1e-12);
}

TEST(LiarsDiceRules, StrictRuleLimitsRaises) {
  auto s = make(2, 2, true, BidRule::kStrict)->new_state({2, 2}, 0);
  roll(*s, {{2, 3}, {4, 5}});
  s->apply_action(bid(*s, 2, 3));
  const auto legal = s->legal_actions();
  std::vector<Action> expected{bid(*s, 2, 4), bid(*s, 2, 5), bid(*s, 2, 6), bid(*s, 3, 3),
                               bid(*s, 4, 3), liar(*s)};
  std::ranges::sort(expected);
  EXPECT_EQ(legal, expected);
}

TEST(LiarsDiceRules, TopBidLeavesOnlyLiar) {
  auto s = make(2, 2)->new_state({2, 2}, 0);
  roll(*s, {{6, 6}, {6, 1}});
  s->apply_action(bid(*s, 4, 6));
  EXPECT_EQ(s->legal_actions(), std::vector<Action>{liar(*s)});
}

TEST(LiarsDiceRules, OpponentDiceAreHidden) {
  const auto game = make(2, 3);
  auto a = game->new_state({3, 3}, 0);
  auto b = game->new_state({3, 3}, 0);
  roll(*a, {{1, 2, 3}, {4, 5, 6}});
  roll(*b, {{1, 2, 3}, {6, 6, 6}});
  EXPECT_EQ(a->information_state_string(0), b->information_state_string(0));
  EXPECT_EQ(a->observation_tensor(0), b->observation_tensor(0));
  EXPECT_NE(a->observation_tensor(1), b->observation_tensor(1));
}

TEST(LiarsDiceRandomPlay, InvariantsHold) {
  Rng rng(13);
  RandomAgent random;
  ProbabilityAgent probability;
  for (int index = 0; index < 200; ++index) {
    const int players = 2 + index % 5;
    const auto game = std::make_shared<LiarsDiceGame>(
        Config{players, 1 + index % 5, 4 + index % 3, index % 2 == 0,
               static_cast<BidRule>(index % 3), index % 4 == 0 ? 1 : 0});
    auto state = game->new_initial_state();
    auto& s = static_cast<LiarsDiceState&>(*state);
    std::vector<Agent*> agents;
    for (int p = 0; p < players; ++p) agents.push_back(p % 2 == 0 ? static_cast<Agent*>(&probability) : &random);
    int moves = 0;
    while (!s.is_terminal()) {
      ASSERT_LT(++moves, 100'000);
      const Player player = s.current_player();
      if (player == kChancePlayer) {
        s.apply_action(sample_chance_outcome(s, rng));
        continue;
      }
      ASSERT_GT(s.dice_count(player), 0);
      const auto legal = s.legal_actions();
      ASSERT_FALSE(legal.empty());
      ASSERT_TRUE(std::ranges::is_sorted(legal));
      ASSERT_LT(legal.back(), game->num_distinct_actions());
      ASSERT_EQ(s.observation_tensor(player).size(), static_cast<std::size_t>(game->observation_size()));
      const auto copy = s.resample_from_infostate(player, rng);
      ASSERT_EQ(copy->information_state_string(player), s.information_state_string(player));
      ASSERT_EQ(copy->observation_tensor(player), s.observation_tensor(player));
      s.apply_action(agents[player]->select_action(s, rng));
    }
    const auto returns = s.returns();
    EXPECT_NEAR(std::accumulate(returns.begin(), returns.end(), 0.0), 0.0, 1e-9);
    for (double r : returns) {
      EXPECT_GE(r, game->min_return() - 1e-12);
      EXPECT_LE(r, game->max_return() + 1e-12);
    }
  }
}

}  // namespace
}  // namespace rlcg::liars_dice
