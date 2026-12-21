#pragma once

#include <functional>
#include <span>
#include <vector>

#include "game/core/agent.h"
#include "game/core/game.h"
#include "util/random.h"

namespace rlcg {

// Draws an outcome at a chance node with the probabilities chance_outcomes() gives.
Action sample_chance_outcome(const State& state, Rng& rng);

// Called before each move with the state it is applied to.
using MoveObserver = std::function<void(const State& state, Player player, Action action)>;

struct EpisodeStats {
  std::vector<double> returns;
  int player_moves = 0;
  int chance_moves = 0;
};

// Plays `state` to the end: agents[p] moves for player p, chance is sampled.
EpisodeStats play_episode(State& state, std::span<Agent* const> agents, Rng& rng,
                          const MoveObserver& observer = {});

}  // namespace rlcg
