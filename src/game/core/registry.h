#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "game/core/game.h"

namespace rlcg {

// Integer settings of a game variant, e.g. {{"players", 4}}. Each game documents
// its keys; an unknown key is an error.
using GameParams = std::map<std::string, int, std::less<>>;

// Creates a registered game by name. Throws std::invalid_argument for an unknown
// name or parameter. Games are listed in registry.cpp.
std::shared_ptr<const Game> make_game(std::string_view name, const GameParams& params = {});

std::vector<std::string> registered_games();

}  // namespace rlcg
