#pragma once

#include <string>

#include "game/core/game.h"
#include "util/random.h"

namespace rlcg {

// Chooses moves for whichever player is to act. An agent is handed the whole State
// but must only use what the acting player may see: legal_actions,
// observation_string/tensor, information_state_string, resample_from_infostate, or
// a game's player view (such as hit_stay::HitStayState::view).
class Agent {
 public:
  virtual ~Agent() = default;
  virtual std::string name() const = 0;
  // Called only at player nodes; returns one of state.legal_actions().
  virtual Action select_action(const State& state, Rng& rng) = 0;
};

// Picks a legal action uniformly at random.
class RandomAgent final : public Agent {
 public:
  std::string name() const override { return "random"; }
  Action select_action(const State& state, Rng& rng) override;
};

}  // namespace rlcg
