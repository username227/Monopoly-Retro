#include "property_game/history.hpp"
#include "../src/gui/statistics_view.hpp"
#include <catch2/catch_test_macros.hpp>
#include <fstream>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
GameState begin_history(SetupRules rules={},bool ai_only=false,bool custom=false) {
    PlayerSetup first{"Alice",ai_only?ControllerKind::predefined_ai:ControllerKind::human,{}};
    if(ai_only) first.personality_id="easy";else first.human_profile_id=42;
    PlayerSetup second{"Renamed opponent",ControllerKind::predefined_ai,"hard"};
    if(custom) {
        second.profile=make_predefined_ai_profile("hard");
        second.profile->settings.never_sell=true;
    }
    GameState game(make_us_board(),rules,{first,second},1234);
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    return game;
}
struct HistoryDir {
    std::filesystem::path path=std::filesystem::temp_directory_path()/("history-test-"+std::to_string(new_game_seed()));
    ~HistoryDir(){std::error_code ec;std::filesystem::remove_all(path,ec);}
};
}
TEST_CASE("Historical result is immutable across solo play and save branches","[statistics][history]") {
    SetupRules rules;rules.continue_with_sole_survivor=true;
    auto game=begin_history(rules);
    const auto earlier=game;
    game.resign(a,true);
    REQUIRE(game.competitive_result());
    SessionPresentation p;p.elapsed_ms=1000;p.competitive_elapsed_ms=1000;
    HistoryDir dir;
    CHECK(record_history(dir.path,{game,p}));
    game.roll_movement(b,DiceRoll{1,2});game.purchase_landing(b);
    CHECK(game.player(b).activity.dice_totals[1]==1);
    CHECK(game.competitive_result()->seats[1].activity.dice_totals[1]==0);
    p.elapsed_ms=2000;
    CHECK_FALSE(record_history(dir.path,{game,p}));
    auto branch=earlier;branch.resign(a,true);
    CHECK_FALSE(record_history(dir.path,{branch,p}));
    auto history=load_history(dir.path);
    REQUIRE(history.games.size()==1);
    const auto& saved=history.games.front();
    CHECK(saved.category==HistoryCategory::human_game);
    CHECK(saved.elapsed_ms==1000);
    CHECK(saved.seats[1].result.finance.completed_moves==0);
    CHECK(saved.seats[1].aggregate_key=="ai:hard");
    const auto aggregate=aggregate_history(history,HistoryCategory::human_game,"us-classic");
    REQUIRE(aggregate.size()==2);
    CHECK(aggregate.front().wins==1);
    CHECK(aggregate.front().games==1);
    CHECK(aggregate_history(history,HistoryCategory::ai_only,"us-classic").empty());
    CHECK(aggregate_history(history,HistoryCategory::human_game,"uk-classic").empty());
    std::ofstream(dir.path/"999.ptgs")<<"damaged";
    CHECK(load_history(dir.path).unreadable==1);
}
TEST_CASE("Permissions alone do not contaminate history; modifications and substitution do","[statistics][history]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto standard=begin_history(rules,true);
    standard.resign(a,true);
    CHECK(historical_game({standard,{}}).category==HistoryCategory::ai_only);
    auto modified=begin_history(rules,false,true);
    modified.resign(a,true);
    auto custom=historical_game({deserialize_game(serialize_game(modified)),{}});
    CHECK(custom.seats[1].aggregate_key.empty());
    CHECK(custom.seats[1].exemption=="Customized AI");
    auto changed=begin_history(rules);
    changed.advanced_set_ai_difficulty(b,AiDifficulty::easy);
    changed.advanced_set_ai_difficulty(b,AiDifficulty::hard);
    changed.substitute_controller(a,ControllerKind::random_ai);
    changed.substitute_controller(a,ControllerKind::human);
    changed.resign(a,true);
    const auto record=historical_game({changed,{}});
    CHECK(record.category==HistoryCategory::intervened_human);
    CHECK(record.seats[0].aggregate_key.empty());
    CHECK(record.seats[1].aggregate_key.empty());
    CHECK(record.seats[0].exemption=="Controller changed");
    CHECK(record.seats[1].exemption=="Customized AI");
}
TEST_CASE("Actual movement activity is persistent and tax privacy applies to statistics","[statistics][history]") {
    SetupRules rules;rules.income_tax_mode=IncomeTaxMode::choice;
    auto game=begin_history(rules);
    game.roll_movement(a,DiceRoll{2,2}); // income tax, extra roll
    auto lines=retro::current_statistics(game,a);
    CHECK(std::find(lines.begin(),lines.end(),"Net worth: unavailable")!=lines.end());
    CHECK(game.player(a).activity.dice_totals[2]==1U);
    CHECK(game.player(a).activity.doubles==1U);
    (void)game.resolve_tax_landing(a,TaxChoice::flat);
    CHECK(game.player(a).activity.turns==0U);
    auto restored=deserialize_game(serialize_game(game));
    CHECK(restored.player(a).activity==game.player(a).activity);
    lines=retro::current_statistics(restored,a);
    CHECK(std::find(lines.begin(),lines.end(),"Net worth: unavailable")==lines.end());
    restored.roll_movement(a,DiceRoll{3,3}); // jail / visiting
    restored.resolve_no_action_landing(a);
    restored.roll_movement(a,DiceRoll{1,1}); // third double -> jail
    CHECK(restored.player(a).activity.jail_entries==1U);
    CHECK(restored.player(a).activity.turns==1U);
}
