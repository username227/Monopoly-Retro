#include "property_game/rules.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <stdexcept>
#include <type_traits>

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
    std::string (*describe)(const SetupRules&);
};
template<auto Member> bool differs(const SetupRules& a, const SetupRules& b) {
    return a.*Member != b.*Member;
}
std::string describe(bool x) { return x ? "true" : "false"; }
template<class T> std::string describe(T x) {
    if constexpr (std::is_enum_v<T>) return std::to_string(static_cast<unsigned>(x));
    else return std::to_string(x);
}
std::string describe(IncomeTaxMode x) {
    switch (x) {
    case IncomeTaxMode::choice: return "choice";
    case IncomeTaxMode::flat: return "flat";
    case IncomeTaxMode::percentage: return "percentage";
    case IncomeTaxMode::lower: return "lower";
    }
    return describe<IncomeTaxMode>(x);
}
std::string describe(UtilityRollMode x) { return x == UtilityRollMode::fresh ? "fresh" : "movement"; }
std::string describe(MortgageTransferMode x) {
    switch (x) {
    case MortgageTransferMode::historical_choice: return "historical_choice";
    case MortgageTransferMode::immediate_redemption: return "immediate_redemption";
    case MortgageTransferMode::defer: return "defer";
    }
    return describe<MortgageTransferMode>(x);
}
std::string describe(VictoryMode x) {
    switch (x) {
    case VictoryMode::last_survivor: return "last_survivor";
    case VictoryMode::first_bankruptcy: return "first_bankruptcy";
    case VictoryMode::timed: return "timed";
    }
    return describe<VictoryMode>(x);
}
std::string describe(TransactionTiming x) {
    switch (x) {
    case TransactionTiming::before_roll: return "before_roll";
    case TransactionTiming::own_turn: return "own_turn";
    case TransactionTiming::between_and_own_turn: return "between_and_own_turn";
    }
    return describe<TransactionTiming>(x);
}
template<class T> std::string describe(const std::optional<T>& x) { return x ? describe(*x) : "none"; }
std::string describe(const DeckSetup& x) {
    return "edition=" + describe(x.edition) + ", shuffle=" + describe(x.shuffle) +
        ", custom cards=" + std::to_string(x.custom_cards.size());
}
template<auto Member> std::string describe_member(const SetupRules& r) { return describe(r.*Member); }
#define RULE(name, policy) Entry{{RuleId::name, #name, RuleChangePolicy::policy}, &differs<&SetupRules::name>, &describe_member<&SetupRules::name>}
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
    RULE(starting_deeds_per_player, setup_only),
    RULE(starting_deeds_paid, setup_only),
    RULE(victory_mode, setup_only),
    RULE(time_limit_ms, setup_only),
    RULE(speed_die_enabled, setup_only),
    RULE(speed_die_extra_cash, setup_only),
    RULE(cheating_enabled, setup_only),
    RULE(max_cheat_attempts, setup_only),
    RULE(construction_timing, prospective),
    RULE(trade_timing, prospective),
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

SetupRules short_game_rules(SetupRules r) {
    r.starting_deeds_per_player = 3;
    r.starting_deeds_paid = false;
    r.houses_before_hotel = 3;
    r.jail_attempt_limit = 1;
    r.income_tax_mode = IncomeTaxMode::flat;
    r.victory_mode = VictoryMode::first_bankruptcy;
    r.time_limit_ms = 0;
    r.continue_with_sole_survivor = false;
    return r;
}

SetupRules timed_game_rules(std::uint64_t limit_ms, SetupRules r) {
    if (limit_ms == 0) throw std::invalid_argument("Timed game needs a positive duration");
    r.starting_deeds_per_player = 2;
    r.starting_deeds_paid = true;
    r.victory_mode = VictoryMode::timed;
    r.time_limit_ms = limit_ms;
    r.continue_with_sole_survivor = false;
    return r;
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
    require(r.victory_mode == VictoryMode::last_survivor || r.victory_mode == VictoryMode::first_bankruptcy ||
            r.victory_mode == VictoryMode::timed, "Unknown victory mode");
    require((r.victory_mode == VictoryMode::timed) == (r.time_limit_ms > 0),
            "Only timed games have a positive time limit");
    require(r.victory_mode == VictoryMode::last_survivor || !r.continue_with_sole_survivor,
            "Solo continuation is incompatible with alternative victory modes");
    require(r.starting_deeds_per_player <= BoardDefinition::space_count &&
            (!r.starting_deeds_paid || r.starting_deeds_per_player > 0), "Invalid starting deed count or payment mode");
    require(r.speed_die_extra_cash >= 0, "Speed die extra cash must be nonnegative");
    require(!r.speed_die_enabled || r.dice_sides == 6, "Speed die requires six-sided regular dice");
    require(r.construction_timing >= TransactionTiming::before_roll &&
            r.construction_timing <= TransactionTiming::between_and_own_turn, "Unknown construction timing");
    require(r.trade_timing >= TransactionTiming::before_roll &&
            r.trade_timing <= TransactionTiming::between_and_own_turn, "Unknown trade timing");
    validate_deck_options(r.chance_deck);
    validate_deck_options(r.community_chest_deck);
}

Money effective_starting_cash(const SetupRules& r) {
    return checked_add(r.starting_cash, r.speed_die_enabled ? r.speed_die_extra_cash : Money{0});
}

InitialFunding initial_funding(const SetupRules& rules, std::size_t player_count) {
    validate_rule_values(rules);
    require(player_count >= minimum_game_players && player_count <= maximum_game_players,
            "A new game requires two to six players");
    InitialFunding result{};
    for (std::size_t i=0; i<player_count; ++i)
        result.distributed_cash = checked_add(result.distributed_cash, effective_starting_cash(rules));
    if (rules.bank_budget) {
        require(result.distributed_cash <= *rules.bank_budget,
                "Finite money supply cannot fund starting balances");
        result.bank_reserve = checked_subtract(*rules.bank_budget, result.distributed_cash);
    }
    return result;
}

void validate_starting_distribution(const BoardDefinition& board, const SetupRules& r, std::size_t count) {
    std::vector<Money> prices;
    for (const auto& s : board.spaces()) if (s.deed) prices.push_back(s.deed->price);
    require(count >= minimum_game_players && count <= maximum_game_players &&
            r.starting_deeds_per_player <= prices.size() / count, "Not enough deeds for equal starting distribution");
    if (r.starting_deeds_paid) {
        // Guarantee every possible random deal can be paid, without seed-dependent failures or rerolls.
        std::sort(prices.begin(),prices.end(),std::greater<Money>{});
        auto remaining = effective_starting_cash(r);
        for (std::size_t i=0;i<r.starting_deeds_per_player;++i) {
            require(prices[i] <= remaining, "Starting cash cannot fund the most expensive possible deal");
            remaining -= prices[i];
        }
    }
}

InitialFunding validate_new_game_rules(const BoardDefinition& board,
                                      const SetupRules& rules, std::size_t player_count) {
    const auto funding = initial_funding(rules, player_count);
    validate_starting_distribution(board, rules, player_count);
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
std::vector<RuleValueChange> describe_rule_changes(const SetupRules& before, const SetupRules& after) {
    std::vector<RuleValueChange> result;
    for (const auto& entry : entries)
        if (entry.changed(before, after))
            result.push_back({entry.descriptor.id,entry.describe(before),entry.describe(after)});
    return result;
}
} // namespace property_game
