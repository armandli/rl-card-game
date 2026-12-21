#pragma once

// Liar's dice, the "single hand" game on Wikipedia (the Perudo family): every player
// hides a hand of dice and players take turns raising a bid on how many dice in all
// hands show a face, until someone calls the last bid a lie. Rules as implemented are
// in src/game/liars_dice/RULES.md.

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "game/core/game.h"

namespace rlcg::liars_dice {

inline constexpr int kMinPlayers = 2;
inline constexpr int kMaxPlayers = 10;
inline constexpr int kMaxDicePerPlayer = 10;
inline constexpr int kMinFaces = 2;
inline constexpr int kMaxFaces = 10;

// Which bids may follow a bid of quantity q on face f (Wikipedia lists all three).
enum class BidRule {
  kQuantityOrFace,        // more dice of any face, or as many dice of a higher face
  kSameFaceOrHigherFace,  // more dice of the same face, or any number of a higher face
  kStrict,                // more dice of the same face, or as many dice of a higher face
};

struct Config {
  int num_players = 2;
  int dice_per_player = 5;
  int faces = 6;
  bool wild_ones = true;  // ones also count toward a bid on any other face
  BidRule bid_rule = BidRule::kQuantityOrFace;
  int max_rounds = 0;  // 0: play until one player has dice; 1: one round per episode
};

struct Bid {
  int quantity = 0;
  int face = 0;  // 1..faces
  friend bool operator==(const Bid&, const Bid&) = default;
};
std::string to_string(const Bid& bid);

// Whether `next` may follow `previous` under `rule`.
bool is_raise(BidRule rule, const Bid& previous, const Bid& next);

enum class Phase {
  kChooseStarter,  // chance: who bids first in the first round
  kRoll,           // chance: every die, one at a time
  kBid,
  kGameOver,
};
std::string_view phase_name(Phase phase);

struct BidEvent {
  Player player;
  Bid bid;
};

// How a round ended. All of it is public: every hand is shown at a challenge.
struct RoundResult {
  int round = 0;
  Player bidder = 0;
  Player challenger = 0;
  Bid bid;
  int count = 0;  // dice that matched the bid
  Player loser = 0;
  std::vector<std::vector<int>> dice;  // per seat
};
std::string to_string(const RoundResult& result);

// Everything one player can see.
struct View {
  Player viewer = 0;
  Phase phase = Phase::kChooseStarter;
  Player current = kChancePlayer;
  Player starter = -1;
  int round = 0;
  std::vector<int> dice_counts;  // per seat; 0 once out
  int total_dice = 0;            // dice in play
  std::vector<int> dice;         // the viewer's dice, lowest first
  std::vector<BidEvent> bids;    // this round, oldest first
  std::optional<RoundResult> last_round;

  // Number of the viewer's dice that count toward `bid`.
  int own_matches(const Bid& bid, bool wild_ones) const;
};

class LiarsDiceState;

class LiarsDiceGame final : public Game {
 public:
  explicit LiarsDiceGame(Config config = {});

  const Config& config() const { return config_; }
  int max_dice() const { return config_.num_players * config_.dice_per_player; }

  // Player actions: a bid of quantity q (1..max_dice) on face f (1..faces) is
  // (q - 1) * faces + (f - 1); the last id calls "liar". Chance outcomes are a face
  // minus 1 when rolling, and a seat when choosing the first bidder.
  Action bid_action(const Bid& bid) const;
  Bid bid_of(Action action) const;
  Action liar_action() const { return max_dice() * config_.faces; }

  std::string name() const override { return "liars_dice"; }
  int num_players() const override { return config_.num_players; }
  int num_distinct_actions() const override { return liar_action() + 1; }
  int max_chance_outcomes() const override;
  int observation_size() const override;
  // The winners share 1 and every player pays 1 / num_players.
  double min_return() const override;
  double max_return() const override;
  std::unique_ptr<State> new_initial_state() const override;

  // A game from given dice counts (0: out), with `starter` bidding first (random if
  // not given). Counts may not exceed dice_per_player.
  std::unique_ptr<LiarsDiceState> new_state(std::vector<int> dice_counts,
                                            std::optional<Player> starter = std::nullopt) const;

 private:
  Config config_;
};

class LiarsDiceState final : public State {
 public:
  LiarsDiceState(std::shared_ptr<const LiarsDiceGame> game, std::vector<int> dice_counts,
                 std::optional<Player> starter);

  Player current_player() const override;
  std::vector<Action> legal_actions() const override;
  std::vector<ChanceOutcome> chance_outcomes() const override;
  // Zero until the game ends; then the players with the most dice left share 1 and
  // everyone pays 1 / num_players.
  std::vector<double> returns() const override;
  std::string action_to_string(Player player, Action action) const override;
  std::string to_string() const override;
  std::string observation_string(Player player) const override;
  std::string information_state_string(Player player) const override;
  void write_observation_tensor(Player player, std::span<float> out) const override;
  std::unique_ptr<State> clone() const override;
  std::unique_ptr<State> resample_from_infostate(Player player, Rng& rng) const override;

  // What `viewer` can see. Agents should read the game through this.
  View view(Player viewer) const;

  // Omniscient accessors, for tests and logging.
  Phase phase() const { return phase_; }
  int round() const { return round_; }
  const std::vector<int>& dice(Player p) const { return dice_.at(p); }
  int dice_count(Player p) const { return dice_counts_.at(p); }
  const std::optional<RoundResult>& last_round() const { return last_result_; }

 protected:
  void do_apply_action(Action action) override;

 private:
  const LiarsDiceGame& ld_game() const;
  int total_dice() const;
  // Dice of all players that count toward `bid`.
  int count_matches(const Bid& bid) const;
  void start_round();
  void challenge();
  std::string format_view(const View& v, bool with_history) const;

  Config config_;
  std::vector<int> dice_counts_;
  std::vector<std::vector<int>> dice_;  // per seat, sorted once rolled
  Phase phase_ = Phase::kChooseStarter;
  int round_ = 0;
  int rounds_played_ = 0;
  Player starter_ = -1;
  Player current_ = -1;
  std::vector<Player> roll_order_;  // the seat of each die rolled this round
  int rolled_ = 0;
  std::vector<BidEvent> bids_;
  std::optional<RoundResult> last_result_;
};

}  // namespace rlcg::liars_dice
