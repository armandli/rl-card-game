#pragma once

// The Scotland Yard map of London: 199 stations joined by taxi, bus, underground and
// ferry links.

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace rlcg::scotland_yard {

inline constexpr int kNumStations = 199;  // numbered 1..199
inline constexpr int kStationSlots = 200;  // index 0 is unused

// Start cards: every player draws one, Mr. X first.
inline constexpr std::array<int, 18> kStartCards{13,  26,  29,  34,  50,  53,  91,  94,  103,
                                                 112, 117, 132, 138, 141, 155, 174, 197, 198};

enum class Transport { kTaxi, kBus, kUnderground, kFerry };
inline constexpr int kNumTransports = 4;

// Tickets. A black ticket moves along any link, ferries included, without showing
// which; only Mr. X has black and double-move tickets.
enum class Ticket { kTaxi, kBus, kUnderground, kBlack, kDouble };
inline constexpr int kNumTickets = 5;
inline constexpr int kNumMoveTickets = 4;  // all but kDouble
std::string_view ticket_name(Ticket ticket);

class Board {
 public:
  // The standard board, built once.
  static const Board& standard();

  // Stations one link of `transport` away from `station`, ascending.
  std::span<const int> neighbors(int station, Transport transport) const;
  // Stations reachable from `station` with one move on `ticket` (not kDouble).
  std::vector<int> destinations(int station, Ticket ticket) const;
  // Fewest moves from a to b by taxi, bus or underground (detectives' routes).
  int distance(int a, int b) const { return distance_[a * kStationSlots + b]; }

 private:
  Board();

  std::array<std::array<std::vector<int>, kNumTransports>, kStationSlots> links_;
  std::vector<std::uint8_t> distance_;
};

}  // namespace rlcg::scotland_yard
