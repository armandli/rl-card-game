#include "game/core/play.h"

#include <algorithm>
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

void MatchStats::add(const EpisodeStats& episode) {
  const auto n = episode.returns.size();
  wins.resize(n, 0.0);
  total_return.resize(n, 0.0);
  const double best = *std::ranges::max_element(episode.returns);
  const auto winners = std::ranges::count(episode.returns, best);
  for (std::size_t p = 0; p < n; ++p) {
    total_return[p] += episode.returns[p];
    if (episode.returns[p] == best) wins[p] += 1.0 / static_cast<double>(winners);
  }
  ++games;
  player_moves += episode.player_moves;
}

std::string MatchStats::to_string(std::span<Agent* const> agents) const {
  std::string out = std::format("{:<6}{:<12}{:>8}{:>12}\n", "seat", "agent", "wins", "avg return");
  for (std::size_t p = 0; p < wins.size(); ++p) {
    out += std::format("P{:<5}{:<12}{:>7.1f}%{:>+12.2f}\n", p,
                       p < agents.size() ? agents[p]->name() : "?", 100.0 * wins[p] / games,
                       total_return[p] / games);
  }
  out += std::format("avg decisions per game {:.1f}", static_cast<double>(player_moves) / games);
  return out;
}

}  // namespace rlcg
