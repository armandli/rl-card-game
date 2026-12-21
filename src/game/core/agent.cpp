#include "game/core/agent.h"

#include <stdexcept>
#include <vector>

namespace rlcg {

Action RandomAgent::select_action(const State& state, Rng& rng) {
  const std::vector<Action> legal = state.legal_actions();
  if (legal.empty()) throw std::logic_error("RandomAgent: no legal action");
  return legal[rng.uniform_int(0, static_cast<int>(legal.size()) - 1)];
}

}  // namespace rlcg
