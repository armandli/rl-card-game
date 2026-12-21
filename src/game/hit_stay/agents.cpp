#include "game/hit_stay/agents.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "game/hit_stay/hit_stay.h"

namespace rlcg::hit_stay {
namespace {

double expected_draw(const View& v) {
  double total = 0.0;
  int count = 0;
  for (int k = 0; k < kNumKinds; ++k) {
    total += static_cast<double>(v.unseen[k]) * kKindValue[k];
    count += v.unseen[k];
  }
  return count > 0 ? total / count : 0.0;
}

Action bet_action(int k) { return kBet + k - 1; }

}  // namespace

Action ThresholdAgent::select_action(const State& state, Rng& /*rng*/) {
  const auto* hs = dynamic_cast<const HitStayState*>(&state);
  if (hs == nullptr) throw std::invalid_argument("ThresholdAgent plays only hit_stay");
  const std::vector<Action> legal = state.legal_actions();
  const auto is_legal = [&](Action a) { return std::ranges::binary_search(legal, a); };
  const View v = hs->view(state.current_player());

  if (v.phase == Phase::kReveal) return legal.back();  // the lowest distinct card

  if (v.phase == Phase::kDraw) {
    const bool hit = v.own_sum() + expected_draw(v) + margin_ <= v.limit;
    return hit && is_legal(kHit) ? kHit : kStay;
  }

  // Betting. `gap` is how far below the limit the hand is; negative means bust.
  const int gap = v.limit - v.own_sum();
  const bool after_draw = v.phase == Phase::kBet2;
  if (gap < 0) return is_legal(kFold) ? kFold : kCall;
  const bool strong = after_draw ? gap <= 1 : gap <= 4;
  if (strong && v.to_call == 0 && v.max_raise() > 0) {
    return bet_action(std::clamp(v.pot / 2, 1, v.max_raise()));
  }
  const bool cheap = v.to_call * 3 <= v.pot;
  if (strong || cheap || !after_draw || gap <= 2) return kCall;
  return is_legal(kFold) ? kFold : kCall;
}

}  // namespace rlcg::hit_stay
