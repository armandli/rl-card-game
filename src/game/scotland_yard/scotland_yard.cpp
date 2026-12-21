#include "game/scotland_yard/scotland_yard.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace rlcg::scotland_yard {
namespace {

constexpr float kTicketScale = 20.0f;  // ticket counts are divided by this

Ticket ticket_of(Action action) { return static_cast<Ticket>(action / kStationSlots); }
int station_of(Action action) { return action % kStationSlots; }

std::string player_name(Player p) { return p == kMrX ? "X" : std::format("D{}", p); }

}  // namespace

// ---------------------------------------------------------------------------
// ScotlandYardGame

ScotlandYardGame::ScotlandYardGame(Config config) : config_(std::move(config)) {
  const Config& c = config_;
  if (c.num_detectives < kMinDetectives || c.num_detectives > kMaxDetectives) {
    throw std::invalid_argument(std::format("scotland_yard: detectives must be {}..{}",
                                            kMinDetectives, kMaxDetectives));
  }
  if (c.max_moves < 1) throw std::invalid_argument("scotland_yard: max_moves < 1");
  if (std::ranges::any_of(c.detective_tickets, [](int t) { return t < 0; }) ||
      c.detective_tickets[static_cast<int>(Ticket::kBlack)] != 0 ||
      c.detective_tickets[static_cast<int>(Ticket::kDouble)] != 0) {
    throw std::invalid_argument("scotland_yard: detectives hold only taxi, bus and underground tickets");
  }
  if (std::ranges::any_of(c.mrx_tickets, [](int t) { return t < -1; })) {
    throw std::invalid_argument("scotland_yard: negative ticket count");
  }
}

bool ScotlandYardGame::is_reveal_move(int log_entry) const {
  return std::ranges::find(config_.reveal_moves, log_entry) != config_.reveal_moves.end();
}

std::array<int, kNumTickets> ScotlandYardGame::starting_tickets(Player p) const {
  if (p != kMrX) return config_.detective_tickets;
  auto tickets = config_.mrx_tickets;
  for (int& t : tickets) {
    if (t < 0) t = config_.num_detectives;
  }
  return tickets;
}

int ScotlandYardGame::observation_size() const {
  const int players = num_players();
  return 2 * players           // viewer, player to move
         + 3                   // log progress, moves to next reveal, double move
         + kStationSlots       // Mr. X's station (for Mr. X only)
         + kStationSlots + 1   // last revealed station, moves since
         + kStationSlots       // where Mr. X may be
         + kStationSlots * config_.num_detectives  // detective stations
         + kNumTickets * players                   // tickets
         + (kNumMoveTickets + 1) * config_.max_moves;  // log: ticket, revealed
}

std::unique_ptr<State> ScotlandYardGame::new_initial_state() const {
  return std::make_unique<ScotlandYardState>(
      std::static_pointer_cast<const ScotlandYardGame>(shared_from_this()));
}

std::unique_ptr<ScotlandYardState> ScotlandYardGame::new_state(std::vector<int> positions) const {
  if (static_cast<int>(positions.size()) != num_players()) {
    throw std::invalid_argument("scotland_yard: need one start station per player");
  }
  auto sorted = positions;
  std::ranges::sort(sorted);
  if (sorted.front() < 1 || sorted.back() > kNumStations ||
      std::ranges::adjacent_find(sorted) != sorted.end()) {
    throw std::invalid_argument("scotland_yard: start stations must be distinct stations");
  }
  auto state = std::make_unique<ScotlandYardState>(
      std::static_pointer_cast<const ScotlandYardGame>(shared_from_this()));
  for (Player p = 0; p < num_players(); ++p) state->place(p, positions[p]);
  return state;
}

// ---------------------------------------------------------------------------
// ScotlandYardState: setup and queries

ScotlandYardState::ScotlandYardState(std::shared_ptr<const ScotlandYardGame> game)
    : State(game), positions_(game->num_players(), 0) {
  for (Player p = 0; p < game->num_players(); ++p) tickets_.push_back(game->starting_tickets(p));
}

const ScotlandYardGame& ScotlandYardState::sy_game() const {
  return static_cast<const ScotlandYardGame&>(game());
}

Player ScotlandYardState::current_player() const {
  switch (phase_) {
    case Phase::kChooseStarts: return kChancePlayer;
    case Phase::kGameOver: return kTerminalPlayer;
    case Phase::kPlay: return current_;
  }
  return kTerminalPlayer;
}

