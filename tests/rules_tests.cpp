#include "property_game/rules.hpp"
#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <limits>
#include <set>
#include <stdexcept>

using namespace property_game;

namespace {
constexpr auto a = static_cast<PlayerId>(1);
constexpr auto b = static_cast<PlayerId>(2);
std::vector<PlayerSetup> players() {
    return {{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}};
}
}

TEST_CASE("Independent rules preflight predicts starting funds without creating or changing a game","[rules]") {
    const auto board=make_us_board();
    SetupRules r;
    CHECK((validate_new_game_rules(board,r,2)==InitialFunding{3000,std::nullopt}));
    r.starting_cash=0;
    r.bank_budget=0;
    r.house_limit=0;
    r.hotel_limit=0;
    CHECK((validate_new_game_rules(board,r,6)==InitialFunding{0,Money{0}}));
    r.starting_cash=INT64_C(3000000000);
    r.bank_budget=INT64_C(7000000000);
    const auto funding=validate_new_game_rules(board,r,2);
    CHECK((funding==InitialFunding{INT64_C(6000000000),Money{INT64_C(1000000000)}}));
    GameState g(board,r,players(),321);
    CHECK(g.bank().cash_reserve==funding.bank_reserve);
    CHECK(g.player(a).cash==r.starting_cash);
    CHECK(g.player(b).cash==r.starting_cash);
    const auto snapshot=serialize_game(g);
    (void)validate_new_game_rules(board,r,2);
    CHECK(serialize_game(g)==snapshot);
    r.bank_budget=INT64_C(5999999999);
    CHECK_THROWS_AS(validate_new_game_rules(board,r,2),std::invalid_argument);
    CHECK_THROWS_AS((GameState(board,r,players(),321)),std::invalid_argument);
    r.bank_budget.reset();
    r.starting_cash=std::numeric_limits<Money>::max();
    CHECK_THROWS_AS(validate_new_game_rules(board,r,2),std::overflow_error);
    CHECK_THROWS_AS(validate_new_game_rules(board,SetupRules{},1),std::invalid_argument);
    CHECK_THROWS_AS(validate_new_game_rules(board,SetupRules{},7),std::invalid_argument);
}

TEST_CASE("Rules validation rejects bad values and enum selections before game creation","[rules]") {
    SetupRules r;
    SECTION("Starting money") { r.starting_cash=-1; }
    SECTION("Parking reward") { r.free_parking_fixed_reward=-1; }
    SECTION("Snake eyes reward") { r.snake_eyes_reward=-1; }
    SECTION("Salary") { r.go_salary=-1; }
    SECTION("Jail fine") { r.jail_fine=-1; }
    SECTION("Attempts") { r.jail_attempt_limit=0; }
    SECTION("Dice lower") { r.dice_sides=1; }
    SECTION("Dice upper") { r.dice_sides=21; }
    SECTION("Budget") { r.bank_budget=-1; }
    SECTION("Opening") { r.auction_opening=0; }
    SECTION("Increment") { r.auction_increment=-1; }
    SECTION("Hotel threshold") { r.houses_before_hotel=5; }
    SECTION("Mortgage rate") { r.mortgage_interest_percent=101; }
    SECTION("Mortgage mode") { r.mortgage_transfer_mode=static_cast<MortgageTransferMode>(99); }
    SECTION("Income flat") { r.income_flat=-1; }
    SECTION("Income percentage") { r.income_percent=101; }
    SECTION("Luxury tax") { r.luxury_tax=-1; }
    SECTION("Utility mode") { r.utility_roll_mode=static_cast<UtilityRollMode>(99); }
    SECTION("Tax mode") { r.income_tax_mode=static_cast<IncomeTaxMode>(99); }
    SECTION("Card edition") { r.chance_deck.edition=static_cast<CardEdition>(99); }
    SECTION("Shuffle mode") { r.community_chest_deck.shuffle=static_cast<ShuffleMode>(99); }
    SECTION("Empty custom deck") { r.chance_deck.edition=CardEdition::custom; }
    SECTION("Unexpected custom deck") { r.community_chest_deck.custom_cards.push_back({}); }
    CHECK_THROWS_AS(validate_rule_values(r),std::invalid_argument);
    CHECK_THROWS_AS(validate_new_game_rules(make_us_board(),r,2),std::invalid_argument);
    CHECK_THROWS_AS((GameState(make_us_board(),r,players(),321)),std::invalid_argument);
}

