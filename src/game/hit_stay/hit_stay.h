#pragma once

// Hit,Stay: a poker-like card game where the hand closest to a rolled limit wins.
// Rules as implemented are in src/game/hit_stay/RULES.md.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "game/core/game.h"

namespace rlcg::hit_stay {

// A card is its point value. The 35-card deck holds 8 kinds; kind k is worth
// kKindValue[k] and has kKindCopies[k] copies.
inline constexpr int kNumKinds = 8;
inline constexpr std::array<int, kNumKinds> kKindValue{7, 6, 5, 4, 3, 2, 1, -1};
inline constexpr std::array<int, kNumKinds> kKindCopies{1, 2, 3, 4, 5, 6, 7, 7};
inline constexpr int kDeckSize = 35;
inline constexpr int kHoleCards = 3;
inline constexpr int kDieSides = 8;
inline constexpr int kMinLimit = 5;  // the die gives 5..12
inline constexpr int kMaxLimit = kMinLimit + kDieSides - 1;
inline constexpr int kMinPlayers = 2;
inline constexpr int kMaxPlayers = 10;  // 30 hole cards leave 5 to draw
inline constexpr int kMinStartingChips = 30;

// Player action ids. Betting or raising k chips beyond the call is kBet + k - 1.
inline constexpr Action kReveal = 0;  // kReveal + i shows hole card i (0, 1 or 2)
inline constexpr Action kFold = 3;
inline constexpr Action kCall = 4;  // a check when there is nothing to call
inline constexpr Action kHit = 5;
inline constexpr Action kStay = 6;
inline constexpr Action kBet = 7;

// Chance outcomes: a card is dealt as its kind (0..7), the limit die as
// limit - kMinLimit (0..7), and a starting player as their seat.

// Kind index of a card value. Throws std::invalid_argument for a value not in the deck.
int kind_of(int card);
// Ante for hand `hand` (1-based) before the smallest stack caps it:
// 1 1 2 2 ... 8 8, then 13 13 18 18 ... from hand 17.
int scheduled_ante(int hand);

struct Config {
  int num_players = 2;
  int starting_chips = kMinStartingChips;
  int max_hands = 0;  // 0: play until one player holds every chip
};

enum class Phase {
  kChooseStarter,  // chance: who acts first in the first hand
  kDeal,           // chance: hole cards, one at a time
  kRollLimit,      // chance: the limit die
  kReveal,         // each player picks a hole card to show
  kBet1,           // betting before drawing
  kDraw,           // each player in turn hits or stays
  kDrawCard,       // chance: the card a hit draws
  kBet2,           // betting after drawing
  kTieBreak,       // chance: which tied winner starts the next hand
  kGameOver,
};
inline constexpr int kNumPhases = 10;
std::string_view phase_name(Phase phase);

// Something every player saw happen in the current hand.
struct Event {
  enum class Type { kAnte, kLimit, kShow, kCheck, kCall, kBet, kRaise, kFold, kHit, kStay };
  Type type;
  Player player;  // kChancePlayer for kAnte and kLimit
  int value = 0;  // ante, limit, card, or chips put in beyond the call
  int total = 0;  // bet level after kBet or kRaise
};
std::string to_string(const Event& event);

// How a hand ended. All of it is public.
struct HandResult {
  int hand = 0;
  int limit = 0;
  int pot = 0;
  bool showdown = false;  // false when everyone else folded
  std::vector<Player> winners;
  std::vector<int> chip_change;          // per seat, net for the hand
  std::vector<std::vector<int>> cards;   // per seat at showdown: hole then face-up cards
  std::vector<std::optional<int>> sums;  // per seat at showdown
};
std::string to_string(const HandResult& result);

struct SeatView {
  int chips = 0;      // behind, not counting the pot
  int committed = 0;  // put in the pot this hand
  bool alive = false;    // still in the game
  bool in_hand = false;  // dealt into this hand
  bool folded = false;
  bool stayed = false;
  int hidden_count = 0;       // cards still face down
  std::vector<int> face_up;   // the shown hole card, then hits
};

// Everything one player can see. Observations are built only from this, so they
// cannot leak hidden cards.
struct View {
  Player viewer = 0;
  Phase phase = Phase::kChooseStarter;
  Player current = kChancePlayer;  // current_player() of the state
  Player starter = -1;             // -1 before the first hand
  int hand = 0;
  int ante = 0;
  int cap = 0;    // most one player may put in this hand: the smallest stack
  int limit = 0;  // 0 before the die is rolled
  int pot = 0;
  int bet_level = 0;  // highest commitment this hand
  int to_call = 0;    // what the viewer must add to match bet_level
  int next_ante = 0;  // scheduled ante of the next hand
  std::vector<int> hole;              // the viewer's face-down cards
  std::optional<int> pending_reveal;  // the viewer's reveal choice, until all have chosen
  std::vector<SeatView> seats;
  std::array<int, kNumKinds> unseen{};  // copies of each kind the viewer cannot see
  std::vector<Event> events;            // this hand's public events

