#pragma once

// No-limit Texas hold'em, played hand after hand until one player has every chip
// (or a hand limit). Rules as implemented are in src/game/holdem/RULES.md.

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "game/cards/card.h"
#include "game/cards/hand_eval.h"
#include "game/core/game.h"

namespace rlcg::holdem {

using cards::Card;

inline constexpr int kMinPlayers = 2;
inline constexpr int kMaxPlayers = 10;
inline constexpr int kHoleCards = 2;
inline constexpr int kBoardCards = 5;
inline constexpr int kNumStreets = 4;  // preflop, flop, turn, river

// How bet and raise sizes map to action ids. Every mode has kFold and kCheckCall.
enum class BetSizing {
  // A fixed menu: min raise, 1/2, 3/4, 1 and 2 times the pot, and all-in. Small and
  // the same for any stack size, which suits most learners.
  kAbstract,
  // Every legal size: kRaiseTo + n bets or raises to n chips this round.
  kExact,
};

inline constexpr Action kFold = 0;
inline constexpr Action kCheckCall = 1;
// kAbstract raise actions. A pot-sized raise is a call plus the pot after the call.
inline constexpr Action kMinRaise = 2;
inline constexpr Action kHalfPot = 3;
inline constexpr Action kThreeQuarterPot = 4;
inline constexpr Action kPot = 5;
inline constexpr Action kTwoPot = 6;
inline constexpr Action kAllIn = 7;
inline constexpr int kNumAbstractActions = 8;
// kExact: kRaiseTo + n means bet or raise to a total of n chips this round.
inline constexpr Action kRaiseTo = 2;

// Chance outcomes are card ids (cards::Card) when dealing, and seat numbers when
// choosing the first button.

struct Config {
  int num_players = 2;
  int starting_chips = 200;
  int small_blind = 1;
  int big_blind = 2;
  int ante = 0;
  int blind_increase_every = 0;  // hands per blind level; each level doubles blinds and ante
  int max_hands = 0;             // 0: play until one player holds every chip
  BetSizing bet_sizing = BetSizing::kAbstract;
};

struct Blinds {
  int small = 0;
  int big = 0;
  int ante = 0;
};
// Blinds and ante of hand `hand` (1-based) under the config's schedule.
Blinds blinds_for_hand(const Config& config, int hand);

enum class Phase {
  kChooseButton,  // chance: the first button
  kDealHole,      // chance: two hole cards each, one at a time
  kPreflop,
  kDealFlop,      // chance: three board cards, one at a time
  kFlop,
  kDealTurn,
  kTurn,
  kDealRiver,
  kRiver,
  kGameOver,
};
inline constexpr int kNumPhases = 10;
std::string_view phase_name(Phase phase);

// Something every player saw happen in the current hand.
struct Event {
  enum class Type { kAnte, kSmallBlind, kBigBlind, kFold, kCheck, kCall, kBet, kRaise, kBoard };
  Type type;
  Player player;     // kChancePlayer for kBoard
  int amount = 0;    // chips put in; the new total for kBet and kRaise; the card for kBoard
  bool all_in = false;
};
std::string to_string(const Event& event);

struct Pot {
  int amount = 0;
  std::vector<Player> eligible;
  std::vector<Player> winners;
};

// How a hand ended. All of it is public.
struct HandResult {
  int hand = 0;
  Player button = 0;
  std::vector<Card> board;
  bool showdown = false;  // false when everyone else folded
  std::vector<Pot> pots;  // main pot first, then side pots
  std::vector<int> chip_change;  // per seat, net for the hand
  std::vector<std::vector<Card>> shown;                 // per seat: hole cards shown
  std::vector<std::optional<cards::HandValue>> values;  // per seat at showdown
};
std::string to_string(const HandResult& result);

struct SeatView {
  int chips = 0;  // behind, not counting what is in the pot
  int bet = 0;    // put in this betting round
  int total = 0;  // put in this hand, antes and blinds included
  bool alive = false;    // still in the game
  bool in_hand = false;  // dealt into this hand
  bool folded = false;
  bool all_in = false;
  int hole_count = 0;
  std::array<int, kNumStreets> street_bets{};  // chips put in on each street
};

// Everything one player can see. Observations are built only from this.
struct View {
  Player viewer = 0;
  Phase phase = Phase::kChooseButton;
  Player current = kChancePlayer;  // current_player() of the state
  Player button = -1;              // -1 before the first hand
  Player small_blind_seat = -1;
  Player big_blind_seat = -1;
  int hand = 0;
  Blinds blinds;
  std::vector<Card> board;
  std::vector<Card> hole;  // the viewer's cards
  int pot = 0;             // everything put in this hand, current round included
  int bet_level = 0;       // highest bet this round
  int to_call = 0;         // what the viewer must add to call
  // Raise targets open to the viewer if they are to act; 0 when they cannot raise.
  int min_raise_to = 0;
  int max_raise_to = 0;
  std::vector<SeatView> seats;
  std::vector<Event> events;  // this hand's public events