TEST_CASE("Board-aware rule preflight validates card definitions without live RNG effects","[rules]") {
    const auto board=make_us_board();
    SetupRules r;
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Test destination",CardAction::forward,0,0,static_cast<SpaceId>(3)}}};
    r.community_chest_deck={CardEdition::custom,ShuffleMode::reshuffle_after_draw,
        {{7,"Test cash",CardAction::collect_bank,100,0,{}}}};
    CHECK_NOTHROW(validate_new_game_rules(board,r,2));
    GameState g(board,r,players(),987);
    const auto expected=serialize_game(g);
    auto bad=r;
    bad.chance_deck.custom_cards.front().target=static_cast<SpaceId>(999);
    CHECK_THROWS(validate_new_game_rules(board,bad,2));
    bad=r;
    bad.community_chest_deck.custom_cards.push_back(bad.community_chest_deck.custom_cards.front());
    CHECK_THROWS_AS(validate_new_game_rules(board,bad,2),std::invalid_argument);
    CHECK(serialize_game(g)==expected);
    CHECK(serialize_game(GameState(board,r,players(),987))==expected);
}

TEST_CASE("Rule catalog identifies every existing setting and exactly the changed fields","[rules]") {
    const auto catalog=rule_catalog();
    REQUIRE(catalog.size()==static_cast<std::size_t>(RuleId::count));
    REQUIRE(catalog.size()==51U);
    std::set<std::string_view> keys;
    for(std::size_t i=0;i<catalog.size();++i) {
        CHECK(static_cast<std::size_t>(catalog[i].id)==i);
        CHECK_FALSE(catalog[i].key.empty());
        CHECK(keys.insert(catalog[i].key).second);
    }
    SetupRules original;
    CHECK(changed_rules(original,original).empty());
#define FIELD_CHANGE(field, value) do { \
    auto edited=original; edited.field=(value); \
    CHECK((changed_rules(original,edited)==std::vector<RuleId>{RuleId::field})); \
    CHECK((changed_rules(edited,original)==std::vector<RuleId>{RuleId::field})); \
} while(false)
    FIELD_CHANGE(starting_cash,100);
    FIELD_CHANGE(go_salary,300);
    FIELD_CHANGE(jail_fine,20);
    FIELD_CHANGE(jail_attempt_limit,1U);
    FIELD_CHANGE(dice_sides,20U);
    FIELD_CHANGE(house_limit,0U);
    FIELD_CHANGE(hotel_limit,0U);
    FIELD_CHANGE(bank_budget,Money{5000});
    FIELD_CHANGE(auctions_enabled,false);
    FIELD_CHANGE(auction_opening,10);
    FIELD_CHANGE(auction_increment,5);
    FIELD_CHANGE(first_circuit_required,true);
    FIELD_CHANGE(jailed_can_auction,false);
    FIELD_CHANGE(jailed_receive_rent,false);
    FIELD_CHANGE(group_bonus_includes_mortgages,false);
    FIELD_CHANGE(utility_roll_mode,UtilityRollMode::fresh);
    FIELD_CHANGE(income_tax_mode,IncomeTaxMode::flat);
    FIELD_CHANGE(income_flat,Money{200});
    FIELD_CHANGE(income_percent,10U);
    FIELD_CHANGE(modern_luxury_tax,true);
    FIELD_CHANGE(luxury_tax,Money{75});
    FIELD_CHANGE(require_complete_group,false);
    FIELD_CHANGE(require_even_building,false);
    FIELD_CHANGE(houses_before_hotel,3U);
    FIELD_CHANGE(jailed_can_build_sell,false);
    FIELD_CHANGE(jailed_can_mortgage_redeem,false);
    FIELD_CHANGE(mortgage_interest_percent,0U);
    FIELD_CHANGE(mortgage_transfer_mode,MortgageTransferMode::defer);
    FIELD_CHANGE(jailed_can_trade,false);
    FIELD_CHANGE(bankruptcy_auctions_enabled,false);
    FIELD_CHANGE(continue_with_sole_survivor,true);
    FIELD_CHANGE(advanced_controls_enabled,true);
    FIELD_CHANGE(first_stalemate_enabled,true);
    FIELD_CHANGE(second_stalemate_enabled,true);
    FIELD_CHANGE(diagnostic_log_enabled,true);
    FIELD_CHANGE(chance_deck,(DeckSetup{CardEdition::latest,ShuffleMode::cycle,{}}));
    FIELD_CHANGE(community_chest_deck,(DeckSetup{CardEdition::original,ShuffleMode::reshuffle_after_draw,{}}));
    FIELD_CHANGE(free_parking_fixed_reward,Money{100});
    FIELD_CHANGE(free_parking_tax_jackpot,true);
    FIELD_CHANGE(go_landing_bonus,true);
    FIELD_CHANGE(snake_eyes_reward,Money{500});
    FIELD_CHANGE(starting_deeds_per_player,3U);
    FIELD_CHANGE(starting_deeds_paid,true);
    FIELD_CHANGE(victory_mode,VictoryMode::first_bankruptcy);
    FIELD_CHANGE(time_limit_ms,1000U);
    FIELD_CHANGE(speed_die_enabled,true);
    FIELD_CHANGE(speed_die_extra_cash,Money{0});
    FIELD_CHANGE(cheating_enabled,true);
    FIELD_CHANGE(max_cheat_attempts,12U);
    FIELD_CHANGE(construction_timing,TransactionTiming::own_turn);
    FIELD_CHANGE(trade_timing,TransactionTiming::before_roll);