std::optional<Player> ScotlandYardState::winner_side() const { return winner_; }

bool ScotlandYardState::occupied_by_detective(int station) const {
  for (Player d = 1; d < static_cast<int>(positions_.size()); ++d) {
    if (positions_[d] == station) return true;
  }
  return false;
}

std::vector<Action> ScotlandYardState::moves_of(Player p) const {
  const Board& board = Board::standard();
  std::vector<Action> moves;
  for (int t = 0; t < kNumMoveTickets; ++t) {
    const auto ticket = static_cast<Ticket>(t);
    if (tickets_[p][t] == 0) continue;
    for (int to : board.destinations(positions_[p], ticket)) {
      // Nobody moves onto a detective; a detective moving onto Mr. X catches him.
      if (!occupied_by_detective(to)) moves.push_back(move_action(ticket, to));
    }
  }
  return moves;  // ascending: tickets outer, stations inner
}

std::vector<Action> ScotlandYardState::legal_actions() const {
  if (phase_ != Phase::kPlay) return {};
  std::vector<Action> actions = moves_of(current_);
  const bool can_double = current_ == kMrX && moves_left_ == 1 &&
                          tickets_[kMrX][static_cast<int>(Ticket::kDouble)] > 0 &&
                          moves_made() + 2 <= sy_game().config().max_moves;
  if (can_double) actions.push_back(kDoubleMove);
  return actions;
}

std::vector<ChanceOutcome> ScotlandYardState::chance_outcomes() const {
  std::vector<ChanceOutcome> outcomes;
  if (phase_ != Phase::kChooseStarts) return outcomes;
  std::vector<int> free;
  for (int card : kStartCards) {
    if (std::ranges::find(positions_, card) == positions_.end()) free.push_back(card);
  }
  for (int card : free) outcomes.push_back({card, 1.0 / static_cast<double>(free.size())});
  return outcomes;
}

std::vector<double> ScotlandYardState::returns() const {
  std::vector<double> out(positions_.size(), 0.0);
  if (!winner_) return out;
  const double sign = *winner_ == kMrX ? 1.0 : -1.0;
  out[kMrX] = sign;
  for (Player d = 1; d < static_cast<int>(out.size()); ++d) out[d] = -sign / num_detectives();
  return out;
}

// ---------------------------------------------------------------------------
// ScotlandYardState: rules

void ScotlandYardState::do_apply_action(Action action) {
  if (phase_ == Phase::kChooseStarts) {
    place(placed_, action);
    return;
  }
  if (action == kDoubleMove) {
    --tickets_[kMrX][static_cast<int>(Ticket::kDouble)];
    moves_left_ = 2;
    in_double_ = true;
    moves_.push_back({kMrX, Ticket::kDouble, 0});
    return;
  }
  if (current_ == kMrX) {
    apply_mrx_move(ticket_of(action), station_of(action));
  } else {
    apply_detective_move(ticket_of(action), station_of(action));
  }
}

void ScotlandYardState::place(Player p, int station) {
  positions_[p] = station;
  ++placed_;
  if (placed_ < static_cast<int>(positions_.size())) return;
  // Detectives know Mr. X drew one of the start cards they did not.
  const bool card = std::ranges::find(kStartCards, positions_[kMrX]) != kStartCards.end();
  for (int s = 1; s <= kNumStations; ++s) {
    const bool candidate = !card || std::ranges::find(kStartCards, s) != kStartCards.end();
    possible_[s] = candidate && !occupied_by_detective(s);
  }
  phase_ = Phase::kPlay;
  begin_mrx_turn();
}

void ScotlandYardState::begin_mrx_turn() {
  current_ = kMrX;
  moves_left_ = 1;
  if (moves_of(kMrX).empty()) end(1);  // cornered: the detectives win
}

void ScotlandYardState::apply_mrx_move(Ticket ticket, int station) {
  const Board& board = Board::standard();
  --tickets_[kMrX][static_cast<int>(ticket)];
  positions_[kMrX] = station;
  const int entry = moves_made() + 1;
  const bool reveal = sy_game().is_reveal_move(entry);
  log_.push_back({ticket, reveal ? std::optional(station) : std::nullopt, in_double_});
  moves_.push_back({kMrX, ticket, station});

  // What the detectives can deduce: the ticket's reach from every possible station.
  if (reveal) {
    possible_.reset();
    possible_[station] = true;
    last_revealed_ = station;
  } else {
    std::bitset<kStationSlots> next;
    for (int s = 1; s <= kNumStations; ++s) {
      if (!possible_[s]) continue;
      for (int to : board.destinations(s, ticket)) next[to] = true;
    }
    for (Player d = 1; d < static_cast<int>(positions_.size()); ++d) next[positions_[d]] = false;
    possible_ = next;
  }

  if (--moves_left_ > 0 && !moves_of(kMrX).empty()) return;  // second half of a double move
  moves_left_ = 0;
  in_double_ = false;
  begin_detective_moves(kMrX);
}

