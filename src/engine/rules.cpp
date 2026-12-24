#include "property_game/rules.hpp"

#include <array>
#include <stdexcept>

namespace property_game {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::invalid_argument(message);
}

void validate_deck_options(const DeckSetup& deck) {
    require(deck.edition == CardEdition::original || deck.edition == CardEdition::revision_2008 ||
            deck.edition == CardEdition::latest || deck.edition == CardEdition::custom,
            "Unknown card edition");
    require(deck.shuffle == ShuffleMode::cycle || deck.shuffle == ShuffleMode::reshuffle_after_draw,
            "Unknown card shuffle mode");
    require(deck.edition == CardEdition::custom ?
            !deck.custom_cards.empty() && deck.custom_cards.size() <= 256U :
            deck.custom_cards.empty(), "Invalid custom deck selection or size");
}

struct Entry {
    RuleDescriptor descriptor;
    bool (*changed)(const SetupRules&, const SetupRules&);
};
template<auto Member> bool differs(const SetupRules& a, const SetupRules& b) {
    return a.*Member != b.*Member;
}
#define RULE(name, policy) Entry{{RuleId::name, #name, RuleChangePolicy::policy}, &differs<&SetupRules::name>}
constexpr auto entries = std::array{
    RULE(starting_cash, setup_only),
    RULE(go_salary, prospective),
    RULE(jail_fine, setup_only),
    RULE(jail_attempt_limit, setup_only),
    RULE(dice_sides, state_validated),
    RULE(house_limit, state_validated),
    RULE(hotel_limit, state_validated),
    RULE(bank_budget, state_validated),
    RULE(auctions_enabled, prospective),
    RULE(auction_opening, prospective),
    RULE(auction_increment, prospective),
    RULE(first_circuit_required, prospective),
    RULE(jailed_can_auction, prospective),
    RULE(jailed_receive_rent, prospective),
    RULE(group_bonus_includes_mortgages, prospective),
    RULE(utility_roll_mode, prospective),
    RULE(income_tax_mode, prospective),
    RULE(income_flat, prospective),
    RULE(income_percent, prospective),
    RULE(modern_luxury_tax, prospective),
    RULE(luxury_tax, prospective),
    RULE(require_complete_group, state_validated),
    RULE(require_even_building, state_validated),
    RULE(houses_before_hotel, setup_only),
    RULE(jailed_can_build_sell, prospective),
    RULE(jailed_can_mortgage_redeem, prospective),
    RULE(mortgage_interest_percent, state_validated),
    RULE(mortgage_transfer_mode, state_validated),
    RULE(jailed_can_trade, prospective),
    RULE(bankruptcy_auctions_enabled, prospective),
    RULE(continue_with_sole_survivor, prospective),
    RULE(advanced_controls_enabled, setup_only),
    RULE(first_stalemate_enabled, prospective),
    RULE(second_stalemate_enabled, prospective),
    RULE(diagnostic_log_enabled, advanced_only),
    RULE(chance_deck, setup_only),
    RULE(community_chest_deck, setup_only),
    RULE(free_parking_fixed_reward, prospective),
    RULE(free_parking_tax_jackpot, state_validated),
    RULE(go_landing_bonus, prospective),
    RULE(snake_eyes_reward, prospective),
};
#undef RULE
constexpr auto descriptors = [] {
    std::array<RuleDescriptor, entries.size()> result{};
    for (std::size_t i=0; i<entries.size(); ++i) result[i]=entries[i].descriptor;
    return result;
}();
static_assert(entries.size() == static_cast<std::size_t>(RuleId::count));
static_assert([] {
    for (std::size_t i=0; i<descriptors.size(); ++i)
        if (static_cast<std::size_t>(descriptors[i].id) != i) return false;
    return true;
}());

} // namespace

JailPermissionsState jail_permissions_state(const SetupRules& r) noexcept {
    const auto count = static_cast<unsigned>(r.jailed_can_auction) +
        static_cast<unsigned>(r.jailed_receive_rent) + static_cast<unsigned>(r.jailed_can_build_sell) +
        static_cast<unsigned>(r.jailed_can_mortgage_redeem) + static_cast<unsigned>(r.jailed_can_trade);
    return count == 5U ? JailPermissionsState::all_allowed :
        count == 0U ? JailPermissionsState::all_denied : JailPermissionsState::mixed;
}

