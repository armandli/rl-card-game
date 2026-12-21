// Plays Scotland Yard between built-in agents and reports results, or lets a person
// play Mr. X or a detective in the terminal.
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <memory>
#include <print>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>

#include "game/core/agent.h"
#include "game/core/play.h"
#include "game/scotland_yard/agents.h"
#include "game/scotland_yard/scotland_yard.h"

namespace {

using namespace rlcg;
namespace sy = rlcg::scotland_yard;

std::unique_ptr<Agent> make_agent(const std::string& name) {
  if (name == "random") return std::make_unique<RandomAgent>();
  if (name == "evasive") return std::make_unique<sy::EvasiveMrX>();
  if (name == "greedy") return std::make_unique<sy::GreedyDetective>();
  throw std::invalid_argument(std::format("unknown agent '{}'", name));
}

// Asks a person for moves, showing only what their seat can see.
class HumanAgent final : public Agent {
 public:
  std::string name() const override { return "human"; }

  Action select_action(const State& state, Rng& /*rng*/) override {
    const Player me = state.current_player();
    const std::vector<Action> legal = state.legal_actions();
    std::println("\n{}", state.information_state_string(me));
    std::string options;
    for (Action a : legal) options += std::format(" {} |", state.action_to_string(me, a));
    options.pop_back();
    std::println("legal:{}", options);
    while (true) {
      std::print("t|b|u|x STATION (taxi, bus, underground, black){}> ",
                 std::ranges::binary_search(legal, sy::kDoubleMove) ? " or d for a double move" : "");
      std::string line;
      if (!std::getline(std::cin, line)) throw std::runtime_error("input closed");
      std::istringstream in(line);
      char kind = 0;
      int station = 0;
      in >> kind >> station;
      Action action = -1;
      if (kind == 'd') {
        action = sy::kDoubleMove;
      } else if (const auto pos = std::string_view("tbux").find(kind); pos != std::string_view::npos) {
        action = sy::move_action(static_cast<sy::Ticket>(pos), station);
      }
      if (std::ranges::binary_search(legal, action)) return action;
      std::println("not a legal move");
    }
  }
};

}  // namespace

int main(int argc, char** argv) {
  int games = 200;
  sy::Config config;
  std::string mrx_agent = "evasive";
  std::string detective_agent = "greedy";
  std::uint64_t seed = std::random_device{}();
  bool verbose = false;
  int human = -1;

  CLI::App app{"Play Scotland Yard between agents, or play against them", "scotland_yard_sim"};
  app.add_option("-n,--games", games, "number of games")->check(CLI::PositiveNumber)->capture_default_str();
  app.add_option("-d,--detectives", config.num_detectives, "number of detectives")
      ->check(CLI::Range(sy::kMinDetectives, sy::kMaxDetectives))
      ->capture_default_str();
  app.add_option("--max-moves", config.max_moves, "length of Mr. X's travel log (22 or 24)")
      ->check(CLI::Range(1, 100))
      ->capture_default_str();
  app.add_option("-x,--mrx", mrx_agent, "Mr. X's agent")
      ->check(CLI::IsMember({"random", "evasive"}))
      ->capture_default_str();
  app.add_option("-a,--detective-agent", detective_agent, "the detectives' agent")
      ->check(CLI::IsMember({"random", "greedy"}))
      ->capture_default_str();
  app.add_option("-s,--seed", seed, "random seed (default: random)");
  auto* verbose_flag = app.add_flag("-v,--verbose", verbose, "print every move, Mr. X's included");
  app.add_option("--human", human, "play this seat yourself: 0 is Mr. X, 1.. the detectives")
      ->check(CLI::Range(0, sy::kMaxDetectives))
      ->excludes(verbose_flag);
  CLI11_PARSE(app, argc, argv);

  try {
    if (human > config.num_detectives) throw std::invalid_argument("--human seat is not in the game");
    const auto game = std::make_shared<sy::ScotlandYardGame>(config);
    std::vector<std::unique_ptr<Agent>> owned;
    std::vector<Agent*> agents;
    for (Player p = 0; p < game->num_players(); ++p) {
      if (p == human) {
        owned.push_back(std::make_unique<HumanAgent>());
      } else {
        owned.push_back(make_agent(p == sy::kMrX ? mrx_agent : detective_agent));
      }
      agents.push_back(owned.back().get());
    }

    std::println("scotland_yard: {} games, {} detectives, {} moves, seed {}", games,
                 config.num_detectives, config.max_moves, seed);
    Rng rng(seed);
    MatchStats results;
    int mrx_wins = 0;
    double total_moves = 0.0;
    for (int g = 0; g < games; ++g) {
      auto state = game->new_initial_state();
      auto& sys = static_cast<sy::ScotlandYardState&>(*state);
      MoveObserver observer;
      if (verbose) {
        std::println("game {}", g + 1);
        observer = [&](const State& s, Player player, Action action) {
          const std::string who = player == kChancePlayer ? "chance"
                                  : player == sy::kMrX    ? "X"
                                                          : std::format("D{}", player);
          std::println("  [move {}] {}: {}", sys.moves_made(), who, s.action_to_string(player, action));
        };
      }
      const EpisodeStats stats = play_episode(*state, agents, rng, observer);
      if (verbose || human >= 0) {
        std::println("{} wins after {} moves; X was at {}",
                     *sys.winner_side() == sy::kMrX ? "Mr. X" : "the detectives", sys.moves_made(),
                     sys.position(sy::kMrX));
      }
      results.add(stats);
      mrx_wins += *sys.winner_side() == sy::kMrX ? 1 : 0;
      total_moves += sys.moves_made();
    }
    std::println("{}\nMr. X won {:.1f}% | avg Mr. X moves per game {:.1f}", results.to_string(agents),
                 100.0 * mrx_wins / games, total_moves / games);
    return 0;
  } catch (const std::exception& e) {
    std::println(stderr, "scotland_yard_sim: {}", e.what());
    return 1;
  }
}
