// Plays Hit,Stay games between built-in agents and reports results, or lets a
// person play one seat in the terminal.
#include <algorithm>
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
#include "game/hit_stay/agents.h"
#include "game/hit_stay/hit_stay.h"

namespace {

using namespace rlcg;
namespace hs = rlcg::hit_stay;

std::unique_ptr<Agent> make_agent(const std::string& name) {
  if (name == "random") return std::make_unique<RandomAgent>();
  if (name == "threshold") return std::make_unique<hs::ThresholdAgent>();
  throw std::invalid_argument(std::format("unknown agent '{}'", name));
}

// Prints each finished hand once.
class ResultPrinter {
 public:
  void update(const hs::HitStayState& state) {
    const auto& result = state.last_hand_result();
    if (result && result->hand != printed_) {
      std::println("  {}", hs::to_string(*result));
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
    const auto& hs_state = dynamic_cast<const hs::HitStayState&>(state);
    results_.update(hs_state);
    const Player me = state.current_player();
    const hs::View v = hs_state.view(me);
    const std::vector<Action> legal = state.legal_actions();
    std::println("\n{}", state.information_state_string(me));

    std::string prompt;
    switch (v.phase) {
      case hs::Phase::kReveal:
        for (Action a : legal) prompt += std::format("{} show {} | ", a - hs::kReveal, v.hole[a - hs::kReveal]);
        break;
      case hs::Phase::kDraw:
        prompt = std::ranges::binary_search(legal, hs::kHit) ? "h hit | s stay | " : "s stay | ";
        break;
      default:
        if (v.to_call > 0) prompt += std::format("f fold | c call {} | ", v.to_call);
        else prompt += "c check | ";
        if (v.max_raise() > 0) {
          prompt += std::format("{} K (1..{}) | ", v.to_call > 0 ? "r raise" : "b bet", v.max_raise());
        }
    }
    prompt.resize(prompt.size() - 3);

    while (true) {
      std::print("{}> ", prompt);
      std::string line;
      if (!std::getline(std::cin, line)) throw std::runtime_error("input closed");
      const Action action = parse(line, v);
      if (std::ranges::binary_search(legal, action)) return action;
      std::println("not a legal move");
    }
  }

  void finish(const hs::HitStayState& state) { results_.update(state); }

 private:
  static Action parse(const std::string& line, const hs::View& v) {
    if (line.empty()) return -1;
    const char c = line.front();
    try {
      if (v.phase == hs::Phase::kReveal) return hs::kReveal + std::stoi(line);
      if (c == 'f') return hs::kFold;
      if (c == 'c') return hs::kCall;
      if (c == 'h') return hs::kHit;
      if (c == 's') return hs::kStay;
      if (c == 'b' || c == 'r') return hs::kBet + std::stoi(line.substr(1)) - 1;
    } catch (const std::exception&) {
    }
    return -1;
  }

  ResultPrinter results_;
};

}  // namespace

int main(int argc, char** argv) {
  int games = 100;
  hs::Config config;
  std::vector<std::string> agent_names{"threshold", "random"};
  std::uint64_t seed = std::random_device{}();
  bool verbose = false;
  int human = -1;

  CLI::App app{"Play Hit,Stay games between agents, or play against them", "hit_stay_sim"};
  app.add_option("-n,--games", games, "number of games")->check(CLI::PositiveNumber)->capture_default_str();
  app.add_option("-p,--players", config.num_players, "players per game")
      ->check(CLI::Range(hs::kMinPlayers, hs::kMaxPlayers))
      ->capture_default_str();
  app.add_option("-c,--chips", config.starting_chips, "starting chips per player")
      ->check(CLI::Range(hs::kMinStartingChips, 1'000'000))
      ->capture_default_str();
  app.add_option("--max-hands", config.max_hands, "end a game after this many hands (0: no limit)")
      ->check(CLI::NonNegativeNumber)
      ->capture_default_str();
  app.add_option("-a,--agents", agent_names, "agents by seat, repeated to fill the table")
      ->delimiter(',')
      ->check(CLI::IsMember({"random", "threshold"}))
      ->capture_default_str();
  app.add_option("-s,--seed", seed, "random seed (default: random)");
  auto* verbose_flag = app.add_flag("-v,--verbose", verbose, "print every move, hidden cards included");
  app.add_option("--human", human, "play this seat yourself")
      ->check(CLI::Range(0, hs::kMaxPlayers - 1))
      ->excludes(verbose_flag);
  CLI11_PARSE(app, argc, argv);

  try {
    if (human >= config.num_players) throw std::invalid_argument("--human seat is not at the table");
    const auto game = std::make_shared<hs::HitStayGame>(config);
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

    std::println("hit_stay: {} games, {} players, {} chips, seed {}", games, config.num_players,
                 config.starting_chips, seed);
    Rng rng(seed);
    std::vector<double> wins(config.num_players, 0.0);
    std::vector<double> total_return(config.num_players, 0.0);
    double total_hands = 0.0;
    double total_moves = 0.0;

    for (int g = 0; g < games; ++g) {
      auto state = game->new_state(std::vector<int>(config.num_players, config.starting_chips));
      ResultPrinter printer;
      MoveObserver observer;
      if (verbose) {
        std::println("game {}", g + 1);
        observer = [&](const State& s, Player player, Action action) {
          const auto& hs_state = dynamic_cast<const hs::HitStayState&>(s);
          printer.update(hs_state);
          const std::string who = player == kChancePlayer ? "chance" : std::format("P{}", player);
          std::println("  [hand {}] {}: {}", hs_state.hand(), who, s.action_to_string(player, action));
        };
      }
      const EpisodeStats stats = play_episode(*state, agents, rng, observer);
      if (verbose) printer.update(*state);
      if (human_agent != nullptr) {
        human_agent->finish(*state);
        std::println("\ngame over after {} hands: {}", state->hand(), state->to_string());
      }

      double best = stats.returns.front();
      for (double r : stats.returns) best = std::max(best, r);
      const auto winners = std::ranges::count(stats.returns, best);
      for (int p = 0; p < config.num_players; ++p) {
        total_return[p] += stats.returns[p];
        if (stats.returns[p] == best) wins[p] += 1.0 / static_cast<double>(winners);
      }
      total_hands += state->hand();
      total_moves += stats.player_moves;
    }

    std::println("{:<6}{:<12}{:>8}{:>12}", "seat", "agent", "wins", "avg return");
    for (int p = 0; p < config.num_players; ++p) {
      std::println("P{:<5}{:<12}{:>7.1f}%{:>+12.2f}", p, agents[p]->name(), 100.0 * wins[p] / games,
                   total_return[p] / games);
    }
    std::println("avg hands per game {:.1f}, avg decisions per game {:.1f}", total_hands / games,
                 total_moves / games);
    return 0;
  } catch (const std::exception& e) {
    std::println(stderr, "hit_stay_sim: {}", e.what());
    return 1;
  }
}