void set_all_jail_permissions(SetupRules& r, bool allowed) noexcept {
    r.jailed_can_auction = allowed;
    r.jailed_receive_rent = allowed;
    r.jailed_can_build_sell = allowed;
    r.jailed_can_mortgage_redeem = allowed;
    r.jailed_can_trade = allowed;
}

EffectiveTaxRules effective_tax_rules(const SetupRules& r, const TaxDefaults& defaults) noexcept {
    return {r.income_flat.value_or(defaults.income_flat),
            r.income_percent.value_or(defaults.historical_income_percent),
            r.luxury_tax.value_or(r.modern_luxury_tax ? defaults.modern_luxury : defaults.historical_luxury)};
}

void validate_rule_values(const SetupRules& r) {
    require(r.starting_cash >= 0, "Starting cash must be nonnegative");
    require(r.go_salary >= 0, "GO salary must be nonnegative");
    require(r.jail_fine >= 0, "Jail fine must be nonnegative");
    require(r.jail_attempt_limit > 0U, "Jail attempt limit must be positive");
    require(r.dice_sides >= 2U && r.dice_sides <= 20U, "Dice sides must be 2 through 20");
    require(!r.bank_budget || *r.bank_budget >= 0, "Finite bank budget must be nonnegative");
    require(r.auction_opening > 0, "Auction opening must be positive");
    require(r.auction_increment > 0, "Auction increment must be positive");
    require(r.houses_before_hotel == 3U || r.houses_before_hotel == 4U, "Hotel threshold must be 3 or 4 houses");
    require(r.mortgage_interest_percent <= 100U, "Mortgage interest must be 0 through 100 percent");
    require(r.mortgage_transfer_mode == MortgageTransferMode::historical_choice ||
            r.mortgage_transfer_mode == MortgageTransferMode::immediate_redemption ||
            r.mortgage_transfer_mode == MortgageTransferMode::defer, "Unknown mortgage transfer mode");
    require(!r.income_flat || *r.income_flat >= 0, "Flat income tax must be nonnegative");
    require(!r.income_percent || *r.income_percent <= 100U, "Income tax percentage must be 0 through 100");
    require(!r.luxury_tax || *r.luxury_tax >= 0, "Luxury tax must be nonnegative");
    require(r.utility_roll_mode == UtilityRollMode::movement || r.utility_roll_mode == UtilityRollMode::fresh,
            "Unknown utility dice mode");
    require(r.income_tax_mode == IncomeTaxMode::choice || r.income_tax_mode == IncomeTaxMode::flat ||
            r.income_tax_mode == IncomeTaxMode::percentage || r.income_tax_mode == IncomeTaxMode::lower,
            "Unknown income tax mode");
    require(!r.free_parking_fixed_reward || *r.free_parking_fixed_reward >= 0, "Free Parking reward must be nonnegative");
    require(!r.snake_eyes_reward || *r.snake_eyes_reward >= 0, "Snake-eyes reward must be nonnegative");
    validate_deck_options(r.chance_deck);
    validate_deck_options(r.community_chest_deck);
}

InitialFunding initial_funding(const SetupRules& rules, std::size_t player_count) {
    validate_rule_values(rules);
    require(player_count >= minimum_game_players && player_count <= maximum_game_players,
            "A new game requires two to six players");
    InitialFunding result{};
    for (std::size_t i=0; i<player_count; ++i)
        result.distributed_cash = checked_add(result.distributed_cash, rules.starting_cash);
    if (rules.bank_budget) {
        require(result.distributed_cash <= *rules.bank_budget,
                "Finite money supply cannot fund starting balances");
        result.bank_reserve = checked_subtract(*rules.bank_budget, result.distributed_cash);
    }
    return result;
}

InitialFunding validate_new_game_rules(const BoardDefinition& board,
                                      const SetupRules& rules, std::size_t player_count) {
    const auto funding = initial_funding(rules, player_count);
    (void)make_deck(board, DeckKind::chance, rules.chance_deck, 0);
    (void)make_deck(board, DeckKind::community_chest, rules.community_chest_deck, 0);
    return funding;
}

std::span<const RuleDescriptor> rule_catalog() noexcept { return descriptors; }

std::vector<RuleId> changed_rules(const SetupRules& before, const SetupRules& after) {
    std::vector<RuleId> result;
    for (const auto& entry : entries)
        if (entry.changed(before, after)) result.push_back(entry.descriptor.id);
    return result;
}
} // namespace property_game
