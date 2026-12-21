#include "game/hit_stay/hit_stay.h"

#include <algorithm>
#include <climits>
#include <format>
#include <functional>
#include <numeric>
#include <stdexcept>

namespace rlcg::hit_stay {
namespace {

// observation_tensor layout: global features, then one block per seat starting
// with the viewer and going round the table.
constexpr int kGlobalFeatures = kNumPhases  // phase one-hot
                                + kDieSides  // limit one-hot
                                + 6          // ante, cap, pot, bet level, to call, next ante
                                + kNumKinds  // own hole cards per kind
                                + kNumKinds  // own pending reveal one-hot
                                + 1          // own sum
                                + kNumKinds;  // unseen copies per kind
constexpr int kSeatFeatures = 6  // alive, in hand, folded, stayed, to act, starter
                              + 2  // chips, committed
                              + kNumKinds  // face-up cards per kind
                              + 2;         // hidden count, face-up sum

int sum_of(std::span<const int> cards) { return std::accumulate(cards.begin(), cards.end(), 0); }

std::string cards_string(std::span<const int> cards) {
  std::string out = "[";
  for (std::size_t i = 0; i < cards.size(); ++i) {
    if (i > 0) out += ' ';
    out += std::to_string(cards[i]);
  }
  return out + "]";
}

bool is_betting(Phase phase) { return phase == Phase::kBet1 || phase == Phase::kBet2; }

}  // namespace

int kind_of(int card) {
  for (int k = 0; k < kNumKinds; ++k) {
    if (kKindValue[k] == card) return k;
  }
  throw std::invalid_argument(std::format("hit_stay: no card worth {}", card));
}

int scheduled_ante(int hand) {
  if (hand < 1) throw std::invalid_argument(std::format("hit_stay: hand {} < 1", hand));
  if (hand <= 16) return (hand + 1) / 2;
  return 8 + 5 * ((hand - 17) / 2 + 1);
}

std::string_view phase_name(Phase phase) {
  switch (phase) {
    case Phase::kChooseStarter: return "choose-starter";
    case Phase::kDeal: return "deal";
    case Phase::kRollLimit: return "roll-limit";
    case Phase::kReveal: return "reveal";
    case Phase::kBet1: return "bet1";
    case Phase::kDraw: return "draw";
    case Phase::kDrawCard: return "draw-card";
    case Phase::kBet2: return "bet2";
    case Phase::kTieBreak: return "tie-break";
    case Phase::kGameOver: return "game-over";
  }
  return "?";
}

std::string to_string(const Event& e) {
  using T = Event::Type;
  switch (e.type) {
    case T::kAnte: return std::format("ante {}", e.value);
    case T::kLimit: return std::format("limit {}", e.value);
    case T::kShow: return std::format("P{} shows {}", e.player, e.value);
    case T::kCheck: return std::format("P{} checks", e.player);
    case T::kCall: return std::format("P{} calls {}", e.player, e.value);
    case T::kBet: return std::format("P{} bets {}", e.player, e.value);
    case T::kRaise: return std::format("P{} raises {} to {}", e.player, e.value, e.total);
    case T::kFold: return std::format("P{} folds", e.player);
    case T::kHit: return std::format("P{} hits {}", e.player, e.value);
    case T::kStay: return std::format("P{} stays", e.player);
  }
  return "?";
}

std::string to_string(const HandResult& r) {
  std::string out = std::format("hand {} (limit {}, pot {}):", r.hand, r.limit, r.pot);
  if (r.showdown) {
    for (std::size_t p = 0; p < r.sums.size(); ++p) {
      if (!r.sums[p]) continue;
      const int sum = *r.sums[p];
      out += std::format(" P{} {} = {}{};", p, cards_string(r.cards[p]), sum,
                         sum > r.limit ? " bust" : "");
    }
  } else {
    out += " the rest folded;";
  }
  out += " winner";
  if (r.winners.size() > 1) out += 's';
  for (Player w : r.winners) out += std::format(" P{}", w);
  out += " | chips";
  for (std::size_t p = 0; p < r.chip_change.size(); ++p) {
    out += std::format(" P{} {:+}", p, r.chip_change[p]);
  }
  return out;
}

int View::own_sum() const { return sum_of(hole) + sum_of(seats.at(viewer).face_up); }

// ---------------------------------------------------------------------------
// HitStayGame

HitStayGame::HitStayGame(Config config) : config_(config) {
  if (config_.num_players < kMinPlayers || config_.num_players > kMaxPlayers) {
    throw std::invalid_argument(std::format("hit_stay: players must be {}..{}, got {}",
                                            kMinPlayers, kMaxPlayers, config_.num_players));
  }
  if (config_.starting_chips < kMinStartingChips) {
    throw std::invalid_argument(std::format("hit_stay: starting chips must be at least {}, got {}",
                                            kMinStartingChips, config_.starting_chips));
  }
  if (config_.max_hands < 0) throw std::invalid_argument("hit_stay: max_hands < 0");
}

int HitStayGame::max_chance_outcomes() const {
  return std::max({kNumKinds, kDieSides, config_.num_players});
}

int HitStayGame::observation_size() const {
  return kGlobalFeatures + kSeatFeatures * config_.num_players;
}

double HitStayGame::min_return() const { return -config_.starting_chips; }

double HitStayGame::max_return() const { return total_chips() - config_.starting_chips; }

std::unique_ptr<State> HitStayGame::new_initial_state() const {
  return new_state(std::vector<int>(config_.num_players, config_.starting_chips));
}

std::unique_ptr<HitStayState> HitStayGame::new_state(std::vector<int> chips, int first_hand,
                                                     std::optional<Player> starter) const {
  return std::make_unique<HitStayState>(
      std::static_pointer_cast<const HitStayGame>(shared_from_this()), std::move(chips),
      first_hand, starter);
}

// ---------------------------------------------------------------------------
// HitStayState: setup and queries

HitStayState::HitStayState(std::shared_ptr<const HitStayGame> game, std::vector<int> chips,
                           int first_hand, std::optional<Player> starter)
    : State(game),
      config_(game->config()),
      total_chips_(game->total_chips()),
      first_hand_(first_hand),
      start_chips_(chips),
      hand_(first_hand - 1) {
  const int n = config_.num_players;
  if (static_cast<int>(chips.size()) != n) {
    throw std::invalid_argument(std::format("hit_stay: {} stacks for {} players", chips.size(), n));
  }
  if (std::ranges::any_of(chips, [](int c) { return c < 0; })) {
    throw std::invalid_argument("hit_stay: negative stack");
  }
  if (sum_of(chips) > total_chips_) {
    throw std::invalid_argument(std::format("hit_stay: stacks sum to more than {}", total_chips_));
  }
  if (std::ranges::count_if(chips, [](int c) { return c > 0; }) < 2) {
    throw std::invalid_argument("hit_stay: fewer than 2 players have chips");
  }
  if (first_hand < 1) throw std::invalid_argument("hit_stay: first_hand < 1");

  seats_.resize(n);
  for (int p = 0; p < n; ++p) {
    seats_[p].chips = chips[p];
    seats_[p].alive = chips[p] > 0;
  }
  to_act_.assign(n, 0);

  if (starter) {
    if (*starter < 0 || *starter >= n || !seats_[*starter].alive) {
      throw std::invalid_argument(std::format("hit_stay: starter P{} cannot play", *starter));
    }
    starter_ = *starter;
    start_hand();
  } else {
    phase_ = Phase::kChooseStarter;
  }
}

Player HitStayState::current_player() const {
  switch (phase_) {
    case Phase::kChooseStarter:
    case Phase::kDeal:
    case Phase::kRollLimit:
    case Phase::kDrawCard:
    case Phase::kTieBreak:
      return kChancePlayer;
    case Phase::kGameOver:
      return kTerminalPlayer;
    default:
      return current_;
  }
}

int HitStayState::pot() const {
  int pot = 0;
  for (const Seat& s : seats_) pot += s.committed;
  return pot;
}

int HitStayState::num_contending() const {
  int count = 0;
  for (Player p = 0; p < config_.num_players; ++p) count += contending(p) ? 1 : 0;
  return count;
}

template <typename Pred>
Player HitStayState::next_in_order(Player from, bool wrap, Pred pred) const {
  const int m = static_cast<int>(order_.size());
  const int pos = static_cast<int>(std::ranges::find(order_, from) - order_.begin());
  const int steps = wrap ? m : m - 1 - pos;
  for (int i = 1; i <= steps; ++i) {
    const Player p = order_[(pos + i) % m];
    if (pred(p)) return p;
  }
  return -1;
}

std::vector<Action> HitStayState::legal_actions() const {
  std::vector<Action> actions;
  if (current_player() < 0) return actions;
  const Seat& s = seats_[current_];
  switch (phase_) {
    case Phase::kReveal:
      // Equal cards are the same choice, so only the first of each is offered.
      for (int i = 0; i < static_cast<int>(s.hole.size()); ++i) {
        if (i == 0 || s.hole[i] != s.hole[i - 1]) actions.push_back(kReveal + i);
      }
      break;
    case Phase::kBet1:
    case Phase::kBet2: {
      if (bet_level_ > s.committed) actions.push_back(kFold);
      actions.push_back(kCall);
      for (int k = 1; k <= cap_ - bet_level_; ++k) actions.push_back(kBet + k - 1);
      break;
    }
    case Phase::kDraw:
      if (std::ranges::any_of(deck_, [](int c) { return c > 0; })) actions.push_back(kHit);
      actions.push_back(kStay);
      break;
    default:
      break;
  }
  return actions;
}

std::vector<ChanceOutcome> HitStayState::chance_outcomes() const {
  std::vector<ChanceOutcome> outcomes;
  switch (phase_) {
    case Phase::kChooseStarter: {
      std::vector<Player> alive;
      for (Player p = 0; p < config_.num_players; ++p) {
        if (seats_[p].alive) alive.push_back(p);
      }
      for (Player p : alive) outcomes.push_back({p, 1.0 / static_cast<double>(alive.size())});
      break;
    }
    case Phase::kDeal:
    case Phase::kDrawCard: {
      const int left = std::accumulate(deck_.begin(), deck_.end(), 0);
      for (int k = 0; k < kNumKinds; ++k) {
        if (deck_[k] > 0) outcomes.push_back({k, static_cast<double>(deck_[k]) / left});
      }
      break;
    }
    case Phase::kRollLimit:
      for (int face = 0; face < kDieSides; ++face) outcomes.push_back({face, 1.0 / kDieSides});
      break;
    case Phase::kTieBreak:
      for (Player p : tie_winners_) {
        outcomes.push_back({p, 1.0 / static_cast<double>(tie_winners_.size())});
      }
      break;
    default:
      break;
  }
  return outcomes;
}

std::vector<double> HitStayState::returns() const {
  std::vector<double> out(config_.num_players);
  for (Player p = 0; p < config_.num_players; ++p) out[p] = seats_[p].chips - start_chips_[p];
  return out;
}

// ---------------------------------------------------------------------------
// HitStayState: rules

void HitStayState::do_apply_action(Action action) {
  switch (phase_) {
    case Phase::kChooseStarter:
    case Phase::kTieBreak:
      starter_ = action;
      start_hand();
      break;
    case Phase::kDeal:
      deal_hole(action);
      break;
    case Phase::kRollLimit:
      limit_ = kMinLimit + action;
      events_.push_back({Event::Type::kLimit, kChancePlayer, limit_});
      phase_ = Phase::kReveal;
      current_ = order_.front();
      break;
    case Phase::kReveal:
      apply_reveal(action);
      break;
    case Phase::kBet1:
    case Phase::kBet2:
      apply_bet(action);
      break;
    case Phase::kDraw:
      apply_draw(action);
      break;
    case Phase::kDrawCard:
      take_card(action);
      seats_[current_].up.push_back(kKindValue[action]);
      events_.push_back({Event::Type::kHit, current_, kKindValue[action]});
      phase_ = Phase::kDraw;
      break;
    case Phase::kGameOver:
      throw std::logic_error("hit_stay: the game is over");
  }
}

void HitStayState::take_card(int kind) {
  if (kind < 0 || kind >= kNumKinds || deck_[kind] == 0) {
    throw std::logic_error(std::format("hit_stay: no card of kind {} left", kind));
  }
  --deck_[kind];
}

void HitStayState::start_hand() {
  ++hand_;
  int smallest = INT_MAX;
  for (const Seat& s : seats_) {
    if (s.alive) smallest = std::min(smallest, s.chips);
  }
  ante_ = std::min(scheduled_ante(hand_), smallest);
  cap_ = smallest;
  bet_level_ = ante_;
  limit_ = 0;
  dealt_ = 0;
  deck_ = kKindCopies;
  events_.clear();
  tie_winners_.clear();
  order_.clear();

  const int n = config_.num_players;
  for (int i = 0; i < n; ++i) {
    const Player p = (starter_ + i) % n;
    Seat& s = seats_[p];
    s.committed = 0;
    s.in_hand = s.alive;
    s.folded = false;
    s.stayed = false;
    s.hole.clear();
    s.up.clear();
    s.pending_reveal = -1;
    if (s.alive) {
      s.chips -= ante_;
      s.committed = ante_;
      order_.push_back(p);
    }
  }
  events_.push_back({Event::Type::kAnte, kChancePlayer, ante_});
  phase_ = Phase::kDeal;
}

void HitStayState::deal_hole(int kind) {
  take_card(kind);
  const int m = static_cast<int>(order_.size());
  seats_[order_[dealt_ % m]].hole.push_back(kKindValue[kind]);
  if (++dealt_ < kHoleCards * m) return;
  for (Player p : order_) std::ranges::sort(seats_[p].hole, std::greater<>());
  phase_ = Phase::kRollLimit;
}

void HitStayState::apply_reveal(Action action) {
  seats_[current_].pending_reveal = action - kReveal;
  const Player next = next_in_order(current_, false, [](Player) { return true; });
  if (next >= 0) {
    current_ = next;
    return;
  }
  // Everyone has chosen: the chosen cards turn face up together.
  for (Player p : order_) {
    Seat& s = seats_[p];
    const int card = s.hole[s.pending_reveal];
    s.hole.erase(s.hole.begin() + s.pending_reveal);
    s.up.push_back(card);
    s.pending_reveal = -1;
    events_.push_back({Event::Type::kShow, p, card});
  }
  begin_betting(Phase::kBet1);
}

void HitStayState::begin_betting(Phase phase) {
  phase_ = phase;
  // Everyone has matched the bet level here; if nobody may raise it, there is no decision.
  if (bet_level_ >= cap_) {
    finish_betting();
    return;
  }
  for (Player p = 0; p < config_.num_players; ++p) to_act_[p] = contending(p) ? 1 : 0;
  current_ = order_.front();
  if (!contending(current_)) current_ = next_in_order(current_, true, [&](Player p) { return contending(p); });
}

void HitStayState::apply_bet(Action action) {
  Seat& s = seats_[current_];
  const int to_call = bet_level_ - s.committed;
  to_act_[current_] = 0;

  if (action == kFold) {
    s.folded = true;
    events_.push_back({Event::Type::kFold, current_});
    if (num_contending() == 1) {
      const Player winner =
          *std::ranges::find_if(order_, [&](Player p) { return contending(p); });
      award({winner}, new_result(false));
      return;
    }
  } else if (action == kCall) {
    s.chips -= to_call;
    s.committed += to_call;
    events_.push_back(to_call > 0 ? Event{Event::Type::kCall, current_, to_call}
                                  : Event{Event::Type::kCheck, current_});
  } else {
    const int k = action - kBet + 1;
    s.chips -= to_call + k;
    s.committed += to_call + k;
    bet_level_ += k;
    events_.push_back({to_call > 0 ? Event::Type::kRaise : Event::Type::kBet, current_, k,
                       bet_level_});
    for (Player p = 0; p < config_.num_players; ++p) {
      to_act_[p] = (p != current_ && contending(p)) ? 1 : 0;
    }
  }

  const Player next = next_in_order(current_, true, [&](Player p) { return to_act_[p] != 0; });
  if (next >= 0) {
    current_ = next;
  } else {
    finish_betting();
  }
}

void HitStayState::finish_betting() {
  if (phase_ == Phase::kBet1) {
    begin_draw();
  } else {
    showdown();
  }
}

void HitStayState::begin_draw() {
  phase_ = Phase::kDraw;
  current_ = *std::ranges::find_if(order_, [&](Player p) { return contending(p); });
}

void HitStayState::apply_draw(Action action) {
  if (action == kHit) {
    phase_ = Phase::kDrawCard;  // the same player acts again after the card
    return;
  }
  seats_[current_].stayed = true;
  events_.push_back({Event::Type::kStay, current_});
  const Player next = next_in_order(current_, false, [&](Player p) { return contending(p); });
  if (next >= 0) {
    current_ = next;
  } else {
    begin_betting(Phase::kBet2);
  }
}

HandResult HitStayState::new_result(bool showdown) const {
  HandResult r;
  r.hand = hand_;
  r.limit = limit_;
  r.showdown = showdown;
  r.chip_change.assign(config_.num_players, 0);
  r.cards.assign(config_.num_players, {});
  r.sums.assign(config_.num_players, std::nullopt);
  return r;
}

void HitStayState::showdown() {
  HandResult result = new_result(true);
  int best = INT_MIN;
  for (Player p : order_) {
    if (!contending(p)) continue;
    const Seat& s = seats_[p];
    std::vector<int> cards = s.hole;
    cards.insert(cards.end(), s.up.begin(), s.up.end());
    const int sum = sum_of(cards);
    result.cards[p] = std::move(cards);
    result.sums[p] = sum;
    if (sum <= limit_) best = std::max(best, sum);
  }
  // Closest to the limit without going over wins; if everyone is over, all split.
  std::vector<Player> winners;
  for (Player p : order_) {
    if (result.sums[p] && (best == INT_MIN || *result.sums[p] == best)) winners.push_back(p);
  }
  award(winners, std::move(result));
}

void HitStayState::award(const std::vector<Player>& winners, HandResult result) {
  const int pot = this->pot();
  const int count = static_cast<int>(winners.size());
  // Winners are in hand order, so odd chips go to those nearest the starter.
  for (int i = 0; i < count; ++i) {
    const int share = pot / count + (i < pot % count ? 1 : 0);
    seats_[winners[i]].chips += share;
    result.chip_change[winners[i]] += share;
  }
  for (Player p = 0; p < config_.num_players; ++p) {
    result.chip_change[p] -= seats_[p].committed;
    seats_[p].committed = 0;
    seats_[p].alive = seats_[p].chips > 0;
  }
  result.pot = pot;
  result.winners = winners;
  last_result_ = std::move(result);

  const int alive = static_cast<int>(std::ranges::count_if(seats_, &Seat::alive));
  const bool out_of_hands = config_.max_hands > 0 && hand_ - first_hand_ + 1 >= config_.max_hands;
  if (alive <= 1 || out_of_hands) {
    phase_ = Phase::kGameOver;
    current_ = kTerminalPlayer;
  } else if (count == 1) {
    starter_ = winners.front();
    start_hand();
  } else {
    tie_winners_ = winners;
    phase_ = Phase::kTieBreak;
  }
}

// ---------------------------------------------------------------------------
// HitStayState: what players see

View HitStayState::view(Player viewer) const {
  if (viewer < 0 || viewer >= config_.num_players) {
    throw std::out_of_range(std::format("hit_stay: no player {}", viewer));
  }
  View v;
  v.viewer = viewer;
  v.phase = phase_;
  v.current = current_player();
  v.starter = starter_;
  v.hand = hand_;
  v.ante = ante_;
  v.cap = cap_;
  v.limit = limit_;
  v.pot = pot();
  v.bet_level = bet_level_;
  v.to_call = contending(viewer) ? bet_level_ - seats_[viewer].committed : 0;
  v.next_ante = scheduled_ante(hand_ + 1);
  const Seat& own = seats_[viewer];
  v.hole = own.hole;
  if (own.pending_reveal >= 0) v.pending_reveal = own.pending_reveal;

  v.unseen = kKindCopies;
  for (int card : own.hole) --v.unseen[kind_of(card)];
  for (const Seat& s : seats_) {
    v.seats.push_back({s.chips, s.committed, s.alive, s.in_hand, s.folded, s.stayed,
                       static_cast<int>(s.hole.size()), s.up});
    for (int card : s.up) --v.unseen[kind_of(card)];
  }
  v.events = events_;
  return v;
}

std::string HitStayState::format_view(const View& v, bool with_events) const {
  std::string out = std::format("P{} | hand {} | {} | ante {} cap {} limit {} | pot {} bet {}\n",
                                v.viewer, v.hand, phase_name(v.phase), v.ante, v.cap,
                                v.limit > 0 ? std::to_string(v.limit) : "?", v.pot, v.bet_level);
  for (Player p = 0; p < static_cast<int>(v.seats.size()); ++p) {
    const SeatView& s = v.seats[p];
    out += std::format("{}P{}: chips {} in {} up {} hidden {}", p == v.current ? '>' : ' ', p,
                       s.chips, s.committed, cards_string(s.face_up), s.hidden_count);
    if (!s.alive && !s.in_hand) out += " out";
    if (s.folded) out += " folded";
    if (s.stayed) out += " stayed";
    if (p == v.starter) out += " starter";
    out += '\n';
  }
  out += std::format("hole {}", cards_string(v.hole));
  if (v.pending_reveal) out += std::format(" showing {}", v.hole[*v.pending_reveal]);
  out += std::format(" sum {} to call {}", v.own_sum(), v.to_call);
  if (with_events) {
    out += "\nlog:";
    for (const Event& e : v.events) out += " " + hit_stay::to_string(e) + ";";
  }
  return out;
}

std::string HitStayState::observation_string(Player player) const {
  return format_view(view(player), false);
}

std::string HitStayState::information_state_string(Player player) const {
  return format_view(view(player), true);
}

void HitStayState::write_observation_tensor(Player player, std::span<float> out) const {
  const int size = static_cast<int>(game().observation_size());
  if (static_cast<int>(out.size()) != size) {
    throw std::invalid_argument(
        std::format("hit_stay: observation needs {} floats, got {}", size, out.size()));
  }
  const View v = view(player);
  const auto total = static_cast<float>(total_chips_);
  std::ranges::fill(out, 0.0f);
  int i = 0;

  out[i + static_cast<int>(v.phase)] = 1.0f;
  i += kNumPhases;
  if (v.limit > 0) out[i + v.limit - kMinLimit] = 1.0f;
  i += kDieSides;
  for (int chips : {v.ante, v.cap, v.pot, v.bet_level, v.to_call,
                    std::min(v.next_ante, total_chips_)}) {
    out[i++] = static_cast<float>(chips) / total;
  }
  for (int card : v.hole) out[i + kind_of(card)] += 1.0f;
  i += kNumKinds;
  if (v.pending_reveal) out[i + kind_of(v.hole[*v.pending_reveal])] = 1.0f;
  i += kNumKinds;
  out[i++] = static_cast<float>(v.own_sum()) / kMaxLimit;
  for (int k = 0; k < kNumKinds; ++k) {
    out[i++] = static_cast<float>(v.unseen[k]) / static_cast<float>(kKindCopies[k]);
  }

  const int n = config_.num_players;
  for (int r = 0; r < n; ++r) {
    const Player p = (player + r) % n;
    const SeatView& s = v.seats[p];
    out[i++] = s.alive ? 1.0f : 0.0f;
    out[i++] = s.in_hand ? 1.0f : 0.0f;
    out[i++] = s.folded ? 1.0f : 0.0f;
    out[i++] = s.stayed ? 1.0f : 0.0f;
    out[i++] = p == v.current ? 1.0f : 0.0f;
    out[i++] = p == v.starter ? 1.0f : 0.0f;
    out[i++] = static_cast<float>(s.chips) / total;
    out[i++] = static_cast<float>(s.committed) / total;
    for (int card : s.face_up) out[i + kind_of(card)] += 1.0f;
    i += kNumKinds;
    out[i++] = static_cast<float>(s.hidden_count) / kHoleCards;
    out[i++] = static_cast<float>(sum_of(s.face_up)) / kMaxLimit;
  }
}

std::string HitStayState::action_to_string(Player player, Action action) const {
  if (player == kChancePlayer) {
    switch (phase_) {
      case Phase::kChooseStarter:
      case Phase::kTieBreak:
        return std::format("P{} starts", action);
      case Phase::kDeal:
        return std::format("deal {} to P{}", kKindValue.at(action),
                           order_[dealt_ % static_cast<int>(order_.size())]);
      case Phase::kRollLimit:
        return std::format("limit {}", kMinLimit + action);
      case Phase::kDrawCard:
        return std::format("P{} draws {}", current_, kKindValue.at(action));
      default:
        return std::format("chance {}", action);
    }
  }
  const bool acting = player == current_ && is_betting(phase_);
  const int to_call = acting ? bet_level_ - seats_[player].committed : -1;
  if (action >= kReveal && action < kFold) return std::format("reveal #{}", action - kReveal);
  if (action == kFold) return "fold";
  if (action == kCall) {
    if (to_call > 0) return std::format("call {}", to_call);
    return to_call == 0 ? "check" : "check/call";
  }
  if (action == kHit) return "hit";
  if (action == kStay) return "stay";
  const int k = action - kBet + 1;
  if (to_call > 0) return std::format("raise {}", k);
  if (to_call == 0) return std::format("bet {}", k);
  return std::format("bet/raise {}", k);
}

std::string HitStayState::to_string() const {
  std::string out = std::format("hand {} | {} | ante {} cap {} limit {} | pot {} bet {}\n", hand_,
                                phase_name(phase_), ante_, cap_, limit_, pot(), bet_level_);
  for (Player p = 0; p < config_.num_players; ++p) {
    const Seat& s = seats_[p];
    out += std::format("{}P{}: chips {} in {} hole {} up {}",
                       p == current_player() ? '>' : ' ', p, s.chips, s.committed,
                       cards_string(s.hole), cards_string(s.up));
    if (s.pending_reveal >= 0) out += std::format(" showing #{}", s.pending_reveal);
    if (!s.alive && !s.in_hand) out += " out";
    if (s.folded) out += " folded";
    if (s.stayed) out += " stayed";
    if (p == starter_) out += " starter";
    out += '\n';
  }
  out += "deck";
  for (int k = 0; k < kNumKinds; ++k) out += std::format(" {}x{}", kKindValue[k], deck_[k]);
  return out;
}

std::unique_ptr<State> HitStayState::clone() const { return std::make_unique<HitStayState>(*this); }

std::unique_ptr<State> HitStayState::resample_from_infostate(Player player, Rng& rng) const {
  if (player < 0 || player >= config_.num_players) {
    throw std::out_of_range(std::format("hit_stay: no player {}", player));
  }
  auto copy = std::make_unique<HitStayState>(*this);
  // Cards `player` cannot see: the deck plus everyone else's face-down cards.
  std::array<int, kNumKinds> pool = kKindCopies;
  for (int card : seats_[player].hole) --pool[kind_of(card)];
  for (const Seat& s : seats_) {
    for (int card : s.up) --pool[kind_of(card)];
  }
  std::array<double, kNumKinds> weights{};
  for (Player p = 0; p < config_.num_players; ++p) {
    if (p == player) continue;
    Seat& seat = copy->seats_[p];
    for (int& card : seat.hole) {
      for (int k = 0; k < kNumKinds; ++k) weights[k] = pool[k];
      const auto kind = static_cast<int>(rng.sample_weighted(weights));
      --pool[kind];
      card = kKindValue[kind];
    }
    std::ranges::sort(seat.hole, std::greater<>());
    // Which card another player chose to show is hidden too, so redraw it.
    if (seat.pending_reveal >= 0) {
      seat.pending_reveal = rng.uniform_int(0, static_cast<int>(seat.hole.size()) - 1);
    }
  }
  copy->deck_ = pool;
  return copy;
}

}  // namespace rlcg::hit_stay
