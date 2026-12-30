#include "property_game/application.hpp"
#include "property_game/save_game.hpp"
#include "property_game/rule_configuration.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace property_game;
using namespace property_game::app;
namespace {
constexpr auto a = static_cast<PlayerId>(1);
constexpr auto b = static_cast<PlayerId>(2);
GameState setup(bool ai = false, SetupRules rules = {}) {
    GameState g(make_us_board(), rules,
        {{"A", ControllerKind::human, {}},
         {"B", ai ? ControllerKind::predefined_ai : ControllerKind::human,
          ai ? std::optional<std::string>{"normal"} : std::nullopt}}, 42);
    g.enable_transaction_windows();
    return g;
}
void start(GameState& g) {
    g.roll_for_order(a, DiceRoll{5, 6});
    g.roll_for_order(b, DiceRoll{1, 2});
}
}

TEST_CASE("Application emits actual engine rolls exactly once and gates input", "[app]") {
    Controller app(setup());
    auto expected = app.game();
    auto roll = expected.roll_for_order(a);
    const auto context = *decision_context(app.game());
    REQUIRE(app.submit(context, {DecisionKind::roll_order}));
    CHECK(serialize_game(app.game()) == serialize_game(expected));
    CHECK_FALSE(app.ready());
    CHECK_FALSE(app.submit(context, {DecisionKind::roll_order}));
    auto event = app.take_event();
    REQUIRE(event);
    CHECK(event->actor == a);
    CHECK(event->dice == roll.dice);
    CHECK(event->before.players.size() == 2);
    CHECK_FALSE(app.take_event());
    app.update(299);
    CHECK_FALSE(app.ready());
    app.update(1);
    CHECK(app.ready());
    CHECK_FALSE(app.submit(context, {DecisionKind::roll_order}));
}

TEST_CASE("Application AI steps once and cannot take a human decision", "[app]") {
    Controller app(setup(true), {Speed::very_fast});
    REQUIRE(app.submit(*decision_context(app.game()), {DecisionKind::roll_order}));
    app.update(10000);
    REQUIRE(app.take_event());
    const auto expected_context = decision_context(app.game());
    REQUIRE(expected_context);
    REQUIRE(expected_context->actor == b);
    auto expected = app.game();
    AiStepPresentation details;
    auto action = step_ai(expected, &details);
    REQUIRE(action);
    app.update(0);
    CHECK(serialize_game(app.game()) == serialize_game(expected));
    app.update(0);
    CHECK(serialize_game(app.game()) == serialize_game(expected));
    const auto event = app.take_event();
    REQUIRE(event);
    CHECK(event->action == action->kind);
    CHECK(event->dice == details.dice);
    CHECK(event->after == snapshot(expected));
}

TEST_CASE("Application rejects unavailable actions and replacement clears presentation", "[app]") {
    Controller app(setup());
    const auto before = serialize_game(app.game());
    CHECK_FALSE(app.submit(*decision_context(app.game()), {DecisionKind::purchase}));
    CHECK(serialize_game(app.game()) == before);
    REQUIRE(app.submit(*decision_context(app.game()), {DecisionKind::roll_order}));
    const auto prefs = Preferences{Speed::slow, false, false};
    app.set_preferences(prefs);
    app.replace_game(setup());
    CHECK(app.ready());
    CHECK_FALSE(app.take_event());
    CHECK(app.preferences().speed == Speed::slow);
    CHECK_FALSE(app.preferences().sound);
    CHECK(serialize_game(app.game()) == before);
}

TEST_CASE("App host clock is independent of presentation preference", "[app]") {
    auto rules = make_rule_preset(RulePreset::timed_game, 90000).rules;
    auto g = setup(false, rules);
    start(g);
    Controller app(g, {Speed::very_slow});
    REQUIRE(app.submit(*decision_context(app.game()), {DecisionKind::roll_movement}));
    CHECK_FALSE(app.ready());
    app.update(123);
    CHECK(app.game().timer().elapsed_ms == 123);
    CHECK_FALSE(app.ready());
    REQUIRE(app.take_event());
    app.skip_delay();
    CHECK(app.ready());
    CHECK(app.game().timer().elapsed_ms == 123);
}

TEST_CASE("Auction pacing retains one second even with animations disabled", "[app]") {
    auto g = setup();
    start(g);
    g.roll_movement(a, DiceRoll{1, 2});
    g.decline_landing(a);
    Controller app(g, {Speed::very_fast, false});
    REQUIRE(app.submit(*decision_context(app.game()), {DecisionKind::auction_pass}));
    REQUIRE(app.take_event());
    app.update(999);
    CHECK_FALSE(app.ready());
    app.update(1);
    CHECK(app.ready());
}

TEST_CASE("Application hides only the historical income-tax chooser's net worth","[app][tax]") {
    SetupRules rules;rules.income_tax_mode=IncomeTaxMode::choice;rules.advanced_controls_enabled=true;
    auto game=setup(false,rules);start(game);
    game.advanced_relocate(a,game.board().at_position(1).id);
    (void)game.roll_movement(a,DiceRoll{1,2});
    REQUIRE(game.pending_landing()->space==game.board().at_position(4).id);
    const auto bytes=serialize_game(game);
    CHECK(net_worth_hidden(game,a));
    CHECK_FALSE(visible_net_worth(game,a));
    CHECK_FALSE(net_worth_hidden(game,b));
    CHECK(visible_net_worth(game,b)==game.book_net_worth(b));
    CHECK(serialize_game(game)==bytes);
    (void)game.resolve_tax_landing(a,TaxChoice::flat);
    CHECK_FALSE(net_worth_hidden(game,a));
    CHECK(visible_net_worth(game,a)==game.book_net_worth(a));
}

