#pragma once

#include "property_game/board.hpp"
#include "property_game/dice.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace property_game {

enum class DeckKind { chance, community_chest };
enum class CardEdition { original, revision_2008, latest, custom };
enum class ShuffleMode { cycle, reshuffle_after_draw };
enum class CardAction {
    forward, backward, jail, release_card, collect_bank, pay_bank,
    collect_each, pay_each, repairs, next_railroad, next_utility,
    pay_or_chance, collect_percent_each, collect_percent_cash
};
struct CardDefinition {
    std::uint64_t id{}; // unique within originating deck
    std::string description;
    CardAction action{};
    Money amount{}; // cash, steps, rate, or multiplier according to action
    Money hotel_amount{}; // repairs only
    std::optional<SpaceId> target; // forward only
    bool collect_salary{true};
    bool operator==(const CardDefinition&) const = default;
};
struct DeckSetup {
    CardEdition edition{CardEdition::original};
    ShuffleMode shuffle{ShuffleMode::cycle};
    std::vector<CardDefinition> custom_cards;
    bool operator==(const DeckSetup&) const = default;
};
struct DeckState {
    DeckKind kind{};
    CardEdition edition{};
    ShuffleMode shuffle{};
    std::vector<CardDefinition> definitions;
    std::vector<std::uint64_t> order; // front = next available card
    DiceGenerator random;
};
struct JailReleaseCard {
    DeckKind deck{};
    std::uint64_t card_id{};
    bool operator==(const JailReleaseCard&) const = default;
};
enum class CardChoice { pay, draw_chance };
enum class CardDrawStatus { drawn, empty, chain_limit };
struct CardDrawResult {
    DeckKind deck{};
    std::optional<CardDefinition> card;
    CardDrawStatus status{CardDrawStatus::drawn};
    Money bank_paid{};
    Money bank_shortfall{};
    RewardPayment go_bonus{};
};
[[nodiscard]] std::vector<CardDefinition> make_us_cards(DeckKind kind, CardEdition edition);
[[nodiscard]] DeckState make_deck(const BoardDefinition& board, DeckKind kind,
                                  const DeckSetup& setup, std::uint64_t seed);
void shuffle_deck(DeckState& deck);

} // namespace property_game
