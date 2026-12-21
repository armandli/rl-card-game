#include "game/core/registry.h"

#include <algorithm>
#include <format>
#include <initializer_list>
#include <stdexcept>
#include <utility>

#include "game/hit_stay/hit_stay.h"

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

using Factory = std::shared_ptr<const Game> (*)(const GameParams&);

// Add new games here.
constexpr std::pair<std::string_view, Factory> kGames[] = {
    {"hit_stay", &make_hit_stay},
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
