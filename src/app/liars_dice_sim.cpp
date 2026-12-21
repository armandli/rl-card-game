// Plays Liar's dice between built-in agents and reports results, or lets a person
// play one seat in the terminal.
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
#include "game/liars_dice/agents.h"
#include "game/liars_dice/liars_dice.h"

namespace {

using namespace rlcg;
namespace ld = rlcg::liars_dice;

std::unique_ptr<Agent> make_agent(const std::string& name) {
  if (name == "random") return std::make_unique<RandomAgent>();
  if (name == "probability") return std::make_unique<ld::ProbabilityAgent>();
  throw std::invalid_argument(std::format("unknown agent '{}'", name));
}

// Prints each finished round once.
class ResultPrinter {
 public:
  void update(const ld::LiarsDiceState& state) {
    const auto& result = state.last_round();
    if (result && result->round != printed_) {
      std::println("  {}", ld::to_string(*result));
      printed_ = result->round;
    }
  }

 private:
  int printed_ = 0;
};

// Asks a person for moves, showing only what their seat can see.
class HumanAgent final : public Agent {
 public:
  std::string name() const override { return "human"; }

  Action select_action(const State& state, Rng& /*rng*/) override {
    const auto& lds = dynamic_cast<const ld::LiarsDiceState&>(state);
    const auto& game = static_cast<const ld::LiarsDiceGame&>(state.game());
    results_.update(lds);
    const Player me = state.current_player();
    const std::vector<Action> legal = state.legal_actions();
    std::println("\n{}", state.information_state_string(me));
    const bool can_call = std::ranges::binary_search(legal, game.liar_action());
    while (true) {
      std::print("Q F to bid Q dice showing F{}> ", can_call ? " | l to call liar" : "");
      std::string line;
      if (!std::getline(std::cin, line)) throw std::runtime_error("input closed");
      Action action = -1;
      if (line.starts_with('l')) {
        action = game.liar_action();
      } else {
        std::istringstream in(line);
        ld::Bid bid;
        if (in >> bid.quantity >> bid.face && bid.quantity >= 1 && bid.quantity <= game.max_dice() &&
            bid.face >= 1 && bid.face <= game.config().faces) {
          action = game.bid_action(bid);
        }
      }
      if (std::ranges::binary_search(legal, action)) return action;
      std::println("not a legal move");
    }
  }

  void finish(const ld::LiarsDiceState& state) { results_.update(state); }

 private:
  ResultPrinter results_;
};

}  // namespace

int main(int argc, char** argv) {
  int games = 1000;
  ld::Config config;
  bool no_wild = false;
  int bid_rule = 0;
  std::vector<std::string> agent_names{"probability", "random"};
  std::uint64_t seed = std::random_device{}();
  bool verbose = false;
  int human = -1;

  CLI::App app{"Play Liar's dice between agents, or play against them", "liars_dice_sim"};
  app.add_option("-n,--games", games, "number of games")->check(CLI::PositiveNumber)->capture_default_str();
  app.add_option("-p,--players", config.num_players, "players per game")
      ->check(CLI::Range(ld::kMinPlayers, ld::kMaxPlayers))
      ->capture_default_str();
  app.add_option("-d,--dice", config.dice_per_player, "dice per player")
      ->check(CLI::Range(1, ld::kMaxDicePerPlayer))
      ->capture_default_str();
  app.add_option("-f,--faces", config.faces, "faces per die")
      ->check(CLI::Range(ld::kMinFaces, ld::kMaxFaces))
      ->capture_default_str();
  app.add_flag("--no-wild", no_wild, "ones count only as ones");
  app.add_option("--bid-rule", bid_rule,
                 "0: more dice or higher face; 1: more of the same face or any higher face; "
                 "2: more of the same face or as many of a higher face")
      ->check(CLI::Range(0, 2))
      ->capture_default_str();
  app.add_option("--max-rounds", config.max_rounds, "end a game after this many rounds (0: no limit)")
      ->check(CLI::NonNegativeNumber)
      ->capture_default_str();
  app.add_option("-a,--agents", agent_names, "agents by seat, repeated to fill the table")
      ->delimiter(',')
      ->check(CLI::IsMember({"random", "probability"}))
      ->capture_default_str();
  app.add_option("-s,--seed", seed, "random seed (default: random)");
  auto* verbose_flag = app.add_flag("-v,--verbose", verbose, "print every move, hidden dice included");
  app.add_option("--human", human, "play this seat yourself")
      ->check(CLI::Range(0, ld::kMaxPlayers - 1))
      ->excludes(verbose_flag);
  CLI11_PARSE(app, argc, argv);

  try {
    if (human >= config.num_players) throw std::invalid_argument("--human seat is not at the table");
    config.wild_ones = !no_wild;
    config.bid_rule = static_cast<ld::BidRule>(bid_rule);
    const auto game = std::make_shared<ld::LiarsDiceGame>(config);
    std::vector<std::unique_ptr<Agent>> owned;
    std::vector<Agent*> agents;
    HumanAgent* human_agent = nullptr;
    for (int p = 0; p < config.num_players; ++p) {
      if (p == human) {
        auto agent = std::make_unique<HumanAgent>();
        human_agent = agent.get();
        owned.push_back(std::move(agent));
      } else {
        owned.push_back(make_agent(agent_names[p % agent_names.size()]));
      }
      agents.push_back(owned.back().get());
    }

    std::println("liars_dice: {} games, {} players, {} dice of {} faces, ones {}, seed {}", games,
                 config.num_players, config.dice_per_player, config.faces,
                 config.wild_ones ? "wild" : "not wild", seed);
    Rng rng(seed);
    MatchStats results;
    double total_rounds = 0.0;
    for (int g = 0; g < games; ++g) {
      auto state = game->new_initial_state();
      auto& lds = static_cast<ld::LiarsDiceState&>(*state);
      ResultPrinter printer;
      MoveObserver observer;
      if (verbose) {
        std::println("game {}", g + 1);
        observer = [&](const State& s, Player player, Action action) {
          printer.update(lds);
          if (player == kChancePlayer && lds.phase() == ld::Phase::kRoll) return;  // dice shown at the end
          const std::string who = player == kChancePlayer ? "chance" : std::format("P{}", player);
          std::println("  [round {}] {}: {}", lds.round(), who, s.action_to_string(player, action));
        };
      }
      const EpisodeStats stats = play_episode(*state, agents, rng, observer);
      if (verbose) printer.update(lds);
      if (human_agent != nullptr) {
        human_agent->finish(lds);
        std::println("\ngame over after {} rounds:\n{}", lds.round(), lds.to_string());
      }
      results.add(stats);
      total_rounds += lds.round();
    }
    std::println("{}\navg rounds per game {:.1f}", results.to_string(agents), total_rounds / games);
    return 0;
  } catch (const std::exception& e) {
    std::println(stderr, "liars_dice_sim: {}", e.what());
    return 1;
  }
}
