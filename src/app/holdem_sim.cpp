// Plays no-limit Texas hold'em between built-in agents and reports results, or lets
// a person play one seat in the terminal.
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <memory>
#include <print>
#include <random>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>

#include "game/core/agent.h"
#include "game/core/play.h"
#include "game/holdem/agents.h"
#include "game/holdem/holdem.h"

namespace {

using namespace rlcg;
namespace he = rlcg::holdem;

std::unique_ptr<Agent> make_agent(const std::string& name) {
  if (name == "random") return std::make_unique<RandomAgent>();
  if (name == "call") return std::make_unique<he::CallAgent>();
  if (name == "equity") return std::make_unique<he::EquityAgent>();
  throw std::invalid_argument(std::format("unknown agent '{}'", name));
}

// Prints each finished hand once.
class ResultPrinter {
 public:
  void update(const he::HoldemState& state) {
    const auto& result = state.last_hand_result();
    if (result && result->hand != printed_) {
      std::println("  {}", he::to_string(*result));
      printed_ = result->hand;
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
    const auto& holdem = dynamic_cast<const he::HoldemState&>(state);
    results_.update(holdem);
    const Player me = state.current_player();
    const he::View v = holdem.view(me);
    const std::vector<Action> legal = state.legal_actions();
    std::println("\n{}", state.information_state_string(me));

    std::string prompt = v.to_call > 0 ? std::format("f fold | c call {}", v.to_call) : "c check";
    if (v.max_raise_to > 0) {
      prompt += std::format(" | r N {} to N ({}..{}) | a all-in", v.bet_level > 0 ? "raise" : "bet",
                            v.min_raise_to, v.max_raise_to);
    }
    while (true) {
      std::print("{}> ", prompt);
      std::string line;
      if (!std::getline(std::cin, line)) throw std::runtime_error("input closed");
      const std::optional<Action> action = parse(line, holdem, v);
      if (action && std::ranges::binary_search(legal, *action)) return *action;
      std::println("not a legal move");
    }
  }

  void finish(const he::HoldemState& state) { results_.update(state); }

 private:
  static std::optional<Action> parse(const std::string& line, const he::HoldemState& state,
                                     const he::View& v) {
    if (line.empty()) return std::nullopt;
    switch (line.front()) {
      case 'f': return he::kFold;
      case 'c': return he::kCheckCall;
      case 'a': return state.raise_action(v.max_raise_to);
      case 'r':
      case 'b':
        try {
          // The menu may not hold this exact size, so take the nearest one offered.
          return state.raise_action(std::stoi(line.substr(1)));
        } catch (const std::exception&) {
          return std::nullopt;
        }
      default: return std::nullopt;
    }
  }

  ResultPrinter results_;
};

}  // namespace

int main(int argc, char** argv) {
  int games = 100;
  he::Config config;
  bool exact_bets = false;
  std::vector<std::string> agent_names{"equity", "call"};
  std::uint64_t seed = std::random_device{}();
  bool verbose = false;
  int human = -1;

  CLI::App app{"Play no-limit Texas hold'em between agents, or play against them", "holdem_sim"};
  app.add_option("-n,--games", games, "number of games")->check(CLI::PositiveNumber)->capture_default_str();
  app.add_option("-p,--players", config.num_players, "players per game")
      ->check(CLI::Range(he::kMinPlayers, he::kMaxPlayers))
      ->capture_default_str();
  app.add_option("-c,--chips", config.starting_chips, "starting chips per player")
      ->check(CLI::PositiveNumber)
      ->capture_default_str();
  app.add_option("--small-blind", config.small_blind)->check(CLI::PositiveNumber)->capture_default_str();
  app.add_option("--big-blind", config.big_blind)->check(CLI::PositiveNumber)->capture_default_str();
  app.add_option("--ante", config.ante)->check(CLI::NonNegativeNumber)->capture_default_str();
  app.add_option("--blind-increase-every", config.blind_increase_every,
                 "double blinds and ante every this many hands (0: never)")
      ->check(CLI::NonNegativeNumber)
      ->capture_default_str();
  app.add_option("--max-hands", config.max_hands, "end a game after this many hands (0: no limit)")
      ->check(CLI::NonNegativeNumber)
      ->capture_default_str();
  app.add_flag("--exact-bets", exact_bets, "offer every bet size instead of the pot-fraction menu");
  app.add_option("-a,--agents", agent_names, "agents by seat, repeated to fill the table")
      ->delimiter(',')
      ->check(CLI::IsMember({"random", "call", "equity"}))
      ->capture_default_str();
  app.add_option("-s,--seed", seed, "random seed (default: random)");
  auto* verbose_flag = app.add_flag("-v,--verbose", verbose, "print every move, hidden cards included");
  app.add_option("--human", human, "play this seat yourself")
      ->check(CLI::Range(0, he::kMaxPlayers - 1))
      ->excludes(verbose_flag);
  CLI11_PARSE(app, argc, argv);

  try {
    if (human >= config.num_players) throw std::invalid_argument("--human seat is not at the table");
    config.bet_sizing = exact_bets ? he::BetSizing::kExact : he::BetSizing::kAbstract;
    const auto game = std::make_shared<he::HoldemGame>(config);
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

    std::println("holdem: {} games, {} players, {} chips, blinds {}/{}, seed {}", games,
                 config.num_players, config.starting_chips, config.small_blind, config.big_blind,
                 seed);
    Rng rng(seed);
    MatchStats results;
    double total_hands = 0.0;
    for (int g = 0; g < games; ++g) {
      auto state = game->new_state(std::vector<int>(config.num_players, config.starting_chips));
      ResultPrinter printer;
      MoveObserver observer;
      if (verbose) {
        std::println("game {}", g + 1);
        observer = [&](const State& s, Player player, Action action) {
          const auto& holdem = dynamic_cast<const he::HoldemState&>(s);
          printer.update(holdem);
          const std::string who = player == kChancePlayer ? "chance" : std::format("P{}", player);
          std::println("  [hand {}] {}: {}", holdem.hand(), who, s.action_to_string(player, action));
        };
      }
      const EpisodeStats stats = play_episode(*state, agents, rng, observer);
      if (verbose) printer.update(*state);
      if (human_agent != nullptr) {
        human_agent->finish(*state);
        std::println("\ngame over after {} hands:\n{}", state->hand(), state->to_string());
      }
      results.add(stats);
      total_hands += state->hand();
    }
    std::println("{}\navg hands per game {:.1f}", results.to_string(agents), total_hands / games);
    return 0;
  } catch (const std::exception& e) {
    std::println(stderr, "holdem_sim: {}", e.what());
    return 1;
  }
}
