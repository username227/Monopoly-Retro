#include "property_game/rule_configuration.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace property_game {
namespace {
constexpr std::array presets{
    RulePresetDescriptor{RulePreset::historical,"Historical"},
    RulePresetDescriptor{RulePreset::modern,"Modern"},
    RulePresetDescriptor{RulePreset::legacy_inspired,"Legacy-inspired"},
    RulePresetDescriptor{RulePreset::popular_house_rules,"Popular House Rules"},
    RulePresetDescriptor{RulePreset::short_game,"Short Game"},
    RulePresetDescriptor{RulePreset::timed_game,"Timed Game"},
    RulePresetDescriptor{RulePreset::speed_die,"Speed Die"}
};

SetupRules historical() {
    SetupRules r;
    r.income_flat=200;
    r.income_percent=10;
    r.luxury_tax=75;
    return r;
}
SetupRules modern() {
    auto r=historical();
    r.income_tax_mode=IncomeTaxMode::flat;
    r.luxury_tax=100;
    r.modern_luxury_tax=true;
    r.mortgage_transfer_mode=MortgageTransferMode::defer;
    r.auction_opening=10;
    r.utility_roll_mode=UtilityRollMode::fresh;
    return r;
}
}

std::span<const RulePresetDescriptor> rule_presets() noexcept { return presets; }

RuleConfiguration make_rule_preset(RulePreset preset, std::uint64_t timed_limit_ms) {
    const auto entry=std::find_if(presets.begin(),presets.end(),[&](const auto& p){return p.id==preset;});
    if (entry==presets.end()) throw std::invalid_argument("Unknown rule preset");
    RuleConfiguration config{std::string(entry->name),historical()};
    auto& r=config.rules;
    switch (preset) {
    case RulePreset::historical: break;
    case RulePreset::modern: r=modern(); break;
    case RulePreset::legacy_inspired:
        r=SetupRules{}; // regional tax defaults, rather than fixed US preset values
        r.construction_timing=TransactionTiming::before_roll;
        r.trade_timing=TransactionTiming::before_roll;
        r.first_stalemate_enabled=true;
        r.second_stalemate_enabled=true;
        break;
    case RulePreset::popular_house_rules:
        r.free_parking_tax_jackpot=true;
        r.go_landing_bonus=true;
        r.jailed_receive_rent=false;
        r.first_circuit_required=true;
        r.snake_eyes_reward=500;
        break;
    case RulePreset::short_game: r=short_game_rules(r); break;
    case RulePreset::timed_game: r=timed_game_rules(timed_limit_ms,r); break;
    case RulePreset::speed_die: r=modern();r.speed_die_enabled=true;break;
    }
    validate_rule_configuration(config);
    return config;
}

void validate_rule_configuration(const RuleConfiguration& config) {
    if (config.name.empty() || config.name.size()>256U ||
        std::none_of(config.name.begin(),config.name.end(),[](char c){return c!=' ';}) ||
        std::any_of(config.name.begin(),config.name.end(),[](char c){const auto byte=static_cast<unsigned char>(c);return byte<32U || byte==127U;}))
        throw std::invalid_argument("Configuration name must contain 1 to 256 non-control bytes");
    // A stored new-game configuration must fund at least two players.
    (void)initial_funding(config.rules,minimum_game_players);
    // Reuse the full deck validator without assuming the eventual board's
    // stable space IDs. A copied forward target is temporarily normalized;
    // the actual target is checked by validate_new_game_rules before play.
    const auto board=make_us_board();
    const auto validate_deck=[&](DeckKind kind,DeckSetup deck) {
        if (deck.edition==CardEdition::custom)
            for (auto& card : deck.custom_cards)
                if (card.action==CardAction::forward && card.target) card.target=board.at_position(0).id;
        (void)make_deck(board,kind,deck,0);
    };
    validate_deck(DeckKind::chance,config.rules.chance_deck);
    validate_deck(DeckKind::community_chest,config.rules.community_chest_deck);
}
} // namespace property_game
