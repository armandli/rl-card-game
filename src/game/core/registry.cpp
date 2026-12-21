#include "game/core/registry.h"

#include <algorithm>
#include <format>
#include <initializer_list>
#include <stdexcept>
#include <utility>

#include "game/hit_stay/hit_stay.h"
#include "game/holdem/holdem.h"
#include "game/liars_dice/liars_dice.h"
#include "game/scotland_yard/scotland_yard.h"

namespace rlcg {
namespace {

// Throws unless every key in params is one of `known`.
void check_keys(std::string_view game, const GameParams& params,
                std::initializer_list<std::string_view> known) {
  for (const auto& [key, value] : params) {
    if (std::ranges::find(known, key) != known.end()) continue;
    std::string list;
    for (std::string_view k : known) list += std::format("{}{}", list.empty() ? "" : ", ", k);
    throw std::invalid_argument(
        std::format("{}: unknown parameter '{}' (known: {})", game, key, list));
  }
}

// Sets `out` to params[key] if it is there.
void read(const GameParams& params, std::string_view key, int& out) {
  if (auto it = params.find(key); it != params.end()) out = it->second;
}

std::shared_ptr<const Game> make_hit_stay(const GameParams& params) {
  check_keys("hit_stay", params, {"players", "chips", "max_hands"});
  hit_stay::Config config;
  read(params, "players", config.num_players);
  read(params, "chips", config.starting_chips);
  read(params, "max_hands", config.max_hands);
  return std::make_shared<hit_stay::HitStayGame>(config);
}

std::shared_ptr<const Game> make_holdem(const GameParams& params) {
  check_keys("holdem", params,
             {"players", "chips", "small_blind", "big_blind", "ante", "blind_increase_every",
              "max_hands", "exact_bets"});
  holdem::Config config;
  read(params, "players", config.num_players);
  read(params, "chips", config.starting_chips);
  read(params, "small_blind", config.small_blind);
  read(params, "big_blind", config.big_blind);
  read(params, "ante", config.ante);
  read(params, "blind_increase_every", config.blind_increase_every);
  read(params, "max_hands", config.max_hands);
  int exact = 0;
  read(params, "exact_bets", exact);
  config.bet_sizing = exact != 0 ? holdem::BetSizing::kExact : holdem::BetSizing::kAbstract;
  return std::make_shared<holdem::HoldemGame>(config);
}

std::shared_ptr<const Game> make_liars_dice(const GameParams& params) {
  check_keys("liars_dice", params,
             {"players", "dice", "faces", "wild_ones", "bid_rule", "max_rounds"});
  liars_dice::Config config;
  read(params, "players", config.num_players);
  read(params, "dice", config.dice_per_player);
  read(params, "faces", config.faces);
  read(params, "max_rounds", config.max_rounds);
  int wild = config.wild_ones ? 1 : 0;
  read(params, "wild_ones", wild);
  config.wild_ones = wild != 0;
  int rule = static_cast<int>(config.bid_rule);
  read(params, "bid_rule", rule);
  if (rule < 0 || rule > 2) throw std::invalid_argument("liars_dice: bid_rule must be 0, 1 or 2");
  config.bid_rule = static_cast<liars_dice::BidRule>(rule);
  return std::make_shared<liars_dice::LiarsDiceGame>(config);
}

std::shared_ptr<const Game> make_scotland_yard(const GameParams& params) {
  check_keys("scotland_yard", params, {"detectives", "max_moves"});
  scotland_yard::Config config;
  read(params, "detectives", config.num_detectives);
  read(params, "max_moves", config.max_moves);
  return std::make_shared<scotland_yard::ScotlandYardGame>(config);
}

using Factory = std::shared_ptr<const Game> (*)(const GameParams&);

// Add new games here.
constexpr std::pair<std::string_view, Factory> kGames[] = {
    {"hit_stay", &make_hit_stay},
    {"holdem", &make_holdem},
    {"liars_dice", &make_liars_dice},
    {"scotland_yard", &make_scotland_yard},
};

}  // namespace

std::shared_ptr<const Game> make_game(std::string_view name, const GameParams& params) {
  for (const auto& [game_name, factory] : kGames) {
    if (game_name == name) return factory(params);
  }
  throw std::invalid_argument(std::format("unknown game '{}'", name));
}

std::vector<std::string> registered_games() {
  std::vector<std::string> names;
  for (const auto& [name, factory] : kGames) names.emplace_back(name);
  return names;
}

}  // namespace rlcg
