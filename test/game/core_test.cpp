#include <memory>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include "game/core/agent.h"
#include "game/core/play.h"
#include "game/core/registry.h"

namespace rlcg {
namespace {

TEST(Registry, MakesGamesWithParams) {
  EXPECT_EQ(registered_games(), (std::vector<std::string>{"hit_stay", "holdem", "liars_dice", "scotland_yard"}));
  const auto game = make_game("hit_stay", {{"players", 4}, {"chips", 40}});
  EXPECT_EQ(game->name(), "hit_stay");
  EXPECT_EQ(game->num_players(), 4);
  EXPECT_EQ(game->max_return(), 120.0);
}

TEST(Registry, RejectsUnknownNamesAndParams) {
  EXPECT_THROW(make_game("go_fish"), std::invalid_argument);
  EXPECT_THROW(make_game("hit_stay", {{"hand", 3}}), std::invalid_argument);
}

TEST(PlayEpisode, PlaysToTheEndWithZeroSumReturns) {
  const auto game = make_game("hit_stay", {{"players", 3}, {"max_hands", 30}});
  RandomAgent a, b, c;
  std::vector<Agent*> agents{&a, &b, &c};
  Rng rng(42);
  auto state = game->new_initial_state();
  int observed = 0;
  const EpisodeStats stats =
      play_episode(*state, agents, rng, [&](const State&, Player, Action) { ++observed; });
  EXPECT_TRUE(state->is_terminal());
  EXPECT_EQ(observed, stats.player_moves + stats.chance_moves);
  EXPECT_EQ(static_cast<int>(state->history().size()), observed);
  double sum = 0.0;
  for (double r : stats.returns) sum += r;
  EXPECT_DOUBLE_EQ(sum, 0.0);
  EXPECT_THROW(state->apply_action(0), std::logic_error);
}

TEST(PlayEpisode, NeedsOneAgentPerPlayer) {
  const auto game = make_game("hit_stay");
  RandomAgent a;
  std::vector<Agent*> agents{&a};
  Rng rng(1);
  auto state = game->new_initial_state();
  EXPECT_THROW(play_episode(*state, agents, rng), std::invalid_argument);
}

TEST(Rng, SampleWeightedSkipsZeroWeights) {
  Rng rng(5);
  const std::vector<double> weights{0.0, 1.0, 0.0, 3.0};
  std::vector<int> counts(4, 0);
  for (int i = 0; i < 4000; ++i) ++counts[rng.sample_weighted(weights)];
  EXPECT_EQ(counts[0], 0);
  EXPECT_EQ(counts[2], 0);
  EXPECT_NEAR(counts[3] / 4000.0, 0.75, 0.05);
}

}  // namespace
}  // namespace rlcg