void ScotlandYardState::begin_detective_moves(Player after) {
  // Detectives move in seat order; one with no legal move sits out.
  for (Player d = after + 1; d < static_cast<int>(positions_.size()); ++d) {
    if (!moves_of(d).empty()) {
      current_ = d;
      return;
    }
  }
  if (after == kMrX) {
    end(kMrX);  // no detective can move at all
  } else if (moves_made() >= sy_game().config().max_moves) {
    end(kMrX);  // the log is full and Mr. X is still free
  } else {
    begin_mrx_turn();
  }
}

void ScotlandYardState::apply_detective_move(Ticket ticket, int station) {
  const int t = static_cast<int>(ticket);
  --tickets_[current_][t];
  ++tickets_[kMrX][t];  // used tickets go to Mr. X
  positions_[current_] = station;
  moves_.push_back({current_, ticket, station});
  if (station == positions_[kMrX]) {
    end(1);
    return;
  }
  possible_[station] = false;
  begin_detective_moves(current_);
}

void ScotlandYardState::end(Player winner) {
  winner_ = winner;
  phase_ = Phase::kGameOver;
  current_ = kTerminalPlayer;
}

// ---------------------------------------------------------------------------
// ScotlandYardState: what players see

View ScotlandYardState::view(Player viewer) const {
  if (viewer < 0 || viewer >= static_cast<int>(positions_.size())) {
    throw std::out_of_range(std::format("scotland_yard: no player {}", viewer));
  }
  const ScotlandYardGame& game = sy_game();
  const bool is_mrx = viewer == kMrX;
  View v;
  v.viewer = viewer;
  v.current = current_player();
  v.phase = phase_;
  v.moves_made = moves_made();
  v.max_moves = game.config().max_moves;
  v.positions = positions_;
  // At the end of the game everything is shown.
  if (!is_mrx && phase_ != Phase::kGameOver) v.positions[kMrX] = 0;
  v.last_revealed = last_revealed_;
  for (int i = moves_made(); i > 0 && !log_[i - 1].revealed; --i) ++v.moves_since_reveal;
  v.tickets = tickets_;
  v.log = log_;
  v.possible = possible_;
  v.double_move = current_ == kMrX && moves_left_ == 2;
  // Mr. X's moves line up with his log entries; others see only revealed stations.
  int entry = 0;
  for (MoveRecord m : moves_) {
    if (m.player == kMrX && m.ticket != Ticket::kDouble) {
      if (!is_mrx && phase_ != Phase::kGameOver) m.station = log_[entry].revealed.value_or(0);
      ++entry;
    }
    v.history.push_back(m);
  }
  for (int e = moves_made() + 1; e <= v.max_moves; ++e) {
    if (game.is_reveal_move(e)) {
      v.next_reveal = e;
      break;
    }
  }
  return v;
}

std::string ScotlandYardState::format_view(const View& v, bool with_history) const {
  std::string out = std::format("{} | move {}/{} | next reveal {}", player_name(v.viewer), v.moves_made,
                                v.max_moves, v.next_reveal > 0 ? std::to_string(v.next_reveal) : "-");
  if (v.last_revealed > 0) {
    out += std::format(" | X last seen at {} ({} moves ago)", v.last_revealed, v.moves_since_reveal);
  }
  out += '\n';
  for (Player p = 0; p < static_cast<int>(v.positions.size()); ++p) {
    const auto& t = v.tickets[p];
    out += std::format("{}{}: at {} | taxi {} bus {} underground {}", p == v.current ? '>' : ' ',
                       player_name(p), v.positions[p] > 0 ? std::to_string(v.positions[p]) : "?",
                       t[0], t[1], t[2]);
    if (p == kMrX) out += std::format(" black {} double {}", t[3], t[4]);
    out += '\n';
  }
  out += "log:";
  for (std::size_t i = 0; i < v.log.size(); ++i) {
    out += std::format(" {}:{}", i + 1, ticket_name(v.log[i].ticket));
    if (v.log[i].revealed) out += std::format("@{}", *v.log[i].revealed);
  }
  if (v.double_move) out += " (double move)";
  out += std::format("\nX may be at {} stations", v.possible.count());
  if (v.possible.count() <= 12) {
    out += ':';
    for (int s = 1; s <= kNumStations; ++s) {
      if (v.possible[s]) out += std::format(" {}", s);
    }
  }
  if (with_history) {
    out += "\nmoves:";
    for (const MoveRecord& m : v.history) {
      out += std::format(" {} {}{};", player_name(m.player), ticket_name(m.ticket),
                         m.station > 0 ? std::format(" {}", m.station) : "");
    }
  }
  return out;
}

