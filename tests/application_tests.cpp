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