  // Best hand from the viewer's hole cards and the board, once there are 5+ cards.
  std::optional<cards::HandValue> hand_value() const;
};

class HoldemState;

class HoldemGame final : public Game {
 public:
  explicit HoldemGame(Config config = {});

  const Config& config() const { return config_; }
  int total_chips() const { return config_.num_players * config_.starting_chips; }

  std::string name() const override { return "holdem"; }
  int num_players() const override { return config_.num_players; }
  int num_distinct_actions() const override;
  int max_chance_outcomes() const override { return cards::kNumCards; }
  int observation_size() const override;
  double min_return() const override { return -config_.starting_chips; }
  double max_return() const override { return total_chips() - config_.starting_chips; }
  std::unique_ptr<State> new_initial_state() const override;

  // A game from given stacks (seats with 0 chips are out), starting at hand
  // `first_hand` of the blind schedule, with the button at `button` (chosen at random
  // if not given). Stacks must sum to at most total_chips().
  std::unique_ptr<HoldemState> new_state(std::vector<int> chips, int first_hand = 1,
                                         std::optional<Player> button = std::nullopt) const;

 private:
  Config config_;
};

class HoldemState final : public State {
 public:
  HoldemState(std::shared_ptr<const HoldemGame> game, std::vector<int> chips, int first_hand,
              std::optional<Player> button);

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

  // The total the current player bets or raises to with `action`; nullopt if it is
  // not a legal raise.
  std::optional<int> raise_to(Action action) const;
  // The legal raise whose total is nearest `target`; nullopt if raising is not allowed.
  std::optional<Action> raise_action(int target) const;

  // Omniscient accessors, for tests and logging.
  Phase phase() const { return phase_; }
  int hand() const { return hand_; }
  Player button() const { return button_; }
  const Blinds& blinds() const { return blinds_; }
  const std::vector<Card>& board() const { return board_; }
  const std::vector<Card>& hole_cards(Player p) const { return seats_.at(p).hole; }
  int chips(Player p) const { return seats_.at(p).chips; }
  int pot() const;
  const std::optional<HandResult>& last_hand_result() const { return last_result_; }

 protected:
  void do_apply_action(Action action) override;

 private:
  struct Seat {
    int chips = 0;
    int bet = 0;
    int total = 0;
    bool alive = false;
    bool in_hand = false;
    bool folded = false;
    bool all_in = false;
    bool to_act = false;
    bool acted = false;
    int acted_level = 0;  // bet level right after this seat last acted this round
    std::vector<Card> hole;
    std::array<int, kNumStreets> street_bets{};
  };

  bool contending(Player p) const { return seats_[p].in_hand && !seats_[p].folded; }
  bool can_act(Player p) const { return contending(p) && !seats_[p].all_in; }
  int street() const;
  // Next seat after `from`, going round the table, that satisfies `pred`; -1 if none.
  template <typename Pred>
  Player next_seat(Player from, Pred pred) const;
  // Bounds on raise totals for the current player; nullopt if they cannot raise.
  std::optional<std::pair<int, int>> raise_bounds() const;
  std::optional<int> abstract_raise_to(Action action, int min_to, int max_to) const;

  void pay(Player p, int amount, bool counts_as_bet);
  void start_hand();
  void deal(Card card);
  void begin_round(Phase phase);
  void apply_bet(Action action);
  void end_round();
  void showdown();
  void win_uncontested(Player winner);
  void finish_hand(HandResult result);
  HandResult new_result(bool showdown) const;
  std::string format_view(const View& v, bool with_events) const;

  Config config_;
  int total_chips_ = 0;
  int first_hand_ = 1;
  std::vector<int> start_chips_;
  std::vector<Seat> seats_;
  cards::CardSet dealt_;
  std::vector<Card> board_;
  Phase phase_ = Phase::kChooseButton;
  int hand_ = 0;
  Player button_ = -1;
  Player small_blind_seat_ = -1;
  Player big_blind_seat_ = -1;
  Player current_ = -1;
  Blinds blinds_;
  int bet_level_ = 0;
  int min_raise_ = 0;               // size of the last full raise this round
  std::vector<Player> deal_order_;  // seats in this hand, left of the button first
  int hole_dealt_ = 0;
  std::vector<Event> events_;
  std::optional<HandResult> last_result_;
};

}  // namespace rlcg::holdem