std::string ScotlandYardState::observation_string(Player player) const {
  return format_view(view(player), false);
}

std::string ScotlandYardState::information_state_string(Player player) const {
  return format_view(view(player), true);
}

void ScotlandYardState::write_observation_tensor(Player player, std::span<float> out) const {
  const ScotlandYardGame& game = sy_game();
  if (static_cast<int>(out.size()) != game.observation_size()) {
    throw std::invalid_argument(std::format("scotland_yard: observation needs {} floats, got {}",
                                            game.observation_size(), out.size()));
  }
  const View v = view(player);
  const int players = static_cast<int>(v.positions.size());
  const auto max_moves = static_cast<float>(v.max_moves);
  std::ranges::fill(out, 0.0f);
  int i = 0;

  out[i + v.viewer] = 1.0f;
  i += players;
  if (v.current >= 0) out[i + v.current] = 1.0f;
  i += players;
  out[i++] = static_cast<float>(v.moves_made) / max_moves;
  out[i++] = v.next_reveal > 0 ? static_cast<float>(v.next_reveal - v.moves_made) / max_moves : 0.0f;
  out[i++] = v.double_move ? 1.0f : 0.0f;
  if (v.positions[kMrX] > 0) out[i + v.positions[kMrX]] = 1.0f;
  i += kStationSlots;
  if (v.last_revealed > 0) out[i + v.last_revealed] = 1.0f;
  i += kStationSlots;
  out[i++] = static_cast<float>(v.moves_since_reveal) / max_moves;
  for (int s = 1; s <= kNumStations; ++s) out[i + s] = v.possible[s] ? 1.0f : 0.0f;
  i += kStationSlots;
  for (Player d = 1; d < players; ++d) {
    if (v.positions[d] > 0) out[i + v.positions[d]] = 1.0f;
    i += kStationSlots;
  }
  for (Player p = 0; p < players; ++p) {
    for (int t = 0; t < kNumTickets; ++t) out[i++] = static_cast<float>(v.tickets[p][t]) / kTicketScale;
  }
  for (const LogEntry& e : v.log) {
    out[i + static_cast<int>(e.ticket)] = 1.0f;
    out[i + kNumMoveTickets] = e.revealed ? 1.0f : 0.0f;
    i += kNumMoveTickets + 1;
  }
}

std::string ScotlandYardState::action_to_string(Player player, Action action) const {
  if (player == kChancePlayer) return std::format("{} starts at {}", player_name(placed_), action);
  if (action == kDoubleMove) return "double move";
  return std::format("{} to {}", ticket_name(ticket_of(action)), station_of(action));
}

std::string ScotlandYardState::to_string() const {
  View v = view(kMrX);
  return format_view(v, true);
}

std::unique_ptr<State> ScotlandYardState::clone() const {
  return std::make_unique<ScotlandYardState>(*this);
}

std::unique_ptr<State> ScotlandYardState::resample_from_infostate(Player player, Rng& rng) const {
  if (player < 0 || player >= static_cast<int>(positions_.size())) {
    throw std::out_of_range(std::format("scotland_yard: no player {}", player));
  }
  auto copy = std::make_unique<ScotlandYardState>(*this);
  if (player == kMrX || phase_ != Phase::kPlay) return copy;
  std::vector<int> candidates;
  for (int s = 1; s <= kNumStations; ++s) {
    if (possible_[s]) candidates.push_back(s);
  }
  copy->positions_[kMrX] = candidates[rng.uniform_int(0, static_cast<int>(candidates.size()) - 1)];
  return copy;
}

}  // namespace rlcg::scotland_yard
