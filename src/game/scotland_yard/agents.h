#pragma once

#include <string>

#include "game/core/agent.h"

namespace rlcg::scotland_yard {

// Baseline Mr. X. Moves to the station farthest from the nearest detective, saving
// bus and underground tickets on ties; uses a black ticket right after surfacing and
// a double move when a detective is one move away.
class EvasiveMrX final : public Agent {
 public:
  std::string name() const override { return "evasive"; }
  Action select_action(const State& state, Rng& rng) override;
};

// Baseline detective, reading only its View. Moves to cut the average distance to
// the stations Mr. X may be at, preferring taxi tickets on ties.
class GreedyDetective final : public Agent {
 public:
  std::string name() const override { return "greedy"; }
  Action select_action(const State& state, Rng& rng) override;
};

}  // namespace rlcg::scotland_yard
