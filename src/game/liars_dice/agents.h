#pragma once

#include <string>

#include "game/core/agent.h"

namespace rlcg::liars_dice {

// A baseline that reads only its own View. It treats unseen dice as uniformly random,
// calls "liar" when the standing bid is less likely than `challenge_below` to be
// true, and otherwise makes the raise most likely to be true (the lowest such bid on
// ties).
class ProbabilityAgent final : public Agent {
 public:
  explicit ProbabilityAgent(double challenge_below = 0.4) : challenge_below_(challenge_below) {}
  std::string name() const override { return "probability"; }
  Action select_action(const State& state, Rng& rng) override;

 private:
  double challenge_below_;
};

}  // namespace rlcg::liars_dice
