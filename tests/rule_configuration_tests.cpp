#include "property_game/rule_configuration.hpp"
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
struct Temp {
    std::filesystem::path path=std::filesystem::temp_directory_path()/("ptrules-test-"+std::to_string(new_game_seed()));
    Temp(){REQUIRE(std::filesystem::create_directory(path));}
    ~Temp(){std::error_code error;std::filesystem::remove_all(path,error);}
};
}

TEST_CASE("Built-in rule presets are independent validated snapshots","[configuration]") {
    REQUIRE(rule_presets().size()==7U);
    for (const auto& descriptor : rule_presets()) {
        auto config=make_rule_preset(descriptor.id);
        CHECK(config.name==std::string(descriptor.name));
        CHECK_NOTHROW(validate_new_game_rules(make_us_board(),config.rules,6));
        CHECK_FALSE(config.rules.advanced_controls_enabled);
        CHECK_FALSE(config.rules.diagnostic_log_enabled);
        CHECK_FALSE(config.rules.free_parking_fixed_reward);
        CHECK(config.rules.chance_deck.edition==CardEdition::original);
        auto bytes=serialize_rule_configuration(config);
        auto restored=deserialize_rule_configuration(bytes);
        CHECK(restored.name==config.name);
        CHECK(changed_rules(config.rules,restored.rules).empty());
        CHECK(serialize_rule_configuration(restored)==bytes);
    }
    const auto historical=make_rule_preset(RulePreset::historical).rules;
    CHECK(historical.income_tax_mode==IncomeTaxMode::choice);
    CHECK(historical.luxury_tax==75);
    CHECK(historical.auction_opening==1);
    const auto modern=make_rule_preset(RulePreset::modern).rules;
    CHECK(modern.income_tax_mode==IncomeTaxMode::flat);
    CHECK(modern.luxury_tax==100);
    CHECK(modern.auction_opening==10);
    CHECK(modern.mortgage_transfer_mode==MortgageTransferMode::defer);
    CHECK(modern.utility_roll_mode==UtilityRollMode::fresh);
    const auto legacy=make_rule_preset(RulePreset::legacy_inspired).rules;
    CHECK(legacy.first_stalemate_enabled);
    CHECK(legacy.second_stalemate_enabled);
    CHECK_FALSE(legacy.luxury_tax);
    const auto popular=make_rule_preset(RulePreset::popular_house_rules).rules;
    CHECK(popular.free_parking_tax_jackpot);
    CHECK(popular.go_landing_bonus);
    CHECK(popular.snake_eyes_reward==500);
    CHECK_FALSE(popular.jailed_receive_rent);
    CHECK(popular.jailed_can_trade);
    CHECK(popular.first_circuit_required);
    const auto short_rules=make_rule_preset(RulePreset::short_game).rules;
    CHECK(short_rules.starting_deeds_per_player==3U);
    CHECK_FALSE(short_rules.starting_deeds_paid);
    CHECK(short_rules.houses_before_hotel==3U);
    CHECK(short_rules.jail_attempt_limit==1U);
    CHECK(short_rules.victory_mode==VictoryMode::first_bankruptcy);
    auto timed=make_rule_preset(RulePreset::timed_game,12345).rules;
    CHECK(timed.time_limit_ms==12345U);
    CHECK(timed.starting_deeds_paid);
    CHECK(timed.starting_deeds_per_player==2U);
    CHECK_THROWS(make_rule_preset(RulePreset::timed_game,0));
    auto speed=make_rule_preset(RulePreset::speed_die).rules;
    CHECK(speed.speed_die_enabled);
    CHECK(effective_starting_cash(speed)==2500);
    CHECK_FALSE(make_rule_preset(RulePreset::modern).rules.speed_die_enabled);
}

TEST_CASE("Named custom configuration preserves every edited field and custom deck","[configuration]") {
    auto config=make_rule_preset(RulePreset::timed_game,8765);
    config.name="My custom rules";
    auto& r=config.rules;
    r.starting_cash=3000;r.go_salary=250;r.jail_fine=33;r.jail_attempt_limit=2;
    r.dice_sides=6;r.house_limit=0;r.hotel_limit=7;r.bank_budget=20000;
    r.auctions_enabled=false;r.auction_opening=8;r.auction_increment=3;r.first_circuit_required=true;
    set_all_jail_permissions(r,false);
    r.group_bonus_includes_mortgages=false;r.utility_roll_mode=UtilityRollMode::fresh;
    r.income_tax_mode=IncomeTaxMode::lower;r.income_flat=123;r.income_percent=7;
    r.modern_luxury_tax=true;r.luxury_tax=88;r.require_complete_group=false;r.require_even_building=false;
    r.houses_before_hotel=3;r.mortgage_interest_percent=16;r.mortgage_transfer_mode=MortgageTransferMode::immediate_redemption;
    r.bankruptcy_auctions_enabled=false;r.advanced_controls_enabled=true;r.first_stalemate_enabled=true;
    r.second_stalemate_enabled=true;r.diagnostic_log_enabled=true;r.free_parking_fixed_reward=0;
    r.free_parking_tax_jackpot=true;r.go_landing_bonus=true;r.snake_eyes_reward=11;
    r.speed_die_enabled=true;r.speed_die_extra_cash=15;
    r.cheating_enabled=true;r.max_cheat_attempts=7;
    r.chance_deck={CardEdition::custom,ShuffleMode::reshuffle_after_draw,
        {{100,"Custom test receipt",CardAction::collect_bank,23,0,{}}}};
    r.community_chest_deck={CardEdition::revision_2008,ShuffleMode::reshuffle_after_draw,{}};
    const auto bytes=serialize_rule_configuration(config);
    const auto restored=deserialize_rule_configuration(bytes);
    CHECK(restored.name==config.name);
    CHECK(changed_rules(r,restored.rules).empty());
    CHECK(serialize_rule_configuration(restored)==bytes);
    CHECK_NOTHROW(validate_new_game_rules(make_us_board(),restored.rules,2));
    auto altered=restored;
    altered.rules.continue_with_sole_survivor=true;
    CHECK_THROWS(serialize_rule_configuration(altered));
    altered.rules.victory_mode=VictoryMode::last_survivor;altered.rules.time_limit_ms=0;
    CHECK(deserialize_rule_configuration(serialize_rule_configuration(altered)).rules.continue_with_sole_survivor);
}

