#include "game/core/play.h"

#include <format>
#include <stdexcept>

namespace rlcg {

Action sample_chance_outcome(const State& state, Rng& rng) {
  const std::vector<ChanceOutcome> outcomes = state.chance_outcomes();
  if (outcomes.empty()) throw std::logic_error("sample_chance_outcome: not a chance node");
  std::vector<double> weights;
  weights.reserve(outcomes.size());
  for (const ChanceOutcome& o : outcomes) weights.push_back(o.probability);
  return outcomes[rng.sample_weighted(weights)].action;
}

EpisodeStats play_episode(State& state, std::span<Agent* const> agents, Rng& rng,
                          const MoveObserver& observer) {
  if (static_cast<int>(agents.size()) != state.game().num_players()) {
    throw std::invalid_argument(std::format("play_episode: {} agents for {} players",
                                            agents.size(), state.game().num_players()));
  }
  EpisodeStats stats;
  while (!state.is_terminal()) {
    const Player player = state.current_player();
    Action action;
    if (player == kChancePlayer) {
      action = sample_chance_outcome(state, rng);
      ++stats.chance_moves;
    } else {
      action = agents[player]->select_action(state, rng);
      ++stats.player_moves;
    }
    if (observer) observer(state, player, action);
    state.apply_action(action);
  }
  stats.returns = state.returns();
  return stats;
}

}  // namespace rlcg
