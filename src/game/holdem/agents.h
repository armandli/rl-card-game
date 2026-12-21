#pragma once

#include <string>

#include "game/core/agent.h"

namespace rlcg::holdem {

// Always checks or calls: the "calling station" baseline.
class CallAgent final : public Agent {
 public:
  std::string name() const override { return "call"; }
  Action select_action(const State& state, Rng& rng) override;
};

// A baseline that reads only its own View. It estimates its chance of winning at
// showdown by dealing random opponent hands and boards, raises about the pot with a
// strong hand, calls when that chance beats the pot odds, and folds otherwise.
class EquityAgent final : public Agent {
 public:
  explicit EquityAgent(int samples = 200) : samples_(samples) {}
  std::string name() const override { return "equity"; }
  Action select_action(const State& state, Rng& rng) override;

 private:
  int samples_;
};

}  // namespace rlcg::holdem
