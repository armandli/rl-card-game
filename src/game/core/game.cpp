#include "game/core/game.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace rlcg {

std::vector<std::uint8_t> State::legal_actions_mask() const {
  std::vector<std::uint8_t> mask(game().num_distinct_actions(), 0);
  for (Action a : legal_actions()) mask[a] = 1;
  return mask;
}

std::vector<float> State::observation_tensor(Player player) const {
  std::vector<float> out(game().observation_size(), 0.0f);
  write_observation_tensor(player, out);
  return out;
}

void State::apply_action(Action action) {
  const Player player = current_player();
  if (player == kTerminalPlayer) {
    throw std::logic_error(std::format("{}: apply_action on a terminal state", game().name()));
  }
  if (player == kChancePlayer) {
    const auto outcomes = chance_outcomes();
    const bool possible = std::ranges::any_of(outcomes, [&](const ChanceOutcome& o) {
      return o.action == action && o.probability > 0.0;
    });
    if (!possible) {
      throw std::invalid_argument(
          std::format("{}: {} is not a possible chance outcome", game().name(), action));
    }
  } else if (!std::ranges::binary_search(legal_actions(), action)) {
    throw std::invalid_argument(
        std::format("{}: action {} is not legal for player {}", game().name(), action, player));
  }
  do_apply_action(action);
  history_.push_back({player, action});
}

}  // namespace rlcg