  // Sum of the viewer's cards, face up and face down.
  int own_sum() const;
  // Largest k for a bet or raise of k chips beyond the call.
  int max_raise() const { return cap - bet_level; }
};

class HitStayState;

class HitStayGame final : public Game {
 public:
  explicit HitStayGame(Config config = {});

  const Config& config() const { return config_; }
  int total_chips() const { return config_.num_players * config_.starting_chips; }
  // Bet actions cover k = 1..max_bet(), enough for any stack.
  int max_bet() const { return total_chips() / 2; }

  std::string name() const override { return "hit_stay"; }
  int num_players() const override { return config_.num_players; }
  int num_distinct_actions() const override { return kBet + max_bet(); }
  int max_chance_outcomes() const override;
  int observation_size() const override;
  double min_return() const override;
  double max_return() const override;
  std::unique_ptr<State> new_initial_state() const override;

  // A game starting from given stacks (seats with 0 chips are out), at hand
  // `first_hand` of the ante schedule, and with `starter` acting first (chosen at
  // random if not given). Stacks must sum to at most total_chips(). For tests,
  // curricula and endgame training.
  std::unique_ptr<HitStayState> new_state(std::vector<int> chips, int first_hand = 1,
                                          std::optional<Player> starter = std::nullopt) const;

 private:
  Config config_;
};

class HitStayState final : public State {
 public:
  HitStayState(std::shared_ptr<const HitStayGame> game, std::vector<int> chips, int first_hand,
               std::optional<Player> starter);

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
  std::unique_ptr<State> resample_from_infostate(Player player, Rng& rng) const override;

  // What `viewer` can see. Agents should read the game through this.
  View view(Player viewer) const;

  // Omniscient accessors, for tests and logging.
  Phase phase() const { return phase_; }
  int hand() const { return hand_; }
  int ante() const { return ante_; }
  int cap() const { return cap_; }
  int limit() const { return limit_; }
  int pot() const;
  int chips(Player p) const { return seats_.at(p).chips; }
  int committed(Player p) const { return seats_.at(p).committed; }
  const std::vector<int>& hole_cards(Player p) const { return seats_.at(p).hole; }
  const std::vector<int>& face_up_cards(Player p) const { return seats_.at(p).up; }
  const std::array<int, kNumKinds>& deck() const { return deck_; }
  const std::optional<HandResult>& last_hand_result() const { return last_result_; }

 protected:
  void do_apply_action(Action action) override;

 private:
  struct Seat {
    int chips = 0;
    int committed = 0;
    bool alive = false;
    bool in_hand = false;
    bool folded = false;
    bool stayed = false;
    std::vector<int> hole;  // face down, highest first
    std::vector<int> up;    // face up, in the order shown
    int pending_reveal = -1;
  };

  bool contending(Player p) const { return seats_[p].in_hand && !seats_[p].folded; }
  int num_contending() const;
  // Next seat after `from` in this hand's order that satisfies `pred`; -1 if none.
  // With wrap, the search continues past the end of the order.
  template <typename Pred>
  Player next_in_order(Player from, bool wrap, Pred pred) const;

  void take_card(int kind);
  void start_hand();
  void deal_hole(int kind);
  void apply_reveal(Action action);
  void begin_betting(Phase phase);
  void apply_bet(Action action);
  void finish_betting();
  void begin_draw();
  void apply_draw(Action action);
  void showdown();
  void award(const std::vector<Player>& winners, HandResult result);
  HandResult new_result(bool showdown) const;
  std::string format_view(const View& v, bool with_events) const;

  Config config_;
  int total_chips_ = 0;
  int first_hand_ = 1;
  std::vector<int> start_chips_;
  std::vector<Seat> seats_;
  std::array<int, kNumKinds> deck_{};
  Phase phase_ = Phase::kChooseStarter;
  int hand_ = 0;
  Player starter_ = -1;
  Player current_ = -1;
  int ante_ = 0;
  int cap_ = 0;
  int limit_ = 0;
  int bet_level_ = 0;
  int dealt_ = 0;                      // hole cards dealt this hand
  std::vector<Player> order_;          // seats in this hand, starter first
  std::vector<std::uint8_t> to_act_;   // per seat, still to act this betting round
  std::vector<Player> tie_winners_;
  std::vector<Event> events_;
  std::optional<HandResult> last_result_;
};

}  // namespace rlcg::hit_stay
