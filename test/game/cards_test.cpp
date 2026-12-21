#include "game/cards/card.h"

#include <algorithm>
#include <array>
#include <set>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "game/cards/hand_eval.h"
#include "util/random.h"

namespace rlcg::cards {
namespace {

std::vector<Card> parse(std::string_view text) {
  std::vector<Card> out;
  for (std::size_t i = 0; i + 1 < text.size() + 1; i += 3) {
    out.push_back(*parse_card(text.substr(i, 2)));
  }
  return out;
}

HandValue eval(std::string_view text) { return evaluate_hand(parse(text)); }

TEST(Cards, ParseAndFormat) {
  EXPECT_EQ(parse_card("As"), make_card(kAce, 3));
  EXPECT_EQ(parse_card("2c"), 0);
  EXPECT_EQ(parse_card("td"), make_card(8, 1));
  EXPECT_FALSE(parse_card("1s"));
  EXPECT_FALSE(parse_card("Ax"));
  for (Card c = 0; c < kNumCards; ++c) EXPECT_EQ(parse_card(card_to_string(c)), c);
  EXPECT_EQ(cards_to_string(parse("Ah Td 2c")), "Ah Td 2c");
}

// Every five-card hand: the category counts and number of distinct values are known.
TEST(HandEval, AllFiveCardHands) {
  std::array<int, kNumHandCategories> counts{};
  std::set<HandValue> distinct;
  std::array<Card, 5> hand{};
  for (hand[0] = 0; hand[0] < kNumCards; ++hand[0]) {
    for (hand[1] = hand[0] + 1; hand[1] < kNumCards; ++hand[1]) {
      for (hand[2] = hand[1] + 1; hand[2] < kNumCards; ++hand[2]) {
        for (hand[3] = hand[2] + 1; hand[3] < kNumCards; ++hand[3]) {
          for (hand[4] = hand[3] + 1; hand[4] < kNumCards; ++hand[4]) {
            const HandValue value = evaluate_hand(hand);
            ++counts[static_cast<int>(category_of(value))];
            distinct.insert(value);
          }
        }
      }
    }
  }
  EXPECT_EQ(counts, (std::array<int, kNumHandCategories>{1302540, 1098240, 123552, 54912, 10200,
                                                          5108, 3744, 624, 40}));
  EXPECT_EQ(distinct.size(), 7462u);
}

TEST(HandEval, OrdersHands) {
  EXPECT_GT(eval("As Ks Qs Js Ts"), eval("9h 8h 7h 6h 5h"));  // royal over straight flush
  EXPECT_GT(eval("5d 4d 3d 2d Ad"), eval("Ac Ad Ah As Kc"));  // steel wheel over quads
  EXPECT_LT(eval("5c 4d 3h 2s Ac"), eval("6c 5d 4h 3s 2c"));  // the wheel is the lowest straight
  EXPECT_EQ(category_of(eval("5c 4d 3h 2s Ac")), HandCategory::kStraight);
  EXPECT_EQ(category_of(eval("Ac Kd Qh Js 2c")), HandCategory::kHighCard);  // no wrap-around
  EXPECT_GT(eval("Ac Ad Kh Ks 3c"), eval("Ac Ad Kh Ks 2c"));  // kicker decides
  EXPECT_EQ(eval("Ac Ad Kh Ks 3c"), eval("Ah As Kc Kd 3d"));  // suits do not matter
  EXPECT_GT(eval("2c 2d 2h 3s 3c"), eval("As Ks Qs Js 9s"));  // full house over flush
}

TEST(HandEval, PicksBestFiveOfSeven) {
  // Three pairs: the best two pairs and the best remaining card as kicker.
  EXPECT_EQ(eval("Ac Ad Kh Ks Qc Qd 2h"), eval("Ac Ad Kh Ks Qc"));
  // Two trips make a full house with the lower trips as the pair.
  EXPECT_EQ(eval("9c 9d 9h 5s 5c 5d 2h"), eval("9c 9d 9h 5s 5c"));
  // Flush and straight together: the flush, using its five best cards.
  EXPECT_EQ(eval("Ah 9h 7h 4h 2h 8c 6d"), eval("Ah 9h 7h 4h 2h"));
  // Quads with a pair: the best kicker, not the pair.
  EXPECT_EQ(eval("7c 7d 7h 7s 3c 3d Ks"), eval("7c 7d 7h 7s Ks"));
  // Six cards to a straight flush.
  EXPECT_EQ(eval("8s 7s 6s 5s 4s 3s Ac"), eval("8s 7s 6s 5s 4s"));
}

TEST(HandEval, SevenCardsMatchBestSubset) {
  Rng rng(17);
  std::vector<Card> deck(kNumCards);
  for (Card c = 0; c < kNumCards; ++c) deck[c] = c;
  for (int trial = 0; trial < 3000; ++trial) {
    std::ranges::shuffle(deck, rng.engine());
    const std::vector<Card> seven(deck.begin(), deck.begin() + 7);
    HandValue best = 0;
    for (int skip1 = 0; skip1 < 7; ++skip1) {
      for (int skip2 = skip1 + 1; skip2 < 7; ++skip2) {
        std::vector<Card> five;
        for (int i = 0; i < 7; ++i) {
          if (i != skip1 && i != skip2) five.push_back(seven[i]);
        }
        best = std::max(best, evaluate_hand(five));
      }
    }
    ASSERT_EQ(evaluate_hand(seven), best) << cards_to_string(seven);
  }
}

}  // namespace
}  // namespace rlcg::cards
