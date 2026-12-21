#pragma once

#include <string>

#include "game/core/agent.h"

namespace rlcg::hit_stay {

// A fixed-rule baseline for evaluating learned agents. It reads only its own View:
// shows its lowest card, hits while the expected next card fits under the limit with
// `margin` to spare, and bets by how close its sum is to the limit.
class ThresholdAgent final : public Agent {
 public:
  explicit ThresholdAgent(int margin = 1) : margin_(margin) {}
  std::string name() const override { return "threshold"; }
  Action select_action(const State& state, Rng& rng) override;

 private:
  int margin_;
};

}  // namespace rlcg::hit_stay
