#include "game/cards/card.h"

#include <bit>
#include <cctype>
#include <stdexcept>

namespace rlcg::cards {
namespace {

constexpr std::string_view kRankChars = "23456789TJQKA";
constexpr std::string_view kSuitChars = "cdhs";

}  // namespace

std::string card_to_string(Card c) {
  if (c < 0 || c >= kNumCards) throw std::out_of_range("card_to_string: no such card");
  return {kRankChars[rank_of(c)], kSuitChars[suit_of(c)]};
}

std::string cards_to_string(std::span<const Card> cards) {
  std::string out;
  for (Card c : cards) {
    if (!out.empty()) out += ' ';
    out += card_to_string(c);
  }
  return out;
}

std::optional<Card> parse_card(std::string_view text) {
  if (text.size() != 2) return std::nullopt;
  const auto rank = kRankChars.find(static_cast<char>(std::toupper(text[0])));
  const auto suit = kSuitChars.find(static_cast<char>(std::tolower(text[1])));
  if (rank == std::string_view::npos || suit == std::string_view::npos) return std::nullopt;
  return make_card(static_cast<int>(rank), static_cast<int>(suit));
}

int CardSet::size() const { return std::popcount(bits_); }

}  // namespace rlcg::cards