#undef FIELD_CHANGE
    auto edited=original;
    edited.go_salary=100;
    edited.require_complete_group=false;
    edited.require_even_building=false;
    CHECK((changed_rules(original,edited)==std::vector<RuleId>{RuleId::go_salary,RuleId::require_complete_group,RuleId::require_even_building}));
}

TEST_CASE("Rule change policy distinguishes setup locks prospective settings and state validation","[rules]") {
    const auto catalog=rule_catalog();
    const auto policy=[&](RuleId id) {return catalog[static_cast<std::size_t>(id)].policy;};
    CHECK(policy(RuleId::cheating_enabled)==RuleChangePolicy::setup_only);
    CHECK(policy(RuleId::max_cheat_attempts)==RuleChangePolicy::setup_only);
    CHECK(policy(RuleId::starting_cash)==RuleChangePolicy::setup_only);
    CHECK(policy(RuleId::advanced_controls_enabled)==RuleChangePolicy::setup_only);
    CHECK(policy(RuleId::jail_attempt_limit)==RuleChangePolicy::setup_only);
    CHECK(policy(RuleId::chance_deck)==RuleChangePolicy::setup_only);
    CHECK(policy(RuleId::go_salary)==RuleChangePolicy::prospective);
    CHECK(policy(RuleId::first_stalemate_enabled)==RuleChangePolicy::prospective);
    CHECK(policy(RuleId::second_stalemate_enabled)==RuleChangePolicy::prospective);
    CHECK(policy(RuleId::bank_budget)==RuleChangePolicy::state_validated);
    CHECK(policy(RuleId::dice_sides)==RuleChangePolicy::state_validated);
    CHECK(policy(RuleId::require_complete_group)==RuleChangePolicy::state_validated);
    CHECK(policy(RuleId::require_even_building)==RuleChangePolicy::state_validated);
    CHECK(policy(RuleId::free_parking_tax_jackpot)==RuleChangePolicy::state_validated);
    CHECK(policy(RuleId::free_parking_fixed_reward)==RuleChangePolicy::prospective);
    CHECK(policy(RuleId::go_landing_bonus)==RuleChangePolicy::prospective);
    CHECK(policy(RuleId::snake_eyes_reward)==RuleChangePolicy::prospective);
    CHECK(policy(RuleId::diagnostic_log_enabled)==RuleChangePolicy::advanced_only);
}

