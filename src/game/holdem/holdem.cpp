#include "game/holdem/holdem.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <format>
#include <numeric>
#include <stdexcept>
#include <tuple>

namespace rlcg::holdem {
namespace {

using cards::kNumCards;

// observation_tensor layout: global features, then one block per seat starting
// with the viewer and going round the table.
constexpr int kGlobalFeatures = kNumPhases           // phase one-hot
                                + kNumCards          // own hole cards
                                + kNumCards          // board
                                + cards::kNumHandCategories  // own best hand category
                                + 8;  // pot, bet level, to call, min/max raise, blinds, ante
constexpr int kSeatFeatures = 4    // alive, in hand, folded, all in
                              + 4  // to act, button, small blind, big blind
                              + 3  // chips, bet this round, total this hand
                              + kNumStreets;  // chips put in on each street

// Pot fraction of each abstract raise action, from kHalfPot on.
constexpr std::array<double, 4> kPotFractions{0.5, 0.75, 1.0, 2.0};

bool is_betting(Phase phase) {
  return phase == Phase::kPreflop || phase == Phase::kFlop || phase == Phase::kTurn ||
         phase == Phase::kRiver;
}

}  // namespace

Blinds blinds_for_hand(const Config& config, int hand) {
  if (hand < 1) throw std::invalid_argument(std::format("holdem: hand {} < 1", hand));
  const int level = config.blind_increase_every > 0 ? (hand - 1) / config.blind_increase_every : 0;
  // Doubling stops long before int overflow; stacks cap what is actually posted.
  const long long factor = 1LL << std::min(level, 24);
  const auto scale = [&](int chips) {
    return static_cast<int>(std::min<long long>(chips * factor, INT_MAX / 4));
  };
  return {scale(config.small_blind), scale(config.big_blind), scale(config.ante)};
}

std::string_view phase_name(Phase phase) {
  switch (phase) {
    case Phase::kChooseButton: return "choose-button";
    case Phase::kDealHole: return "deal-hole";
    case Phase::kPreflop: return "preflop";
    case Phase::kDealFlop: return "deal-flop";
    case Phase::kFlop: return "flop";
    case Phase::kDealTurn: return "deal-turn";
    case Phase::kTurn: return "turn";
    case Phase::kDealRiver: return "deal-river";
    case Phase::kRiver: return "river";
    case Phase::kGameOver: return "game-over";
  }
  return "?";
}

std::string to_string(const Event& e) {
  using T = Event::Type;
  const std::string_view all_in = e.all_in ? " all-in" : "";
  switch (e.type) {
    case T::kAnte: return std::format("P{} antes {}{}", e.player, e.amount, all_in);
    case T::kSmallBlind: return std::format("P{} posts small blind {}{}", e.player, e.amount, all_in);
    case T::kBigBlind: return std::format("P{} posts big blind {}{}", e.player, e.amount, all_in);
    case T::kFold: return std::format("P{} folds", e.player);
    case T::kCheck: return std::format("P{} checks", e.player);
    case T::kCall: return std::format("P{} calls {}{}", e.player, e.amount, all_in);
    case T::kBet: return std::format("P{} bets {}{}", e.player, e.amount, all_in);
    case T::kRaise: return std::format("P{} raises to {}{}", e.player, e.amount, all_in);
    case T::kBoard: return std::format("board {}", cards::card_to_string(e.amount));
  }
  return "?";
}

std::string to_string(const HandResult& r) {
  std::string out = std::format("hand {}: board [{}]", r.hand, cards::cards_to_string(r.board));
  if (r.showdown) {
    for (std::size_t p = 0; p < r.values.size(); ++p) {
      if (!r.values[p]) continue;
      out += std::format(" P{} [{}] {};", p, cards::cards_to_string(r.shown[p]),
                         cards::category_name(cards::category_of(*r.values[p])));
    }
  } else {
    out += " the rest folded;";
  }
  for (std::size_t i = 0; i < r.pots.size(); ++i) {
    out += std::format(" {} {} to", i == 0 ? "pot" : "side pot", r.pots[i].amount);
    for (Player w : r.pots[i].winners) out += std::format(" P{}", w);
    out += ';';
  }
  out += " chips";
  for (std::size_t p = 0; p < r.chip_change.size(); ++p) {
    out += std::format(" P{} {:+}", p, r.chip_change[p]);
  }
  return out;
}

std::optional<cards::HandValue> View::hand_value() const {
  if (hole.size() + board.size() < 5) return std::nullopt;
  std::vector<Card> all = hole;
  all.insert(all.end(), board.begin(), board.end());
  return cards::evaluate_hand(all);
}

// ---------------------------------------------------------------------------
// HoldemGame

HoldemGame::HoldemGame(Config config) : config_(config) {
  const Config& c = config_;
  if (c.num_players < kMinPlayers || c.num_players > kMaxPlayers) {
    throw std::invalid_argument(std::format("holdem: players must be {}..{}, got {}", kMinPlayers,
                                            kMaxPlayers, c.num_players));
  }
  if (c.small_blind < 1 || c.big_blind < c.small_blind) {
    throw std::invalid_argument("holdem: need 1 <= small blind <= big blind");
  }
  if (c.ante < 0) throw std::invalid_argument("holdem: ante < 0");
  if (c.starting_chips < c.big_blind) {
    throw std::invalid_argument("holdem: starting chips must cover the big blind");
  }
  if (c.starting_chips > 1'000'000 / c.num_players) {
    throw std::invalid_argument("holdem: at most 1000000 chips in play");
  }
  if (c.blind_increase_every < 0 || c.max_hands < 0) {
    throw std::invalid_argument("holdem: blind_increase_every and max_hands must be >= 0");
  }
}

int HoldemGame::num_distinct_actions() const {
  return config_.bet_sizing == BetSizing::kAbstract ? kNumAbstractActions
                                                     : kRaiseTo + total_chips() + 1;
}

int HoldemGame::observation_size() const {
  return kGlobalFeatures + kSeatFeatures * config_.num_players;
}

std::unique_ptr<State> HoldemGame::new_initial_state() const {
  return new_state(std::vector<int>(config_.num_players, config_.starting_chips));
}

std::unique_ptr<HoldemState> HoldemGame::new_state(std::vector<int> chips, int first_hand,
                                                   std::optional<Player> button) const {
  return std::make_unique<HoldemState>(
      std::static_pointer_cast<const HoldemGame>(shared_from_this()), std::move(chips), first_hand,
      button);
}

// ---------------------------------------------------------------------------
// HoldemState: setup and queries

HoldemState::HoldemState(std::shared_ptr<const HoldemGame> game, std::vector<int> chips,
                         int first_hand, std::optional<Player> button)
    : State(game),
      config_(game->config()),
      total_chips_(game->total_chips()),
      first_hand_(first_hand),
      start_chips_(chips),
      hand_(first_hand - 1) {
  const int n = config_.num_players;
  if (static_cast<int>(chips.size()) != n) {
    throw std::invalid_argument(std::format("holdem: {} stacks for {} players", chips.size(), n));
  }
  if (std::ranges::any_of(chips, [](int c) { return c < 0; })) {
    throw std::invalid_argument("holdem: negative stack");
  }
  if (std::accumulate(chips.begin(), chips.end(), 0) > total_chips_) {
    throw std::invalid_argument(std::format("holdem: stacks sum to more than {}", total_chips_));
  }
  if (std::ranges::count_if(chips, [](int c) { return c > 0; }) < 2) {
    throw std::invalid_argument("holdem: fewer than 2 players have chips");
  }
  if (first_hand < 1) throw std::invalid_argument("holdem: first_hand < 1");

  seats_.resize(n);
  for (Player p = 0; p < n; ++p) {
    seats_[p].chips = chips[p];
    seats_[p].alive = chips[p] > 0;
  }
  if (button) {
    if (*button < 0 || *button >= n || !seats_[*button].alive) {
      throw std::invalid_argument(std::format("holdem: button P{} cannot play", *button));
    }
    button_ = *button;
    start_hand();
  }
}

Player HoldemState::current_player() const {
  switch (phase_) {
    case Phase::kPreflop:
    case Phase::kFlop:
    case Phase::kTurn:
    case Phase::kRiver:
      return current_;
    case Phase::kGameOver:
      return kTerminalPlayer;
    default:
      return kChancePlayer;
  }
}

int HoldemState::street() const {
  switch (phase_) {
    case Phase::kFlop:
    case Phase::kDealTurn:
      return 1;
    case Phase::kTurn:
    case Phase::kDealRiver:
      return 2;
    case Phase::kRiver:
    case Phase::kGameOver:
      return 3;
    default:
      return 0;
  }
}

int HoldemState::pot() const {
  int pot = 0;
  for (const Seat& s : seats_) pot += s.total;
  return pot;
}

template <typename Pred>
Player HoldemState::next_seat(Player from, Pred pred) const {
  const int n = config_.num_players;
  for (int i = 1; i <= n; ++i) {
    const Player p = (from + i) % n;
    if (pred(p)) return p;
  }
  return -1;
}

std::optional<std::pair<int, int>> HoldemState::raise_bounds() const {
  if (!is_betting(phase_)) return std::nullopt;
  const Seat& s = seats_[current_];
  const int to_call = bet_level_ - s.bet;
  if (s.chips <= to_call) return std::nullopt;  // can only call, all-in or not
  // Raising needs someone left to answer it.
  if (next_seat(current_, [&](Player p) { return p != current_ && can_act(p); }) < 0) {
    return std::nullopt;
  }
  // After acting, a player may raise again only if a full raise has been made since.
  if (s.acted && bet_level_ - s.acted_level < min_raise_) return std::nullopt;
  const int max_to = s.bet + s.chips;
  const int min_to = std::min(bet_level_ + min_raise_, max_to);  // short stacks may go all-in
  return std::pair{min_to, max_to};
}

std::optional<int> HoldemState::abstract_raise_to(Action action, int min_to, int max_to) const {
  if (action == kMinRaise) return min_to < max_to ? std::optional(min_to) : std::nullopt;
  if (action == kAllIn) return max_to;
  if (action < kHalfPot || action > kTwoPot) return std::nullopt;
  const int to_call = bet_level_ - seats_[current_].bet;
  const double fraction = kPotFractions[action - kHalfPot];
  const int target = bet_level_ + static_cast<int>(std::floor(fraction * (pot() + to_call)));
  const int clamped = std::max(target, min_to);
  // Sizes at or above the stack are the all-in action.
  if (clamped >= max_to) return std::nullopt;
  return clamped;
}

std::optional<int> HoldemState::raise_to(Action action) const {
  if (action < kRaiseTo) return std::nullopt;
  const auto bounds = raise_bounds();
  if (!bounds) return std::nullopt;
  const auto [min_to, max_to] = *bounds;
  if (config_.bet_sizing == BetSizing::kExact) {
    const int target = action - kRaiseTo;
    if (target < min_to || target > max_to) return std::nullopt;
    return target;
  }
  const auto target = abstract_raise_to(action, min_to, max_to);
  if (!target) return std::nullopt;
  // An abstract size equal to a smaller action's is not offered twice.
  for (Action smaller = kMinRaise; smaller < action; ++smaller) {
    if (abstract_raise_to(smaller, min_to, max_to) == target) return std::nullopt;
  }
  return target;
}

std::optional<Action> HoldemState::raise_action(int target) const {
  std::optional<Action> best;
  int best_distance = INT_MAX;
  for (Action a : legal_actions()) {
    const auto to = raise_to(a);
    if (to && std::abs(*to - target) < best_distance) {
      best = a;
      best_distance = std::abs(*to - target);
    }
  }
  return best;
}

std::vector<Action> HoldemState::legal_actions() const {
  std::vector<Action> actions;
  if (!is_betting(phase_)) return actions;
  if (bet_level_ > seats_[current_].bet) actions.push_back(kFold);
  actions.push_back(kCheckCall);
  const auto bounds = raise_bounds();
  if (!bounds) return actions;
  if (config_.bet_sizing == BetSizing::kExact) {
    for (int to = bounds->first; to <= bounds->second; ++to) actions.push_back(kRaiseTo + to);
  } else {
    for (Action a = kMinRaise; a <= kAllIn; ++a) {
      if (raise_to(a)) actions.push_back(a);
    }
  }
  return actions;
}

std::vector<ChanceOutcome> HoldemState::chance_outcomes() const {
  std::vector<ChanceOutcome> outcomes;
  if (phase_ == Phase::kChooseButton) {
    std::vector<Player> alive;
    for (Player p = 0; p < config_.num_players; ++p) {
      if (seats_[p].alive) alive.push_back(p);
    }
    for (Player p : alive) outcomes.push_back({p, 1.0 / static_cast<double>(alive.size())});
  } else if (current_player() == kChancePlayer) {
    const double probability = 1.0 / (kNumCards - dealt_.size());
    for (Card c = 0; c < kNumCards; ++c) {
      if (!dealt_.contains(c)) outcomes.push_back({c, probability});
    }
  }
  return outcomes;
}

std::vector<double> HoldemState::returns() const {
  std::vector<double> out(config_.num_players);
  for (Player p = 0; p < config_.num_players; ++p) out[p] = seats_[p].chips - start_chips_[p];
  return out;
}

// ---------------------------------------------------------------------------
// HoldemState: rules

void HoldemState::do_apply_action(Action action) {
  switch (phase_) {
    case Phase::kChooseButton:
      button_ = action;
      start_hand();
      break;
    case Phase::kDealHole:
    case Phase::kDealFlop:
    case Phase::kDealTurn:
    case Phase::kDealRiver:
      deal(action);
      break;
    case Phase::kPreflop:
    case Phase::kFlop:
    case Phase::kTurn:
    case Phase::kRiver:
      apply_bet(action);
      break;
    case Phase::kGameOver:
      throw std::logic_error("holdem: the game is over");
  }
}

void HoldemState::pay(Player p, int amount, bool counts_as_bet) {
  Seat& s = seats_[p];
  s.chips -= amount;
  s.total += amount;
  if (counts_as_bet) {
    s.bet += amount;
    s.street_bets[street()] += amount;
  }
  s.all_in = s.chips == 0;
}

void HoldemState::start_hand() {
  ++hand_;
  blinds_ = blinds_for_hand(config_, hand_);
  dealt_ = {};
  board_.clear();
  events_.clear();
  deal_order_.clear();
  hole_dealt_ = 0;
  for (Seat& s : seats_) {
    const int chips = s.chips;
    const bool alive = s.alive;
    s = Seat{};
    s.chips = chips;
    s.alive = alive;
    s.in_hand = alive;
  }
  const auto alive = [&](Player p) { return seats_[p].alive; };
  const auto players = std::ranges::count_if(seats_, &Seat::alive);
  for (Player p = button_; std::ssize(deal_order_) < players;) {
    p = next_seat(p, alive);
    deal_order_.push_back(p);
  }
  // Heads-up, the button posts the small blind.
  small_blind_seat_ = deal_order_.size() == 2 ? button_ : next_seat(button_, alive);
  big_blind_seat_ = next_seat(small_blind_seat_, alive);

  phase_ = Phase::kDealHole;  // blinds belong to the preflop street
  for (Player p : deal_order_) {
    const int ante = std::min(blinds_.ante, seats_[p].chips);
    if (ante == 0) continue;
    pay(p, ante, false);
    events_.push_back({Event::Type::kAnte, p, ante, seats_[p].all_in});
  }
  for (const auto& [seat, amount, type] :
       {std::tuple{small_blind_seat_, blinds_.small, Event::Type::kSmallBlind},
        std::tuple{big_blind_seat_, blinds_.big, Event::Type::kBigBlind}}) {
    const int posted = std::min(amount, seats_[seat].chips);
    pay(seat, posted, true);
    events_.push_back({type, seat, posted, seats_[seat].all_in});
  }
  bet_level_ = std::max(seats_[small_blind_seat_].bet, seats_[big_blind_seat_].bet);
  min_raise_ = blinds_.big;
}

void HoldemState::deal(Card card) {
  dealt_.insert(card);
  if (phase_ == Phase::kDealHole) {
    seats_[deal_order_[hole_dealt_ % deal_order_.size()]].hole.push_back(card);
    if (++hole_dealt_ == kHoleCards * static_cast<int>(deal_order_.size())) {
      begin_round(Phase::kPreflop);
    }
    return;
  }
  board_.push_back(card);
  events_.push_back({Event::Type::kBoard, kChancePlayer, card});
  if (phase_ == Phase::kDealFlop && board_.size() < 3) return;
  begin_round(phase_ == Phase::kDealFlop  ? Phase::kFlop
              : phase_ == Phase::kDealTurn ? Phase::kTurn
                                           : Phase::kRiver);
}

void HoldemState::begin_round(Phase phase) {
  phase_ = phase;
  int able = 0;
  for (Player p = 0; p < config_.num_players; ++p) able += can_act(p) ? 1 : 0;
  // Someone must act if two can still bet, or if a lone player has a bet to call.
  for (Player p = 0; p < config_.num_players; ++p) {
    Seat& s = seats_[p];
    s.to_act = can_act(p) && (able >= 2 || s.bet < bet_level_);
    s.acted = false;
  }
  // Preflop starts left of the big blind (heads-up: the button); later streets left
  // of the button.
  const Player from = phase == Phase::kPreflop ? big_blind_seat_ : button_;
  current_ = next_seat(from, [&](Player p) { return seats_[p].to_act; });
  if (current_ < 0) end_round();
}

void HoldemState::apply_bet(Action action) {
  Seat& s = seats_[current_];
  const int to_call = bet_level_ - s.bet;

  if (action == kFold) {
    s.folded = true;
    s.to_act = false;
    events_.push_back({Event::Type::kFold, current_});
    if (std::ranges::count_if(deal_order_, [&](Player p) { return contending(p); }) == 1) {
      win_uncontested(*std::ranges::find_if(deal_order_, [&](Player p) { return contending(p); }));
      return;
    }
  } else if (action == kCheckCall) {
    const int paid = std::min(to_call, s.chips);
    pay(current_, paid, true);
    events_.push_back(paid > 0 ? Event{Event::Type::kCall, current_, paid, s.all_in}
                               : Event{Event::Type::kCheck, current_});
  } else {
    const int target = *raise_to(action);
    const bool opening = bet_level_ == 0;
    pay(current_, target - s.bet, true);
    const int increment = target - bet_level_;
    if (increment >= min_raise_) min_raise_ = increment;  // a full raise
    bet_level_ = target;
    events_.push_back({opening ? Event::Type::kBet : Event::Type::kRaise, current_, target, s.all_in});
    for (Player p = 0; p < config_.num_players; ++p) {
      if (p != current_ && can_act(p)) seats_[p].to_act = true;
    }
  }
  s.to_act = false;
  s.acted = true;
  s.acted_level = bet_level_;

  current_ = next_seat(current_, [&](Player p) { return seats_[p].to_act; });
  if (current_ < 0) end_round();
}

void HoldemState::end_round() {
  for (Seat& s : seats_) {
    s.bet = 0;
    s.to_act = false;
    s.acted = false;
  }
  bet_level_ = 0;
  min_raise_ = blinds_.big;
  switch (phase_) {
    case Phase::kPreflop: phase_ = Phase::kDealFlop; break;
    case Phase::kFlop: phase_ = Phase::kDealTurn; break;
    case Phase::kTurn: phase_ = Phase::kDealRiver; break;
    default: showdown(); break;
  }
}

HandResult HoldemState::new_result(bool showdown) const {
  HandResult r;
  r.hand = hand_;
  r.button = button_;
  r.board = board_;
  r.showdown = showdown;
  r.chip_change.assign(config_.num_players, 0);
  r.shown.assign(config_.num_players, {});
  r.values.assign(config_.num_players, std::nullopt);
  return r;
}

void HoldemState::win_uncontested(Player winner) {
  HandResult result = new_result(false);
  result.pots.push_back({pot(), {winner}, {winner}});
  finish_hand(std::move(result));
}

void HoldemState::showdown() {
  HandResult result = new_result(true);
  for (Player p : deal_order_) {
    if (!contending(p)) continue;
    std::vector<Card> all = seats_[p].hole;
    all.insert(all.end(), board_.begin(), board_.end());
    result.shown[p] = seats_[p].hole;
    result.values[p] = cards::evaluate_hand(all);
  }
  // Each distinct all-in level of a contender closes a pot that only players who
  // put in at least that much can win. Folded chips count toward the pots too.
  std::vector<int> levels;
  for (Player p : deal_order_) {
    if (contending(p)) levels.push_back(seats_[p].total);
  }
  std::ranges::sort(levels);
  levels.erase(std::ranges::unique(levels).begin(), levels.end());
  int previous = 0;
  for (int level : levels) {
    Pot pot;
    for (Player p = 0; p < config_.num_players; ++p) {
      pot.amount += std::clamp(seats_[p].total, previous, level) - previous;
    }
    cards::HandValue best = 0;
    for (Player p : deal_order_) {
      if (!contending(p) || seats_[p].total < level) continue;
      pot.eligible.push_back(p);
      best = std::max(best, *result.values[p]);
    }
    for (Player p : pot.eligible) {
      if (*result.values[p] == best) pot.winners.push_back(p);
    }
    previous = level;
    if (pot.amount > 0) result.pots.push_back(std::move(pot));
  }
  // The biggest contender put in at least as much as anyone who folded.
  int awarded = 0;
  for (const Pot& pot : result.pots) awarded += pot.amount;
  if (awarded != pot()) throw std::logic_error("holdem: side pots do not add up to the pot");
  finish_hand(std::move(result));
}

void HoldemState::finish_hand(HandResult result) {
  // Winners are in deal order, so odd chips go to those nearest the button's left.
  for (const Pot& pot : result.pots) {
    const int count = static_cast<int>(pot.winners.size());
    for (int i = 0; i < count; ++i) {
      const int share = pot.amount / count + (i < pot.amount % count ? 1 : 0);
      seats_[pot.winners[i]].chips += share;
      result.chip_change[pot.winners[i]] += share;
    }
  }
  for (Player p = 0; p < config_.num_players; ++p) {
    Seat& s = seats_[p];
    result.chip_change[p] -= s.total;
    s.total = 0;
    s.alive = s.chips > 0;
  }
  last_result_ = std::move(result);

  const int alive = static_cast<int>(std::ranges::count_if(seats_, &Seat::alive));
  const bool out_of_hands = config_.max_hands > 0 && hand_ - first_hand_ + 1 >= config_.max_hands;
  if (alive <= 1 || out_of_hands) {
    phase_ = Phase::kGameOver;
    current_ = kTerminalPlayer;
    return;
  }
  button_ = next_seat(button_, [&](Player p) { return seats_[p].alive; });
  start_hand();
}

// ---------------------------------------------------------------------------
// HoldemState: what players see

View HoldemState::view(Player viewer) const {
  if (viewer < 0 || viewer >= config_.num_players) {
    throw std::out_of_range(std::format("holdem: no player {}", viewer));
  }
  View v;
  v.viewer = viewer;
  v.phase = phase_;
  v.current = current_player();
  v.button = button_;
  v.small_blind_seat = small_blind_seat_;
  v.big_blind_seat = big_blind_seat_;
  v.hand = hand_;
  v.blinds = blinds_;
  v.board = board_;
  v.hole = seats_[viewer].hole;
  v.pot = pot();
  v.bet_level = bet_level_;
  v.to_call = contending(viewer) ? std::min(bet_level_ - seats_[viewer].bet, seats_[viewer].chips) : 0;
  if (v.current == viewer) {
    if (const auto bounds = raise_bounds()) std::tie(v.min_raise_to, v.max_raise_to) = *bounds;
  }
  for (const Seat& s : seats_) {
    v.seats.push_back({s.chips, s.bet, s.total, s.alive, s.in_hand, s.folded, s.all_in,
                       static_cast<int>(s.hole.size()), s.street_bets});
  }
  v.events = events_;
  return v;
}

std::string HoldemState::format_view(const View& v, bool with_events) const {
  std::string out = std::format("P{} | hand {} | {} | blinds {}/{} ante {} | board [{}] | pot {} bet {}\n",
                                v.viewer, v.hand, phase_name(v.phase), v.blinds.small, v.blinds.big,
                                v.blinds.ante, cards::cards_to_string(v.board), v.pot, v.bet_level);
  for (Player p = 0; p < static_cast<int>(v.seats.size()); ++p) {
    const SeatView& s = v.seats[p];
    out += std::format("{}P{}: chips {} bet {} in pot {}", p == v.current ? '>' : ' ', p, s.chips,
                       s.bet, s.total);
    if (p == v.button) out += " button";
    if (p == v.small_blind_seat) out += " sb";
    if (p == v.big_blind_seat) out += " bb";
    if (!s.alive && !s.in_hand) out += " out";
    if (s.folded) out += " folded";
    if (s.all_in) out += " all-in";
    out += '\n';
  }
  out += std::format("hole [{}]", cards::cards_to_string(v.hole));
  if (const auto value = v.hand_value()) {
    out += std::format(" ({})", cards::category_name(cards::category_of(*value)));
  }
  out += std::format(" to call {}", v.to_call);
  if (v.max_raise_to > 0) out += std::format(" raise to {}..{}", v.min_raise_to, v.max_raise_to);
  if (with_events) {
    out += "\nlog:";
    for (const Event& e : v.events) out += " " + holdem::to_string(e) + ";";
  }
  return out;
}

std::string HoldemState::observation_string(Player player) const {
  return format_view(view(player), false);
}

std::string HoldemState::information_state_string(Player player) const {
  return format_view(view(player), true);
}

void HoldemState::write_observation_tensor(Player player, std::span<float> out) const {
  const int size = game().observation_size();
  if (static_cast<int>(out.size()) != size) {
    throw std::invalid_argument(
        std::format("holdem: observation needs {} floats, got {}", size, out.size()));
  }
  const View v = view(player);
  const auto total = static_cast<float>(total_chips_);
  const auto chips = [&](int c) { return static_cast<float>(std::min(c, total_chips_)) / total; };
  std::ranges::fill(out, 0.0f);
  int i = 0;

  out[i + static_cast<int>(v.phase)] = 1.0f;
  i += kNumPhases;
  for (Card c : v.hole) out[i + c] = 1.0f;
  i += kNumCards;
  for (Card c : v.board) out[i + c] = 1.0f;
  i += kNumCards;
  if (const auto value = v.hand_value()) out[i + static_cast<int>(cards::category_of(*value))] = 1.0f;
  i += cards::kNumHandCategories;
  for (int c : {v.pot, v.bet_level, v.to_call, v.min_raise_to, v.max_raise_to, v.blinds.small,
                v.blinds.big, v.blinds.ante}) {
    out[i++] = chips(c);
  }

  const int n = config_.num_players;
  for (int r = 0; r < n; ++r) {
    const Player p = (player + r) % n;
    const SeatView& s = v.seats[p];
    for (bool flag : {s.alive, s.in_hand, s.folded, s.all_in, p == v.current, p == v.button,
                      p == v.small_blind_seat, p == v.big_blind_seat}) {
      out[i++] = flag ? 1.0f : 0.0f;
    }
    out[i++] = chips(s.chips);
    out[i++] = chips(s.bet);
    out[i++] = chips(s.total);
    for (int bet : s.street_bets) out[i++] = chips(bet);
  }
}

std::string HoldemState::action_to_string(Player player, Action action) const {
  if (player == kChancePlayer) {
    if (phase_ == Phase::kChooseButton) return std::format("button P{}", action);
    if (phase_ == Phase::kDealHole) {
      return std::format("deal {} to P{}", cards::card_to_string(action),
                         deal_order_[hole_dealt_ % deal_order_.size()]);
    }
    return std::format("board {}", cards::card_to_string(action));
  }
  if (action == kFold) return "fold";
  const bool acting = player == current_ && is_betting(phase_);
  if (action == kCheckCall) {
    if (!acting) return "check/call";
    const int to_call = std::min(bet_level_ - seats_[player].bet, seats_[player].chips);
    return to_call > 0 ? std::format("call {}", to_call) : "check";
  }
  if (acting) {
    if (const auto to = raise_to(action)) {
      const bool all_in = *to == seats_[player].bet + seats_[player].chips;
      return std::format("{} {}{}", bet_level_ == 0 ? "bet" : "raise to", *to, all_in ? " (all-in)" : "");
    }
  }
  if (config_.bet_sizing == BetSizing::kExact) return std::format("raise to {}", action - kRaiseTo);
  switch (action) {
    case kMinRaise: return "min raise";
    case kHalfPot: return "raise 1/2 pot";
    case kThreeQuarterPot: return "raise 3/4 pot";
    case kPot: return "raise pot";
    case kTwoPot: return "raise 2x pot";
    case kAllIn: return "all-in";
    default: return std::format("action {}", action);
  }
}

std::string HoldemState::to_string() const {
  std::string out = std::format("hand {} | {} | blinds {}/{} ante {} | board [{}] | pot {} bet {}\n",
                                hand_, phase_name(phase_), blinds_.small, blinds_.big, blinds_.ante,
                                cards::cards_to_string(board_), pot(), bet_level_);
  for (Player p = 0; p < config_.num_players; ++p) {
    const Seat& s = seats_[p];
    out += std::format("{}P{}: chips {} bet {} in pot {} hole [{}]",
                       p == current_player() ? '>' : ' ', p, s.chips, s.bet, s.total,
                       cards::cards_to_string(s.hole));
    if (p == button_) out += " button";
    if (!s.alive && !s.in_hand) out += " out";
    if (s.folded) out += " folded";
    if (s.all_in) out += " all-in";
    out += '\n';
  }
  out.pop_back();
  return out;
}

std::unique_ptr<State> HoldemState::clone() const { return std::make_unique<HoldemState>(*this); }

std::unique_ptr<State> HoldemState::resample_from_infostate(Player player, Rng& rng) const {
  if (player < 0 || player >= config_.num_players) {
    throw std::out_of_range(std::format("holdem: no player {}", player));
  }
  auto copy = std::make_unique<HoldemState>(*this);
  // `player` sees their own cards and the board; everyone else's are redrawn.
  cards::CardSet seen;
  for (Card c : seats_[player].hole) seen.insert(c);
  for (Card c : board_) seen.insert(c);
  std::vector<Card> pool;
  for (Card c = 0; c < kNumCards; ++c) {
    if (!seen.contains(c)) pool.push_back(c);
  }
  std::ranges::shuffle(pool, rng.engine());
  copy->dealt_ = seen;
  std::size_t next = 0;
  for (Player p = 0; p < config_.num_players; ++p) {
    if (p == player) continue;
    for (Card& c : copy->seats_[p].hole) {
      c = pool[next++];
      copy->dealt_.insert(c);
    }
  }
  return copy;
}

}  // namespace rlcg::holdem
