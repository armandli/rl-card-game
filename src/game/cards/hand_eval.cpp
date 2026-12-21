#include "game/cards/hand_eval.h"

#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace rlcg::cards {
namespace {

// Packs a category and up to five tie-break ranks, most significant first.
class ValueBuilder {
 public:
  explicit ValueBuilder(HandCategory category) : value_(static_cast<HandValue>(category) << 20) {}
  ValueBuilder& add(int rank) {
    value_ |= static_cast<HandValue>(rank) << (16 - 4 * used_++);
    return *this;
  }
  HandValue value() const { return value_; }

 private:
  HandValue value_;
  int used_ = 0;
};

// Top rank of the best straight in a 13-bit rank mask, or -1.
int straight_top(unsigned mask) {
  // Bit 0 is the ace played low, bit r + 1 is rank r.
  const unsigned ext = (mask << 1) | ((mask >> kAce) & 1u);
  for (int top = kNumRanks; top >= 4; --top) {
    const unsigned run = 0x1Fu << (top - 4);
    if ((ext & run) == run) return top - 1;
  }
  return -1;
}

// Adds the `count` highest ranks in `mask` to the value.
void add_highest(ValueBuilder& builder, unsigned mask, int count) {
  for (int r = kAce; r >= 0 && count > 0; --r) {
    if ((mask >> r) & 1u) {
      builder.add(r);
      --count;
    }
  }
}

}  // namespace

std::string_view category_name(HandCategory category) {
  switch (category) {
    case HandCategory::kHighCard: return "high card";
    case HandCategory::kPair: return "pair";
    case HandCategory::kTwoPair: return "two pair";
    case HandCategory::kThreeOfAKind: return "three of a kind";
    case HandCategory::kStraight: return "straight";
    case HandCategory::kFlush: return "flush";
    case HandCategory::kFullHouse: return "full house";
    case HandCategory::kFourOfAKind: return "four of a kind";
    case HandCategory::kStraightFlush: return "straight flush";
  }
  return "?";
}

HandValue evaluate_hand(std::span<const Card> cards) {
  if (cards.size() < 5 || cards.size() > 7) {
    throw std::invalid_argument("evaluate_hand: needs 5 to 7 cards");
  }
  std::array<int, kNumRanks> count{};
  std::array<unsigned, kNumSuits> suit_mask{};
  unsigned rank_mask = 0;
  for (Card c : cards) {
    ++count[rank_of(c)];
    suit_mask[suit_of(c)] |= 1u << rank_of(c);
    rank_mask |= 1u << rank_of(c);
  }

  // Highest ranks appearing four, three and two times.
  int quad = -1;
  int trip = -1;
  int second_trip = -1;
  int pair = -1;
  int second_pair = -1;
  for (int r = kAce; r >= 0; --r) {
    if (count[r] == 4 && quad < 0) {
      quad = r;
    } else if (count[r] == 3) {
      if (trip < 0) {
        trip = r;
      } else if (second_trip < 0) {
        second_trip = r;
      }
    } else if (count[r] == 2) {
      if (pair < 0) {
        pair = r;
      } else if (second_pair < 0) {
        second_pair = r;
      }
    }
  }
  unsigned flush_mask = 0;
  for (unsigned mask : suit_mask) {
    if (std::popcount(mask) >= 5) flush_mask = mask;  // at most one suit can have five
  }

  if (flush_mask != 0) {
    if (const int top = straight_top(flush_mask); top >= 0) {
      return ValueBuilder(HandCategory::kStraightFlush).add(top).value();
    }
  }
  if (quad >= 0) {
    ValueBuilder b(HandCategory::kFourOfAKind);
    b.add(quad);
    add_highest(b, rank_mask & ~(1u << quad), 1);
    return b.value();
  }
  if (trip >= 0 && (second_trip >= 0 || pair >= 0)) {
    return ValueBuilder(HandCategory::kFullHouse).add(trip).add(std::max(second_trip, pair)).value();
  }
  if (flush_mask != 0) {
    ValueBuilder b(HandCategory::kFlush);
    add_highest(b, flush_mask, 5);
    return b.value();
  }
  if (const int top = straight_top(rank_mask); top >= 0) {
    return ValueBuilder(HandCategory::kStraight).add(top).value();
  }
  if (trip >= 0) {
    ValueBuilder b(HandCategory::kThreeOfAKind);
    b.add(trip);
    add_highest(b, rank_mask & ~(1u << trip), 2);
    return b.value();
  }
  if (second_pair >= 0) {
    ValueBuilder b(HandCategory::kTwoPair);
    b.add(pair).add(second_pair);
    add_highest(b, rank_mask & ~(1u << pair) & ~(1u << second_pair), 1);
    return b.value();
  }
  if (pair >= 0) {
    ValueBuilder b(HandCategory::kPair);
    b.add(pair);
    add_highest(b, rank_mask & ~(1u << pair), 3);
    return b.value();
  }
  ValueBuilder b(HandCategory::kHighCard);
  add_highest(b, rank_mask, 5);
  return b.value();
}

}  // namespace rlcg::cards
