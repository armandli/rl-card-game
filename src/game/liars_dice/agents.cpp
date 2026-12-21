#include "game/liars_dice/agents.h"

#include <cmath>
#include <stdexcept>
#include <vector>

#include "game/liars_dice/liars_dice.h"

namespace rlcg::liars_dice {
namespace {

// P(X >= k) for X ~ Binomial(n, p).
double at_least(int k, int n, double p) {
  if (k <= 0) return 1.0;
  if (k > n) return 0.0;
  double total = 0.0;
  for (int x = k; x <= n; ++x) {
    const double log_choose = std::lgamma(n + 1.0) - std::lgamma(x + 1.0) - std::lgamma(n - x + 1.0);
    total += std::exp(log_choose + x * std::log(p) + (n - x) * std::log1p(-p));
  }
  return total;
}

}  // namespace

Action ProbabilityAgent::select_action(const State& state, Rng& /*rng*/) {
  const auto* ld = dynamic_cast<const LiarsDiceState*>(&state);
  if (ld == nullptr) throw std::invalid_argument("ProbabilityAgent plays only liars_dice");
  const auto& game = static_cast<const LiarsDiceGame&>(state.game());
  const Config& config = game.config();
  const View v = ld->view(state.current_player());
  const int unseen = v.total_dice - static_cast<int>(v.dice.size());

  const auto chance_true = [&](const Bid& bid) {
    const bool wild = config.wild_ones && bid.face != 1;
    const double p = (wild ? 2.0 : 1.0) / config.faces;
    return at_least(bid.quantity - v.own_matches(bid, config.wild_ones), unseen, p);
  };

  const std::vector<Action> legal = state.legal_actions();
  if (!v.bids.empty() && chance_true(v.bids.back().bid) < challenge_below_) {
    return game.liar_action();
  }
  Action best = legal.back();  // liar, if no raise is worth making
  double best_chance = v.bids.empty() ? -1.0 : challenge_below_;
  for (Action a : legal) {
    if (a == game.liar_action()) continue;
    const double chance = chance_true(game.bid_of(a));
    if (chance > best_chance) {
      best = a;
      best_chance = chance;
    }
  }
  return best;
}

}  // namespace rlcg::liars_dice
