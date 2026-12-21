#pragma once

// Poker hand ranking for high hands: the best five cards out of five to seven.

#include <cstdint>
#include <span>
#include <string_view>

#include "game/cards/card.h"

namespace rlcg::cards {

enum class HandCategory {
  kHighCard,
  kPair,
  kTwoPair,
  kThreeOfAKind,
  kStraight,
  kFlush,
  kFullHouse,
  kFourOfAKind,
  kStraightFlush,
};
inline constexpr int kNumHandCategories = 9;
std::string_view category_name(HandCategory category);

// Strength of the best five-card hand; a higher value is a better hand and equal
// values tie. Bits 20+ hold the category, then five 4-bit ranks deciding ties.
using HandValue = std::uint32_t;

// Best hand among 5 to 7 distinct cards. Ace plays high, or low in A-2-3-4-5.
HandValue evaluate_hand(std::span<const Card> cards);

constexpr HandCategory category_of(HandValue value) {
  return static_cast<HandCategory>(value >> 20);
}

}  // namespace rlcg::cards