TEST_CASE("Movement presentation uses actual square steps and blocks subsequent decisions", "[app][pacing]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto g=setup(false,rules);start(g);
    const auto pos=[&](std::size_t i){return g.board().at_position(i).id;};
    g.advanced_relocate(a,pos(37));
    g.advanced_set_next_throw(a,DiceRoll{3,4});
    const auto expected=[&] {auto next=g;(void)next.roll_movement(a);return serialize_game(next);}();
    for(const auto speed:{Speed::very_fast,Speed::fast,Speed::normal,Speed::slow,Speed::very_slow}) {
        Controller app(g,{speed,true});
        REQUIRE(app.submit(*decision_context(app.game()),{DecisionKind::roll_movement}));
        REQUIRE(app.take_event());
        CHECK(serialize_game(app.game())==expected);
        CHECK(app.game().player(a).location==pos(4));
        const auto delay=movement_step_ms(speed);
        if(delay==0) {CHECK_FALSE(app.displayed_token());CHECK(app.ready());continue;}
        REQUIRE(app.displayed_token());
        CHECK(app.displayed_token()->location==pos(37));
        for(std::size_t i=1;i<7;++i) {
            app.update(delay-1);
            REQUIRE(app.displayed_token());
            CHECK(app.displayed_token()->location==pos((37+i-1)%40));
            app.update(1);
            REQUIRE(app.displayed_token());
            CHECK(app.displayed_token()->location==pos((37+i)%40));
            CHECK(app.human_actions().empty());
        }
        app.update(delay);
        CHECK_FALSE(app.displayed_token());
        CHECK(serialize_game(app.game())==expected);
        CHECK_FALSE(app.ready()); // ordinary post-movement presentation delay
        app.skip_delay();
        CHECK(app.ready());
    }
    CHECK(movement_step_ms(Speed::normal)==200);
    Controller disabled(g,{Speed::very_slow,false});
    REQUIRE(disabled.submit(*decision_context(disabled.game()),{DecisionKind::roll_movement}));
    REQUIRE(disabled.take_event());
    CHECK_FALSE(disabled.displayed_token());
    CHECK(disabled.ready());

    Controller skipped(g);
    REQUIRE(skipped.submit(*decision_context(skipped.game()),{DecisionKind::roll_movement}));
    REQUIRE(skipped.take_event());
    REQUIRE(skipped.displayed_token());
    skipped.skip_delay();
    CHECK_FALSE(skipped.displayed_token());
    CHECK(skipped.ready());
    CHECK(serialize_game(skipped.game())==expected);
}

TEST_CASE("Movement presentation reaches Go To Jail before the jail transfer", "[app][pacing]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto g=setup(false,rules);start(g);
    const auto pos=[&](std::size_t i){return g.board().at_position(i).id;};
    g.advanced_relocate(a,pos(27));
    g.advanced_set_next_throw(a,DiceRoll{1,2});
    Controller app(g);
    REQUIRE(app.submit(*decision_context(app.game()),{DecisionKind::roll_movement}));
    auto event=app.take_event();
    REQUIRE(event);
    REQUIRE(event->movement);
    CHECK(event->movement->forward_distance==3);
    CHECK(app.game().player(a).jailed);
    app.update(600);
    REQUIRE(app.displayed_token());
    CHECK(app.displayed_token()->location==pos(30));
    CHECK_FALSE(app.displayed_token()->jailed);
    app.update(200);
    CHECK_FALSE(app.displayed_token());
    CHECK(app.game().player(a).location==pos(10));
}

TEST_CASE("A full circuit does not collapse movement presentation to zero", "[app][pacing]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.dice_sides=20;
    auto g=setup(false,rules);start(g);
    g.advanced_set_next_throw(a,DiceRoll{20,20});
    Controller app(g,{Speed::fast,true});
    REQUIRE(app.submit(*decision_context(app.game()),{DecisionKind::roll_movement}));
    REQUIRE(app.take_event());
    REQUIRE(app.displayed_token());
    const auto first=app.displayed_token()->location;
    CHECK(app.game().player(a).location==first);
    app.update(80*39);
    REQUIRE(app.displayed_token());
    CHECK(app.displayed_token()->location==g.board().at_position(39).id);
    app.update(80);
    CHECK_FALSE(app.displayed_token());
}

TEST_CASE("UK board profile localizes destinations and preserves native game saves","[app][board]") {
    auto board=make_uk_board();
    CHECK(board.profile_id()=="uk-classic");
    CHECK(board.currency()=="GBP ");
    CHECK(board.at_position(1).name=="Old Kent Road");
    CHECK(board.at_position(6).name=="The Angel Islington");
    CHECK(board.at_position(39).name=="Mayfair");
    CHECK(std::get<StreetRents>(board.at_position(3).deed->rents).by_level[1]==20);
    CHECK(std::get<StreetRents>(board.at_position(29).deed->rents).by_level[0]==24);
    for(auto edition:{CardEdition::original,CardEdition::revision_2008,CardEdition::latest}) {
        DeckSetup deck;deck.edition=edition;
        auto chance=make_deck(board,DeckKind::chance,deck,42);
        for(const auto& card:chance.definitions) {
            CHECK(card.description.find('$')==std::string::npos);
            if(card.target) CHECK(card.description.find(board.by_id(*card.target).name)!=std::string::npos);
        }
    }
    auto game=GameState(board,{},{{"A",ControllerKind::human,{}},{"B",ControllerKind::random_ai,{}}},42);
    const auto bytes=serialize_game(game);
    const auto restored=deserialize_game(bytes);
    CHECK(restored.board().profile_id()=="uk-classic");
    CHECK(restored.board().at_position(39).name=="Mayfair");
    CHECK(serialize_game(restored)==bytes);
}