TEST_CASE("Live rule validation does not mistake a reduced post-setup budget for invalid saved rules","[rules][save]") {
    SetupRules r;
    r.advanced_controls_enabled=true;
    r.bank_budget=3000;
    GameState g(make_us_board(),r,players(),8);
    g.roll_for_order(a,DiceRoll{3,4});
    g.roll_for_order(b,DiceRoll{1,2});
    g.advanced_set_cash(a,0);
    g.advanced_set_cash(b,0);
    REQUIRE(g.rules().bank_budget==0);
    CHECK_NOTHROW(validate_rule_values(g.rules()));
    CHECK_THROWS_AS(initial_funding(g.rules(),2),std::invalid_argument);
    const auto bytes=serialize_game(g);
    const auto restored=deserialize_game(bytes);
    CHECK(serialize_game(restored)==bytes);
    CHECK(restored.audit_history()==g.audit_history());
}

TEST_CASE("Combined jail permission control is derived from all independent switches","[rules][jail]") {
    const std::array members{&SetupRules::jailed_can_auction, &SetupRules::jailed_receive_rent,
        &SetupRules::jailed_can_build_sell, &SetupRules::jailed_can_mortgage_redeem, &SetupRules::jailed_can_trade};
    for (unsigned mask=0; mask<32U; ++mask) {
        CAPTURE(mask);
        SetupRules r;
        r.jail_fine=123;
        r.jail_attempt_limit=1;
        r.first_circuit_required=true;
        for (std::size_t i=0; i<members.size(); ++i) r.*members[i]=(mask & (1U<<i))!=0;
        const auto expected=mask==0 ? JailPermissionsState::all_denied :
            mask==31U ? JailPermissionsState::all_allowed : JailPermissionsState::mixed;
        CHECK(jail_permissions_state(r)==expected);
        GameState g(make_us_board(),r,players(),321);
        const auto restored=deserialize_game(serialize_game(g));
        CHECK(changed_rules(r,restored.rules()).empty());
        CHECK(jail_permissions_state(restored.rules())==expected);
        auto all=r;
        set_all_jail_permissions(all,true);
        CHECK(jail_permissions_state(all)==JailPermissionsState::all_allowed);
        for (const auto member : members) CHECK(all.*member);
        set_all_jail_permissions(all,false);
        CHECK(jail_permissions_state(all)==JailPermissionsState::all_denied);
        for (const auto member : members) CHECK_FALSE(all.*member);
        CHECK(all.jail_fine==123);
        CHECK(all.jail_attempt_limit==1U);
        CHECK(all.first_circuit_required);
    }
    SetupRules r;
    auto denied=r;
    set_all_jail_permissions(denied,false);
    CHECK((changed_rules(r,denied)==std::vector<RuleId>{RuleId::jailed_can_auction,
        RuleId::jailed_receive_rent, RuleId::jailed_can_build_sell,
        RuleId::jailed_can_mortgage_redeem, RuleId::jailed_can_trade}));
}

TEST_CASE("Regional tax defaults and explicit zero overrides use the same engine configuration","[rules][tax]") {
    const TaxDefaults defaults{135,7,45,85};
    SetupRules r;
    r.dice_sides=20;
    r.income_tax_mode=IncomeTaxMode::lower;
    CHECK((effective_tax_rules(r,defaults)==EffectiveTaxRules{135,7,45}));
    r.modern_luxury_tax=true;
    CHECK((effective_tax_rules(r,defaults)==EffectiveTaxRules{135,7,85}));
    r.luxury_tax=0;
    r.income_flat=0;
    r.income_percent=0;
    CHECK((effective_tax_rules(r,defaults)==EffectiveTaxRules{0,0,0}));
    r.income_flat.reset(); r.income_percent.reset(); r.luxury_tax.reset();
    r.free_parking_tax_jackpot=true;
    r.bank_budget=3000;
    auto board=BoardDefinition("custom-test",1,"credits",make_us_board().spaces(),defaults);
    GameState g(board,r,players(),321);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    g.roll_movement(a,DiceRoll{1,3});
    CHECK(g.resolve_tax_landing(a).amount==105);
    g.roll_movement(b,DiceRoll{19,19});
    CHECK(g.resolve_tax_landing(b).amount==85);
    CHECK(g.bank().parking_escrow==190);
    CHECK(g.bank().cash_reserve==0);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}
