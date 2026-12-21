#pragma once

// Interface shared by every game in the repo, built for imperfect-information games
// with chance events (cards, dice). Modelled on OpenSpiel:
//  - A Game describes the rules and sizes; a State is one position in a play-through.
//  - Chance events are explicit chance nodes, so search and CFR-style algorithms can
//    enumerate them and simulators can sample them.
//  - A player only learns what observation_string, information_state_string and
//    observation_tensor give them. to_string() and game-specific accessors are
//    omniscient: use them for logging and tests, never as agent input.
//  - resample_from_infostate deals a full state consistent with what one player
//    knows, for determinized search (IS-MCTS, PIMC).

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "util/random.h"

namespace rlcg {

using Action = int;
using Player = int;

inline constexpr Player kChancePlayer = -1;
inline constexpr Player kTerminalPlayer = -2;

struct ChanceOutcome {
  Action action;
  double probability;
};

class State;

// The rules of one game variant and the sizes learners need. Always create games
// with std::make_shared: new_initial_state uses shared_from_this().
class Game : public std::enable_shared_from_this<Game> {
 public:
  virtual ~Game() = default;

  virtual std::string name() const = 0;
  virtual int num_players() const = 0;
  // Player actions are ids in [0, num_distinct_actions()).
  virtual int num_distinct_actions() const = 0;
  // Chance actions are ids in [0, max_chance_outcomes()), a separate id space.
  virtual int max_chance_outcomes() const = 0;
  // Length of State::observation_tensor(), the same for every state and player.
  virtual int observation_size() const = 0;
  // Bounds of State::returns(), for normalizing value targets.
  virtual double min_return() const = 0;
  virtual double max_return() const = 0;

  virtual std::unique_ptr<State> new_initial_state() const = 0;
};

class State {
 public:
  struct Move {
    Player player;  // kChancePlayer for chance outcomes
    Action action;
  };

  explicit State(std::shared_ptr<const Game> game) : game_(std::move(game)) {}
  virtual ~State() = default;

  const Game& game() const { return *game_; }
  const std::shared_ptr<const Game>& game_ptr() const { return game_; }

  // A seat in [0, num_players), kChancePlayer or kTerminalPlayer.
  virtual Player current_player() const = 0;
  bool is_terminal() const { return current_player() == kTerminalPlayer; }
  bool is_chance_node() const { return current_player() == kChancePlayer; }

  // Legal actions of current_player(), ascending; empty at chance and terminal nodes.
  virtual std::vector<Action> legal_actions() const = 0;
  // 1 for each legal action, sized num_distinct_actions().
  std::vector<std::uint8_t> legal_actions_mask() const;
  // Outcomes with nonzero probability at a chance node; empty elsewhere.
  virtual std::vector<ChanceOutcome> chance_outcomes() const = 0;

  // Applies a player action or chance outcome. Throws std::invalid_argument if it
  // is not legal here, and std::logic_error at a terminal state.
  void apply_action(Action action);

  // Total reward of each player so far; the final result once is_terminal().
  virtual std::vector<double> returns() const = 0;

  // Describes an action at this state. Chance outcomes may name hidden cards: do
  // not show them to players.
  virtual std::string action_to_string(Player player, Action action) const = 0;
  // Full state, including hidden information.
  virtual std::string to_string() const = 0;

  // What `player` sees now.
  virtual std::string observation_string(Player player) const = 0;
  // What `player` sees now plus what they saw earlier in the current deal: two
  // states with the same string are indistinguishable to that player.
  virtual std::string information_state_string(Player player) const = 0;
  // observation_string as a fixed-size feature vector for neural networks.
  std::vector<float> observation_tensor(Player player) const;
  virtual void write_observation_tensor(Player player, std::span<float> out) const = 0;

  virtual std::unique_ptr<State> clone() const = 0;

  // A copy of this state with everything `player` cannot see redrawn at random,
  // consistent with what they can see. history() of the copy is left unchanged, so
  // it no longer replays to the copy.
  virtual std::unique_ptr<State> resample_from_infostate(Player player, Rng& rng) const = 0;

  // Every move applied so far, chance outcomes included.
  const std::vector<Move>& history() const { return history_; }

 protected:
  State(const State&) = default;
  State& operator=(const State&) = default;

  // Called by apply_action after it has checked the action.
  virtual void do_apply_action(Action action) = 0;

 private:
  std::shared_ptr<const Game> game_;
  std::vector<Move> history_;
};

}  // namespace rlcg
