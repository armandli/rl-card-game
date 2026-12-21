#pragma once

// The standard 52-card deck, shared by poker-style games.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace rlcg::cards {

// A card is rank * 4 + suit: rank 0 is a two and 12 an ace; suits are c, d, h, s.
using Card = int;
inline constexpr int kNumCards = 52;
inline constexpr int kNumRanks = 13;
inline constexpr int kNumSuits = 4;
inline constexpr int kAce = 12;

constexpr int rank_of(Card c) { return c / kNumSuits; }
constexpr int suit_of(Card c) { return c % kNumSuits; }
constexpr Card make_card(int rank, int suit) { return rank * kNumSuits + suit; }

// "As", "Td", "2c".
std::string card_to_string(Card c);
std::string cards_to_string(std::span<const Card> cards);
// Parses "As" or "as"; nullopt if malformed.
std::optional<Card> parse_card(std::string_view text);

// A set of cards as a 52-bit mask, for tracking what has been dealt.
class CardSet {
 public:
  bool contains(Card c) const { return (bits_ >> c) & 1u; }
  void insert(Card c) { bits_ |= std::uint64_t{1} << c; }
  void erase(Card c) { bits_ &= ~(std::uint64_t{1} << c); }
  int size() const;
  std::uint64_t bits() const { return bits_; }

 private:
  std::uint64_t bits_ = 0;
};

}  // namespace rlcg::cards
