#include "game/scotland_yard/agents.h"

#include <algorithm>
#include <climits>
#include <stdexcept>
#include <vector>

#include "game/scotland_yard/scotland_yard.h"

namespace rlcg::scotland_yard {
namespace {

const ScotlandYardState& as_scotland_yard(const State& state) {
  const auto* sy = dynamic_cast<const ScotlandYardState*>(&state);
  if (sy == nullptr) throw std::invalid_argument("this agent plays only scotland_yard");
  return *sy;
}

Ticket ticket_of(Action action) { return static_cast<Ticket>(action / kStationSlots); }
int station_of(Action action) { return action % kStationSlots; }

int nearest_detective(const View& v, int station) {
  const Board& board = Board::standard();
  int nearest = INT_MAX;
  for (Player d = 1; d < static_cast<int>(v.positions.size()); ++d) {
    nearest = std::min(nearest, board.distance(v.positions[d], station));
  }
  return nearest;
}

}  // namespace

Action EvasiveMrX::select_action(const State& state, Rng& rng) {
  const ScotlandYardState& sy = as_scotland_yard(state);
  const View v = sy.view(kMrX);
  const std::vector<Action> legal = state.legal_actions();
  const bool can_double = std::ranges::binary_search(legal, kDoubleMove);
  if (can_double && nearest_detective(v, v.positions[kMrX]) <= 1) return kDoubleMove;

  // Black tickets hide the transport, which matters most right after surfacing:
  // use them then, and keep them otherwise.
  const bool just_seen = !v.log.empty() && v.log.back().revealed.has_value();
  Action best = legal.front();
  int best_score = INT_MIN;
  for (Action a : legal) {
    if (a == kDoubleMove) continue;
    const Ticket ticket = ticket_of(a);
    const bool black = ticket == Ticket::kBlack;
    if (black && !just_seen) continue;
    // Distance first; then a black ticket after surfacing, or else the commonest
    // ticket (taxi before bus before underground); a little noise breaks ties.
    const int preference = just_seen ? (black ? 50 : 0) : -10 * static_cast<int>(ticket);
    const int score = nearest_detective(v, station_of(a)) * 100 + preference + rng.uniform_int(0, 5);
    if (score > best_score) {
      best = a;
      best_score = score;
    }
  }
  return best;
}

Action GreedyDetective::select_action(const State& state, Rng& rng) {
  const ScotlandYardState& sy = as_scotland_yard(state);
  const View v = sy.view(state.current_player());
  const Board& board = Board::standard();
  std::vector<int> targets;
  for (int s = 1; s <= kNumStations; ++s) {
    if (v.possible[s]) targets.push_back(s);
  }

  Action best = -1;
  double best_score = 0.0;
  for (Action a : state.legal_actions()) {
    const int to = station_of(a);
    double total = 0.0;
    for (int t : targets) total += board.distance(to, t);
    const double average = targets.empty() ? 0.0 : total / static_cast<double>(targets.size());
    // Prefer common tickets on ties: taxi, then bus, then underground.
    const double score = average + 0.01 * static_cast<int>(ticket_of(a)) + 0.001 * rng.uniform();
    if (best < 0 || score < best_score) {
      best = a;
      best_score = score;
    }
  }
  if (best < 0) throw std::logic_error("GreedyDetective: no legal move");
  return best;
}

}  // namespace rlcg::scotland_yard