TEST_CASE("Configuration file replacement is validated and distinct from session saves","[configuration]") {
    Temp temporary;
    const auto file=temporary.path/"my-rules.ptrules";
    auto config=make_rule_preset(RulePreset::historical);
    save_rule_configuration(config,file);
    auto bytes=serialize_rule_configuration(load_rule_configuration(file));
    config.rules.speed_die_enabled=true;config.rules.dice_sides=8;
    CHECK_THROWS_AS(save_rule_configuration(config,file),SaveError);
    CHECK(serialize_rule_configuration(load_rule_configuration(file))==bytes);
    config.rules.dice_sides=6;config.name="Edited";
    save_rule_configuration(config,file);
    CHECK(load_rule_configuration(file).name=="Edited");
    CHECK(load_rule_configuration(file).rules.speed_die_enabled);
    CHECK_THROWS_AS(load_game(file),SaveError);
    auto corrupt=bytes;corrupt.back()^=1U;
    CHECK_THROWS_AS(deserialize_rule_configuration(corrupt),SaveError);
    corrupt=bytes;corrupt[8]=static_cast<std::uint8_t>(rule_configuration_version+1U);
    CHECK_THROWS_AS(deserialize_rule_configuration(corrupt),SaveError);
    bytes.pop_back();
    CHECK_THROWS_AS(deserialize_rule_configuration(bytes),SaveError);
    config.name=" \n";
    CHECK_THROWS_AS(serialize_rule_configuration(config),SaveError);
}

TEST_CASE("Configuration validation rejects malformed custom cards but defers board-specific targets","[configuration]") {
    RuleConfiguration config{"Board-specific configuration",{}};
    config.rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Custom target",CardAction::forward,0,0,static_cast<SpaceId>(650)}}};
    CHECK_NOTHROW(serialize_rule_configuration(config));
    CHECK_THROWS(validate_new_game_rules(make_us_board(),config.rules,2));
    config.rules.chance_deck.custom_cards.push_back(config.rules.chance_deck.custom_cards.front());
    CHECK_THROWS_AS(serialize_rule_configuration(config),SaveError);
    config.rules.chance_deck.custom_cards.pop_back();
    config.rules.chance_deck.custom_cards.front().amount=25;
    CHECK_THROWS_AS(serialize_rule_configuration(config),SaveError);
    config.rules.chance_deck.custom_cards.front().amount=0;
    config.rules.bank_budget=2999;
    CHECK_THROWS_AS(serialize_rule_configuration(config),SaveError);
}

TEST_CASE("Rule configuration version one migrates with cheating disabled and the default budget","[configuration][cheating]") {
    const auto current=serialize_rule_configuration(make_rule_preset(RulePreset::historical));
    auto old=current;
    old.resize(old.size()-9U-16U); // v2 appends one flag and an eight-byte cap
    old[8]=1;
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    std::uint64_t checksum=UINT64_C(14695981039346656037);
    for(std::size_t i=32;i<old.size();++i){checksum^=old[i];checksum*=UINT64_C(1099511628211);}
    for(unsigned i=0;i<8U;++i){
        old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
        old[24U+i]=static_cast<std::uint8_t>(checksum>>(8U*i));
    }
    const auto restored=deserialize_rule_configuration(old);
    CHECK_FALSE(restored.rules.cheating_enabled);
    CHECK(restored.rules.max_cheat_attempts==5U);
    CHECK(serialize_rule_configuration(restored)==current);
}

TEST_CASE("Independent transaction timings round-trip through local defaults","[configuration][transaction_timing]") {
    auto c=make_rule_preset(RulePreset::historical);
    c.rules.construction_timing=TransactionTiming::own_turn;
    c.rules.trade_timing=TransactionTiming::before_roll;
    const auto restored=deserialize_rule_configuration(serialize_rule_configuration(c));
    CHECK(restored.rules.construction_timing==TransactionTiming::own_turn);
    CHECK(restored.rules.trade_timing==TransactionTiming::before_roll);
    c.rules.trade_timing=static_cast<TransactionTiming>(99);
    CHECK_THROWS_AS(serialize_rule_configuration(c),SaveError);
}
