#include "game/holdem/agents.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "game/cards/hand_eval.h"
#include "game/holdem/holdem.h"

namespace rlcg::holdem {
namespace {

const HoldemState& as_holdem(const State& state) {
  const auto* holdem = dynamic_cast<const HoldemState*>(&state);
  if (holdem == nullptr) throw std::invalid_argument("this agent plays only holdem");
  return *holdem;
}

// Share of the pot the viewer wins against `opponents` random hands, on average.
double estimate_equity(const View& v, int opponents, int samples, Rng& rng) {
  cards::CardSet known;
  for (Card c : v.hole) known.insert(c);
  for (Card c : v.board) known.insert(c);
  std::vector<Card> pool;
  for (Card c = 0; c < cards::kNumCards; ++c) {
    if (!known.contains(c)) pool.push_back(c);
  }
  const int board_needed = kBoardCards - static_cast<int>(v.board.size());
  const int draw = board_needed + kHoleCards * opponents;

  double won = 0.0;
  std::vector<Card> mine(v.hole);
  std::vector<Card> theirs(kHoleCards);
  for (int s = 0; s < samples; ++s) {
    // Partial Fisher-Yates: the first `draw` cards of the pool are a random sample.
    for (int i = 0; i < draw; ++i) {
      std::swap(pool[i], pool[rng.uniform_int(i, static_cast<int>(pool.size()) - 1)]);
    }
    std::vector<Card> board(v.board);
    board.insert(board.end(), pool.begin(), pool.begin() + board_needed);
    mine.resize(kHoleCards);
    mine.insert(mine.end(), board.begin(), board.end());
    const cards::HandValue my_value = cards::evaluate_hand(mine);
    int ties = 0;
    bool lost = false;
    for (int o = 0; o < opponents && !lost; ++o) {
      theirs.assign(pool.begin() + board_needed + kHoleCards * o,
                    pool.begin() + board_needed + kHoleCards * (o + 1));
      theirs.insert(theirs.end(), board.begin(), board.end());
      const cards::HandValue value = cards::evaluate_hand(theirs);
      if (value > my_value) lost = true;
      if (value == my_value) ++ties;
    }
    if (!lost) won += 1.0 / (ties + 1);
  }
  return won / samples;
}

}  // namespace

Action CallAgent::select_action(const State& state, Rng& /*rng*/) {
  as_holdem(state);
  return kCheckCall;
}

Action EquityAgent::select_action(const State& state, Rng& rng) {
  const HoldemState& holdem = as_holdem(state);
  const View v = holdem.view(state.current_player());
  int opponents = 0;
  for (Player p = 0; p < static_cast<int>(v.seats.size()); ++p) {
    if (p != v.viewer && v.seats[p].in_hand && !v.seats[p].folded) ++opponents;
  }
  const double equity = estimate_equity(v, opponents, samples_, rng);
  const double fair_share = 1.0 / (opponents + 1);

  if (equity >= fair_share + 0.4 * (1.0 - fair_share) && v.max_raise_to > 0) {
    if (const auto raise = holdem.raise_action(v.bet_level + v.pot + v.to_call)) return *raise;
  }
  if (v.to_call == 0) return kCheckCall;
  const double pot_odds = static_cast<double>(v.to_call) / (v.pot + v.to_call);
  return equity >= pot_odds + 0.05 ? kCheckCall : kFold;
}

}  // namespace rlcg::holdem
