#pragma once

// Scotland Yard: Mr. X moves hidden across London while detectives hunt him. Player
// 0 is Mr. X and players 1..N are the detectives. Rules as implemented are in
// src/game/scotland_yard/RULES.md.

#include <array>
#include <bitset>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "game/core/game.h"
#include "game/scotland_yard/board.h"

namespace rlcg::scotland_yard {

inline constexpr Player kMrX = 0;
inline constexpr int kMinDetectives = 1;
inline constexpr int kMaxDetectives = 5;

// A move on ticket t (taxi, bus, underground or black) to station s is
// t * kStationSlots + s. kDoubleMove spends a double-move ticket; Mr. X then moves twice.
constexpr Action move_action(Ticket ticket, int station) {
  return static_cast<int>(ticket) * kStationSlots + station;
}
inline constexpr Action kDoubleMove = kNumMoveTickets * kStationSlots;

struct Config {
  int num_detectives = 5;
  int max_moves = 22;                                // Mr. X's travel log length
  std::vector<int> reveal_moves{3, 8, 13, 18, 24};   // log entries where Mr. X surfaces
  std::array<int, kNumTickets> detective_tickets{10, 8, 4, 0, 0};
  // Mr. X's black tickets: -1 means one per detective, as in the rulebook.
  std::array<int, kNumTickets> mrx_tickets{4, 3, 3, -1, 2};
};

enum class Phase { kChooseStarts, kPlay, kGameOver };

// One entry of Mr. X's travel log: everyone sees the ticket; the station only on
// reveal moves.
struct LogEntry {
  Ticket ticket;
  std::optional<int> revealed;
  bool double_move = false;  // made as part of a double move
};

// A move as `viewer` saw it: Mr. X's station is 0 unless it was revealed or the
// viewer is Mr. X.
struct MoveRecord {
  Player player;
  Ticket ticket;
  int station;
};

// Everything one player can see.
struct View {
  Player viewer = 0;
  Player current = kChancePlayer;
  Phase phase = Phase::kChooseStarts;
  int moves_made = 0;  // entries in Mr. X's log
  int max_moves = 0;
  std::vector<int> positions;  // per player; Mr. X's is 0 unless the viewer is Mr. X
  int last_revealed = 0;       // Mr. X's last revealed station, 0 if never
  int moves_since_reveal = 0;
  std::vector<std::array<int, kNumTickets>> tickets;  // per player
  std::vector<LogEntry> log;
  std::bitset<kStationSlots> possible;  // stations Mr. X may be at, given public info
  bool double_move = false;  // Mr. X is in the middle of a double move
  std::vector<MoveRecord> history;
  // Next log entry (1-based) on which Mr. X surfaces, or 0 if none is left.
  int next_reveal = 0;
};

class ScotlandYardState;

class ScotlandYardGame final : public Game {
 public:
  explicit ScotlandYardGame(Config config = {});

  const Config& config() const { return config_; }
  bool is_reveal_move(int log_entry) const;
  // Starting tickets of player p, black tickets resolved.
  std::array<int, kNumTickets> starting_tickets(Player p) const;

  std::string name() const override { return "scotland_yard"; }
  int num_players() const override { return config_.num_detectives + 1; }
  int num_distinct_actions() const override { return kDoubleMove + 1; }
  int max_chance_outcomes() const override { return kStationSlots; }
  int observation_size() const override;
  // Mr. X gets +1 for a win and -1 for a loss; the detectives share the opposite.
  double min_return() const override { return -1.0; }
  double max_return() const override { return 1.0; }
  std::unique_ptr<State> new_initial_state() const override;

  // A game from chosen start stations: positions[0] is Mr. X's.
  std::unique_ptr<ScotlandYardState> new_state(std::vector<int> positions) const;

 private:
  Config config_;
};

class ScotlandYardState final : public State {
 public:
  explicit ScotlandYardState(std::shared_ptr<const ScotlandYardGame> game);

  Player current_player() const override;
  std::vector<Action> legal_actions() const override;
  std::vector<ChanceOutcome> chance_outcomes() const override;
  std::vector<double> returns() const override;
  std::string action_to_string(Player player, Action action) const override;
  std::string to_string() const override;
  std::string observation_string(Player player) const override;
  std::string information_state_string(Player player) const override;
  void write_observation_tensor(Player player, std::span<float> out) const override;
  std::unique_ptr<State> clone() const override;
  // For a detective, puts Mr. X on a random station he could be at (his earlier
  // path in history() is left as it was). For Mr. X, nothing is hidden: a copy.
  std::unique_ptr<State> resample_from_infostate(Player player, Rng& rng) const override;

  // What `viewer` can see. Agents should read the game through this.
  View view(Player viewer) const;

  // Omniscient accessors, for tests and logging.
  Phase phase() const { return phase_; }
  int position(Player p) const { return positions_.at(p); }
  const std::array<int, kNumTickets>& tickets(Player p) const { return tickets_.at(p); }
  int moves_made() const { return static_cast<int>(log_.size()); }
  const std::vector<LogEntry>& log() const { return log_; }
  const std::bitset<kStationSlots>& possible_locations() const { return possible_; }
  std::optional<Player> winner_side() const;  // kMrX, or 1 for the detectives

 protected:
  void do_apply_action(Action action) override;

 private:
  friend class ScotlandYardGame;

  const ScotlandYardGame& sy_game() const;
  int num_detectives() const { return static_cast<int>(positions_.size()) - 1; }
  bool occupied_by_detective(int station) const;
  // Legal moves (not kDoubleMove) of player p from where they stand.
  std::vector<Action> moves_of(Player p) const;
  void place(Player p, int station);
  void begin_mrx_turn();
  void apply_mrx_move(Ticket ticket, int station);
  void begin_detective_moves(Player after);
  void apply_detective_move(Ticket ticket, int station);
  void end(Player winner);
  std::string format_view(const View& v, bool with_history) const;

  Phase phase_ = Phase::kChooseStarts;
  Player current_ = kChancePlayer;
  std::vector<int> positions_;  // 0 until placed
  int placed_ = 0;
  std::vector<std::array<int, kNumTickets>> tickets_;
  std::vector<LogEntry> log_;
  std::vector<MoveRecord> moves_;  // every move, Mr. X's stations included
  std::bitset<kStationSlots> possible_;
  int last_revealed_ = 0;
  int moves_left_ = 0;  // Mr. X's moves left this turn: 1, or 2 in a double move
  bool in_double_ = false;
  std::optional<Player> winner_;
};

}  // namespace rlcg::scotland_yard
