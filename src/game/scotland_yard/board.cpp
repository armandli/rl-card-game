#include "game/scotland_yard/board.h"

#include <algorithm>
#include <deque>
#include <stdexcept>

#include "game/scotland_yard/board_data.h"

namespace rlcg::scotland_yard {

std::string_view ticket_name(Ticket ticket) {
  switch (ticket) {
    case Ticket::kTaxi: return "taxi";
    case Ticket::kBus: return "bus";
    case Ticket::kUnderground: return "underground";
    case Ticket::kBlack: return "black";
    case Ticket::kDouble: return "double";
  }
  return "?";
}

const Board& Board::standard() {
  static const Board board;
  return board;
}

Board::Board() : distance_(kStationSlots * kStationSlots, UINT8_MAX) {
  const auto add = [&](Transport transport, std::span<const data::Link> links) {
    for (const auto& [a, b] : links) {
      links_[a][static_cast<int>(transport)].push_back(b);
      links_[b][static_cast<int>(transport)].push_back(a);
    }
  };
  add(Transport::kTaxi, data::kTaxiLinks);
  add(Transport::kBus, data::kBusLinks);
  add(Transport::kUnderground, data::kUndergroundLinks);
  add(Transport::kFerry, data::kFerryLinks);
  for (auto& station : links_) {
    for (auto& list : station) std::ranges::sort(list);
  }

  // Breadth-first search from every station over the detectives' transports.
  for (int from = 1; from <= kNumStations; ++from) {
    std::uint8_t* row = &distance_[from * kStationSlots];
    row[from] = 0;
    std::deque<int> queue{from};
    while (!queue.empty()) {
      const int at = queue.front();
      queue.pop_front();
      for (int t = 0; t < static_cast<int>(Transport::kFerry); ++t) {
        for (int next : links_[at][t]) {
          if (row[next] != UINT8_MAX) continue;
          row[next] = row[at] + 1;
          queue.push_back(next);
        }
      }
    }
  }
}

std::span<const int> Board::neighbors(int station, Transport transport) const {
  if (station < 1 || station > kNumStations) throw std::out_of_range("scotland_yard: no such station");
  return links_[station][static_cast<int>(transport)];
}

std::vector<int> Board::destinations(int station, Ticket ticket) const {
  switch (ticket) {
    case Ticket::kTaxi:
    case Ticket::kBus:
    case Ticket::kUnderground: {
      const auto list = neighbors(station, static_cast<Transport>(ticket));
      return {list.begin(), list.end()};
    }
    case Ticket::kBlack: {
      std::vector<int> all;
      for (int t = 0; t < kNumTransports; ++t) {
        const auto list = neighbors(station, static_cast<Transport>(t));
        all.insert(all.end(), list.begin(), list.end());
      }
      std::ranges::sort(all);
      all.erase(std::ranges::unique(all).begin(), all.end());
      return all;
    }
    case Ticket::kDouble:
      break;
  }
  throw std::invalid_argument("scotland_yard: a double-move ticket is not a move");
}

}  // namespace rlcg::scotland_yard
