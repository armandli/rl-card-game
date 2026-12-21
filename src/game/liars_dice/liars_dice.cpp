#include "game/liars_dice/liars_dice.h"

#include <algorithm>
#include <format>
#include <numeric>
#include <stdexcept>

namespace rlcg::liars_dice {
namespace {

std::string dice_string(std::span<const int> dice) {
  std::string out = "[";
  for (std::size_t i = 0; i < dice.size(); ++i) {
    if (i > 0) out += ' ';
    out += std::to_string(dice[i]);
  }
  return out + "]";
}

constexpr int kSeatFeatures = 5;  // dice, alive, to act, starter, last bidder

}  // namespace

std::string to_string(const Bid& bid) { return std::format("{} x {}", bid.quantity, bid.face); }

bool is_raise(BidRule rule, const Bid& previous, const Bid& next) {
  switch (rule) {
    case BidRule::kQuantityOrFace:
      return next.quantity > previous.quantity ||
             (next.quantity == previous.quantity && next.face > previous.face);
    case BidRule::kSameFaceOrHigherFace:
      return (next.face == previous.face && next.quantity > previous.quantity) ||
             next.face > previous.face;
    case BidRule::kStrict:
      return (next.face == previous.face && next.quantity > previous.quantity) ||
             (next.quantity == previous.quantity && next.face > previous.face);
  }
  return false;
}

std::string_view phase_name(Phase phase) {
  switch (phase) {
    case Phase::kChooseStarter: return "choose-starter";
    case Phase::kRoll: return "roll";
    case Phase::kBid: return "bid";
    case Phase::kGameOver: return "game-over";
  }
  return "?";
}

std::string to_string(const RoundResult& r) {
  std::string out = std::format("round {}: P{} calls P{}'s {} a lie; there are {}", r.round,
                                r.challenger, r.bidder, to_string(r.bid), r.count);
  for (std::size_t p = 0; p < r.dice.size(); ++p) {
    if (!r.dice[p].empty()) out += std::format(" | P{} {}", p, dice_string(r.dice[p]));
  }
  return out + std::format(" | P{} loses a die", r.loser);
}

int View::own_matches(const Bid& bid, bool wild_ones) const {
  return static_cast<int>(std::ranges::count_if(dice, [&](int d) {
    return d == bid.face || (wild_ones && d == 1);
  }));
}

// ---------------------------------------------------------------------------
// LiarsDiceGame

LiarsDiceGame::LiarsDiceGame(Config config) : config_(config) {
  const Config& c = config_;
  if (c.num_players < kMinPlayers || c.num_players > kMaxPlayers) {
    throw std::invalid_argument(std::format("liars_dice: players must be {}..{}, got {}",
                                            kMinPlayers, kMaxPlayers, c.num_players));
  }
  if (c.dice_per_player < 1 || c.dice_per_player > kMaxDicePerPlayer) {
    throw std::invalid_argument(
        std::format("liars_dice: dice per player must be 1..{}", kMaxDicePerPlayer));
  }
  if (c.faces < kMinFaces || c.faces > kMaxFaces) {
    throw std::invalid_argument(std::format("liars_dice: faces must be {}..{}", kMinFaces, kMaxFaces));
  }
  if (c.max_rounds < 0) throw std::invalid_argument("liars_dice: max_rounds < 0");
}

Action LiarsDiceGame::bid_action(const Bid& bid) const {
  if (bid.quantity < 1 || bid.quantity > max_dice() || bid.face < 1 || bid.face > config_.faces) {
    throw std::invalid_argument(std::format("liars_dice: no bid {}", to_string(bid)));
  }
  return (bid.quantity - 1) * config_.faces + (bid.face - 1);
}

Bid LiarsDiceGame::bid_of(Action action) const {
  if (action < 0 || action >= liar_action()) {
    throw std::invalid_argument(std::format("liars_dice: action {} is not a bid", action));
  }
  return {action / config_.faces + 1, action % config_.faces + 1};
}

int LiarsDiceGame::max_chance_outcomes() const {
  return std::max(config_.faces, config_.num_players);
}

int LiarsDiceGame::observation_size() const {
  const int f = config_.faces;
  return f        // own dice per face
         + 1      // dice in play
         + 2 + f  // current bid: made, quantity, face one-hot
         + kSeatFeatures * config_.num_players
         + liar_action();  // bids made this round
}

double LiarsDiceGame::min_return() const { return -1.0 / config_.num_players; }

double LiarsDiceGame::max_return() const { return 1.0 - 1.0 / config_.num_players; }

std::unique_ptr<State> LiarsDiceGame::new_initial_state() const {
  return new_state(std::vector<int>(config_.num_players, config_.dice_per_player));
}

std::unique_ptr<LiarsDiceState> LiarsDiceGame::new_state(std::vector<int> dice_counts,
                                                         std::optional<Player> starter) const {
  return std::make_unique<LiarsDiceState>(
      std::static_pointer_cast<const LiarsDiceGame>(shared_from_this()), std::move(dice_counts),
      starter);
}

// ---------------------------------------------------------------------------
// LiarsDiceState: setup and queries

LiarsDiceState::LiarsDiceState(std::shared_ptr<const LiarsDiceGame> game,
                               std::vector<int> dice_counts, std::optional<Player> starter)
    : State(game), config_(game->config()), dice_counts_(std::move(dice_counts)) {
  const int n = config_.num_players;
  if (static_cast<int>(dice_counts_.size()) != n) {
    throw std::invalid_argument(
        std::format("liars_dice: {} dice counts for {} players", dice_counts_.size(), n));
  }
  if (std::ranges::any_of(dice_counts_,
                          [&](int d) { return d < 0 || d > config_.dice_per_player; })) {
    throw std::invalid_argument("liars_dice: a dice count is out of range");
  }
  if (std::ranges::count_if(dice_counts_, [](int d) { return d > 0; }) < 2) {
    throw std::invalid_argument("liars_dice: fewer than 2 players have dice");
  }
  dice_.resize(n);
  if (starter) {
    if (*starter < 0 || *starter >= n || dice_counts_[*starter] == 0) {
      throw std::invalid_argument(std::format("liars_dice: starter P{} cannot play", *starter));
    }
    starter_ = *starter;
    start_round();
  }
}

const LiarsDiceGame& LiarsDiceState::ld_game() const {
  return static_cast<const LiarsDiceGame&>(game());
}

Player LiarsDiceState::current_player() const {
  switch (phase_) {
    case Phase::kBid: return current_;
    case Phase::kGameOver: return kTerminalPlayer;
    default: return kChancePlayer;
  }
}

int LiarsDiceState::total_dice() const {
  return std::accumulate(dice_counts_.begin(), dice_counts_.end(), 0);
}

int LiarsDiceState::count_matches(const Bid& bid) const {
  int count = 0;
  for (const auto& hand : dice_) {
    count += static_cast<int>(std::ranges::count_if(hand, [&](int d) {
      return d == bid.face || (config_.wild_ones && d == 1);
    }));
  }
  return count;
}

std::vector<Action> LiarsDiceState::legal_actions() const {
  std::vector<Action> actions;
  if (phase_ != Phase::kBid) return actions;
  const LiarsDiceGame& game = ld_game();
  const int max_quantity = total_dice();  // a bid above the dice in play cannot be true
  for (int q = 1; q <= max_quantity; ++q) {
    for (int f = 1; f <= config_.faces; ++f) {
      const Bid bid{q, f};
      if (bids_.empty() || is_raise(config_.bid_rule, bids_.back().bid, bid)) {
        actions.push_back(game.bid_action(bid));
      }
    }
  }
  if (!bids_.empty()) actions.push_back(game.liar_action());
  return actions;
}

std::vector<ChanceOutcome> LiarsDiceState::chance_outcomes() const {
  std::vector<ChanceOutcome> outcomes;
  if (phase_ == Phase::kChooseStarter) {
    std::vector<Player> alive;
    for (Player p = 0; p < config_.num_players; ++p) {
      if (dice_counts_[p] > 0) alive.push_back(p);
    }
    for (Player p : alive) outcomes.push_back({p, 1.0 / static_cast<double>(alive.size())});
  } else if (phase_ == Phase::kRoll) {
    for (int face = 0; face < config_.faces; ++face) outcomes.push_back({face, 1.0 / config_.faces});
  }
  return outcomes;
}

std::vector<double> LiarsDiceState::returns() const {
  const int n = config_.num_players;
  std::vector<double> out(n, 0.0);
  if (phase_ != Phase::kGameOver) return out;
  const int most = *std::ranges::max_element(dice_counts_);
  const auto winners = std::ranges::count(dice_counts_, most);
  for (Player p = 0; p < n; ++p) {
    out[p] = (dice_counts_[p] == most ? 1.0 / static_cast<double>(winners) : 0.0) - 1.0 / n;
  }
  return out;
}

// ---------------------------------------------------------------------------
// LiarsDiceState: rules

void LiarsDiceState::do_apply_action(Action action) {
  switch (phase_) {
    case Phase::kChooseStarter:
      starter_ = action;
      start_round();
      break;
    case Phase::kRoll: {
      const Player p = roll_order_[rolled_];
      dice_[p].push_back(action + 1);
      if (++rolled_ < static_cast<int>(roll_order_.size())) break;
      for (auto& hand : dice_) std::ranges::sort(hand);
      phase_ = Phase::kBid;
      current_ = starter_;
      break;
    }
    case Phase::kBid: {
      if (action == ld_game().liar_action()) {
        challenge();
        break;
      }
      bids_.push_back({current_, ld_game().bid_of(action)});
      const int n = config_.num_players;
      do {
        current_ = (current_ + 1) % n;
      } while (dice_counts_[current_] == 0);
      break;
    }
    case Phase::kGameOver:
      throw std::logic_error("liars_dice: the game is over");
  }
}

void LiarsDiceState::start_round() {
  ++round_;
  bids_.clear();
  roll_order_.clear();
  rolled_ = 0;
  for (Player p = 0; p < config_.num_players; ++p) {
    dice_[p].clear();
    roll_order_.insert(roll_order_.end(), dice_counts_[p], p);
  }
  phase_ = Phase::kRoll;
}

void LiarsDiceState::challenge() {
  RoundResult r;
  r.round = round_;
  r.challenger = current_;
  r.bidder = bids_.back().player;
  r.bid = bids_.back().bid;
  r.count = count_matches(r.bid);
  r.loser = r.count >= r.bid.quantity ? r.challenger : r.bidder;
  r.dice = dice_;
  --dice_counts_[r.loser];
  last_result_ = std::move(r);
  ++rounds_played_;

  const int n = config_.num_players;
  const auto alive = std::ranges::count_if(dice_counts_, [](int d) { return d > 0; });
  if (alive <= 1 || (config_.max_rounds > 0 && rounds_played_ >= config_.max_rounds)) {
    phase_ = Phase::kGameOver;
    current_ = kTerminalPlayer;
    return;
  }
  // The loser starts the next round, or the next player if the loser is out.
  starter_ = last_result_->loser;
  while (dice_counts_[starter_] == 0) starter_ = (starter_ + 1) % n;
  start_round();
}

// ---------------------------------------------------------------------------
// LiarsDiceState: what players see

View LiarsDiceState::view(Player viewer) const {
  if (viewer < 0 || viewer >= config_.num_players) {
    throw std::out_of_range(std::format("liars_dice: no player {}", viewer));
  }
  View v;
  v.viewer = viewer;
  v.phase = phase_;
  v.current = current_player();
  v.starter = starter_;
  v.round = round_;
  v.dice_counts = dice_counts_;
  v.total_dice = total_dice();
  v.dice = dice_[viewer];
  v.bids = bids_;
  v.last_round = last_result_;
  return v;
}

std::string LiarsDiceState::format_view(const View& v, bool with_history) const {
  std::string out = std::format("P{} | round {} | {} | dice in play {}\n", v.viewer, v.round,
                                phase_name(v.phase), v.total_dice);
  for (Player p = 0; p < static_cast<int>(v.dice_counts.size()); ++p) {
    out += std::format("{}P{}: {} dice{}{}\n", p == v.current ? '>' : ' ', p, v.dice_counts[p],
                       p == v.starter ? " starter" : "", v.dice_counts[p] == 0 ? " out" : "");
  }
  out += std::format("your dice {}", dice_string(v.dice));
  if (!v.bids.empty()) out += std::format(" | bid {} by P{}", liars_dice::to_string(v.bids.back().bid), v.bids.back().player);
  if (with_history) {
    out += "\nbids:";
    for (const BidEvent& b : v.bids) out += std::format(" P{} {};", b.player, liars_dice::to_string(b.bid));
  }
  return out;
}

std::string LiarsDiceState::observation_string(Player player) const {
  return format_view(view(player), false);
}

std::string LiarsDiceState::information_state_string(Player player) const {
  return format_view(view(player), true);
}

void LiarsDiceState::write_observation_tensor(Player player, std::span<float> out) const {
  const LiarsDiceGame& game = ld_game();
  if (static_cast<int>(out.size()) != game.observation_size()) {
    throw std::invalid_argument(std::format("liars_dice: observation needs {} floats, got {}",
                                            game.observation_size(), out.size()));
  }
  const View v = view(player);
  const int f = config_.faces;
  const auto per_player = static_cast<float>(config_.dice_per_player);
  const auto max_dice = static_cast<float>(game.max_dice());
  std::ranges::fill(out, 0.0f);
  int i = 0;

  for (int d : v.dice) out[i + d - 1] += 1.0f / per_player;
  i += f;
  out[i++] = static_cast<float>(v.total_dice) / max_dice;
  if (!v.bids.empty()) {
    const Bid& bid = v.bids.back().bid;
    out[i] = 1.0f;
    out[i + 1] = static_cast<float>(bid.quantity) / max_dice;
    out[i + 2 + bid.face - 1] = 1.0f;
  }
  i += 2 + f;
  const int n = config_.num_players;
  const Player last_bidder = v.bids.empty() ? -1 : v.bids.back().player;
  for (int r = 0; r < n; ++r) {
    const Player p = (player + r) % n;
    out[i++] = static_cast<float>(v.dice_counts[p]) / per_player;
    out[i++] = v.dice_counts[p] > 0 ? 1.0f : 0.0f;
    out[i++] = p == v.current ? 1.0f : 0.0f;
    out[i++] = p == v.starter ? 1.0f : 0.0f;
    out[i++] = p == last_bidder ? 1.0f : 0.0f;
  }
  for (const BidEvent& b : v.bids) out[i + game.bid_action(b.bid)] = 1.0f;
}

std::string LiarsDiceState::action_to_string(Player player, Action action) const {
  if (player == kChancePlayer) {
    if (phase_ == Phase::kChooseStarter) return std::format("P{} starts", action);
    if (phase_ == Phase::kRoll && rolled_ < static_cast<int>(roll_order_.size())) {
      return std::format("P{} rolls {}", roll_order_[rolled_], action + 1);
    }
    return std::format("roll {}", action + 1);
  }
  if (action == ld_game().liar_action()) return "liar";
  return std::format("bid {}", liars_dice::to_string(ld_game().bid_of(action)));
}

std::string LiarsDiceState::to_string() const {
  std::string out = std::format("round {} | {}\n", round_, phase_name(phase_));
  for (Player p = 0; p < config_.num_players; ++p) {
    out += std::format("{}P{}: {}{}\n", p == current_player() ? '>' : ' ', p, dice_string(dice_[p]),
                       dice_counts_[p] == 0 ? " out" : "");
  }
  out += "bids:";
  for (const BidEvent& b : bids_) out += std::format(" P{} {};", b.player, liars_dice::to_string(b.bid));
  return out;
}

std::unique_ptr<State> LiarsDiceState::clone() const { return std::make_unique<LiarsDiceState>(*this); }

std::unique_ptr<State> LiarsDiceState::resample_from_infostate(Player player, Rng& rng) const {
  if (player < 0 || player >= config_.num_players) {
    throw std::out_of_range(std::format("liars_dice: no player {}", player));
  }
  // Dice are independent, so other hands are simply rerolled.
  auto copy = std::make_unique<LiarsDiceState>(*this);
  for (Player p = 0; p < config_.num_players; ++p) {
    if (p == player) continue;
    for (int& d : copy->dice_[p]) d = rng.uniform_int(1, config_.faces);
    if (phase_ != Phase::kRoll) std::ranges::sort(copy->dice_[p]);
  }
  return copy;
}

}  // namespace rlcg::liars_dice
