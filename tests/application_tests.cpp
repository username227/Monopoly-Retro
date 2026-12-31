#include "property_game/application.hpp"
#include "property_game/save_game.hpp"
#include "property_game/rule_configuration.hpp"
#include <catch2/catch_test_macros.hpp>
#include <chrono>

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
        const auto event=app.take_event();REQUIRE(event);
        REQUIRE(go_credit(*event));CHECK(go_credit(*event)->amount==200);
        CHECK(serialize_game(app.game())==expected);
        CHECK(app.game().player(a).location==pos(4));
        const auto delay=movement_step_ms(speed);
        if(delay==0) {CHECK_FALSE(app.displayed_token());CHECK_FALSE(app.pending_go_credit());CHECK(app.ready());continue;}
        REQUIRE(app.pending_go_credit());CHECK(app.pending_go_credit()->amount==200);
        REQUIRE(app.displayed_token());
        CHECK(app.displayed_token()->location==pos(37));
        for(std::size_t i=1;i<7;++i) {
            app.update(delay-1);
            REQUIRE(app.displayed_token());
            CHECK(app.displayed_token()->location==pos((37+i-1)%40));
            app.update(1);
            REQUIRE(app.displayed_token());
            CHECK(app.displayed_token()->location==pos((37+i)%40));
            CHECK(app.pending_go_credit().has_value()==(i<3));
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
    CHECK_FALSE(skipped.pending_go_credit());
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
    app.update(400);
    REQUIRE(app.displayed_token());CHECK_FALSE(app.displayed_token()->jail_landing);
    app.update(200);
    REQUIRE(app.displayed_token());
    CHECK(app.displayed_token()->location==pos(30));
    CHECK(app.displayed_token()->jail_landing);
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

namespace {
using D=DecisionKind;
using P=TurnPhase;
Controller interactive(GameState game) {
    return Controller(std::move(game),{Speed::very_fast,false},TurnFlow::interactive);
}
void drain(Controller& app) {
    while(app.take_event()) {}
}
void step(Controller& app) {app.update(0);drain(app);}
void end_window(GameState& g) {
    if(g.phase()==P::awaiting_turn_end) g.continue_turn(*g.current_player());
    if(g.phase()==P::between_turns) g.continue_turn(*g.current_player());
}
}

TEST_CASE("Interactive ordinary rent requires only roll and end turn across timing modes","[app][flow]") {
    for(auto timing:{TransactionTiming::before_roll,TransactionTiming::own_turn,TransactionTiming::between_and_own_turn}) {
        SetupRules rules;rules.advanced_controls_enabled=true;rules.construction_timing=timing;rules.trade_timing=timing;
        auto g=setup(false,rules);start(g);
        (void)g.roll_movement(a,DiceRoll{2,3});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
        g.advanced_set_next_throw(b,DiceRoll{2,3});
        const auto cash=g.player(b).cash;
        auto app=interactive(g);
        REQUIRE(app.advance());drain(app);
        REQUIRE(app.game().phase()==P::awaiting_landing);
        step(app); // mandatory rent
        CHECK(app.game().player(b).cash==cash-25);
        CHECK(app.game().completed_moves()==2);
        if(timing==TransactionTiming::before_roll) CHECK(app.waiting_for_end_ack());
        else CHECK(app.game().phase()==P::awaiting_turn_end);
        REQUIRE(app.advance());drain(app);step(app);
        CHECK_FALSE(app.waiting_for_end_ack());
        CHECK(app.game().phase()==P::awaiting_roll);
        CHECK(app.game().current_player()==a);
        CHECK(app.game().completed_moves()==2);
    }
}

TEST_CASE("Interactive purchase never auto-selects even at zero pacing","[app][flow]") {
    for(bool auctions:{false,true}) {
        SetupRules rules;rules.auctions_enabled=auctions;rules.advanced_controls_enabled=true;
        auto g=setup(false,rules);start(g);g.advanced_set_next_throw(a,DiceRoll{1,2});
        auto app=interactive(g);
        REQUIRE(app.advance());drain(app);
        const auto before=serialize_game(app.game());
        for(int i=0;i<5;++i) {step(app);CHECK_FALSE(app.advance());}
        CHECK(serialize_game(app.game())==before);
        REQUIRE(app.submit(*decision_context(app.game()),{D::decline_purchase}));drain(app);
        CHECK(app.game().phase()==(auctions?P::awaiting_auction:P::awaiting_turn_end));
        CHECK_FALSE(app.game().property(g.board().at_position(3).id).owner);
    }
}

TEST_CASE("Interactive historical tax choice is not automatic","[app][flow]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.income_tax_mode=IncomeTaxMode::choice;
    auto g=setup(false,rules);start(g);
    g.advanced_relocate(a,g.board().at_position(1).id);g.advanced_set_next_throw(a,DiceRoll{1,2});
    auto app=interactive(g);REQUIRE(app.advance());drain(app);
    const auto before=serialize_game(app.game());step(app);CHECK_FALSE(app.advance());
    CHECK(serialize_game(app.game())==before);
    REQUIRE(app.submit(*decision_context(app.game()),{D::tax_flat}));drain(app);
    CHECK(app.game().phase()==P::awaiting_turn_end);
}

TEST_CASE("Interactive card event contains only the actual drawn card and resolves mandatory draw","[app][flow]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test bank reward",CardAction::collect_bank,50,0,{}}}};
    auto g=setup(false,rules);start(g);g.advanced_set_next_throw(a,DiceRoll{3,4});
    auto app=interactive(g);REQUIRE(app.advance());drain(app);app.update(0);
    const auto event=app.take_event();REQUIRE(event);REQUIRE(event->card);REQUIRE(event->card->card);
    CHECK(event->action==D::draw_card);CHECK(event->card->card->description=="Test bank reward");
    CHECK(app.game().player(a).cash==1550);
    CHECK(app.game().phase()==P::awaiting_turn_end);
}

TEST_CASE("Interactive doubles resolve without ending the mover's turn","[app][flow]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto g=setup(false,rules);start(g);g.advanced_set_next_throw(a,DiceRoll{5,5});
    auto app=interactive(g);REQUIRE(app.advance());drain(app);step(app);
    CHECK(app.game().current_player()==a);CHECK(app.game().phase()==P::awaiting_roll);
    CHECK_FALSE(app.waiting_for_end_ack());CHECK(app.game().consecutive_doubles()==1);
}

TEST_CASE("Pause and construction requests wait for safe boundaries and freeze progression","[app][flow]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.require_complete_group=false;
    rules.require_even_building=false;
    auto g=setup(true,rules);start(g);
    (void)g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    // The AI has an unresolved no-action landing. Human request must not
    // affect that atomic landing, but can interrupt before the next roll.
    g.advanced_relocate(b,g.board().at_position(17).id);
    (void)g.roll_movement(b,DiceRoll{1,2});
    auto app=interactive(g);
    app.request_transaction(TransactionKind::construction);app.request_pause(true);
    CHECK_FALSE(app.open_transaction());CHECK(app.pause_pending());
    CHECK(app.transaction_actions(a).empty());
    step(app);step(app);
    CHECK(app.paused());CHECK(app.game().phase()==P::awaiting_turn_end);
    const auto held=serialize_game(app.game());app.update(5000);CHECK(serialize_game(app.game())==held);
    app.request_pause(false);
    step(app);app.update(0);drain(app);app.update(0);
    REQUIRE(app.open_transaction()==TransactionKind::construction);
    CHECK(app.game().phase()==P::between_turns);
    const auto deed=g.board().at_position(3).id;
    REQUIRE(app.submit_transaction(a,{D::build,deed}));drain(app);
    CHECK(app.game().property(deed).development_costs.size()==1);
    const auto locked=serialize_game(app.game());app.update(10000);CHECK(serialize_game(app.game())==locked);
    CHECK_FALSE(app.advance());
    app.close_transaction();step(app);
    CHECK(app.game().phase()==P::awaiting_roll);
}

TEST_CASE("Independent transaction timing and non-current human trade gate","[app][flow]") {
    SetupRules rules;rules.construction_timing=TransactionTiming::before_roll;
    rules.trade_timing=TransactionTiming::between_and_own_turn;
    auto g=setup(true,rules);start(g);
    (void)g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));
    g.continue_turn(a);
    REQUIRE(g.phase()==P::between_turns);
    auto app=interactive(g);
    CHECK(app.transaction_actors(TransactionKind::construction).empty());
    CHECK(app.transaction_actors(TransactionKind::mortgage).empty());
    CHECK(app.transaction_actors(TransactionKind::trade)==std::vector<PlayerId>{a});
    app.request_transaction(TransactionKind::trade);
    REQUIRE(app.open_transaction()==TransactionKind::trade);
    TradeTerms terms;terms.proposer=a;terms.recipient=b;terms.offered.deeds={g.board().at_position(3).id};terms.requested.cash=100;
    const auto preview=app.game().preview_trade(terms);
    auto stale=preview;stale.accounts[0].cash_after+=1;
    const auto before=serialize_game(app.game());
    CHECK_FALSE(app.submit_trade(terms,stale));CHECK(serialize_game(app.game())==before);
    REQUIRE(app.submit_trade(terms,preview));drain(app);
    CHECK_FALSE(app.open_transaction());CHECK(app.game().phase()==P::awaiting_trade);
    CHECK(app.game().pending_trade()->preview.terms==terms);
}

TEST_CASE("Only the active bidder can open a financing window during an auction","[app][flow]") {
    auto g=setup();start(g);(void)g.roll_movement(a,DiceRoll{1,2});g.decline_landing(a);
    auto app=interactive(g);app.request_transaction(TransactionKind::mortgage);
    CHECK(app.open_transaction()==TransactionKind::mortgage);CHECK(app.transaction_actors(TransactionKind::mortgage)==std::vector<PlayerId>{a});
    CHECK_FALSE(app.submit_transaction(a,{D::debt_mortgage,g.board().at_position(3).id}));
    CHECK_FALSE(app.advance());
    CHECK(app.game().phase()==P::awaiting_auction);
}

TEST_CASE("Interactive Speed Die destination remains an explicit decision","[app][flow]") {
    SetupRules rules;rules.speed_die_enabled=true;rules.auctions_enabled=false;
    rules.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Test forward to start",CardAction::forward,0,0,static_cast<SpaceId>(0),true}}};
    auto g=setup(false,rules);start(g);
    (void)g.roll_movement(a,DiceRoll{1,1});(void)g.draw_card(a);g.resolve_no_action_landing(a);
    REQUIRE(g.speed_die_active(a));(void)g.roll_movement(a,DiceRoll{2,3},SpeedFace::bus);
    auto app=interactive(g);
    const auto before=serialize_game(app.game());step(app);CHECK_FALSE(app.advance());
    CHECK(serialize_game(app.game())==before);
    REQUIRE(app.submit(*decision_context(app.game()),{D::choose_speed_destination,g.board().at_position(3).id}));
    drain(app);CHECK(app.game().phase()==P::awaiting_landing);
}

TEST_CASE("Interactive card choice waits for an explicit answer","[app][flow]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    rules.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test pay or chance",CardAction::pay_or_chance,10,0,{}}}};
    auto g=setup(false,rules);start(g);g.advanced_set_next_throw(a,DiceRoll{1,1});
    auto app=interactive(g);REQUIRE(app.advance());drain(app);step(app);
    REQUIRE(app.game().phase()==P::awaiting_card_choice);
    REQUIRE(app.waiting_for_card_ack());
    REQUIRE(app.acknowledge_card());
    const auto before=serialize_game(app.game());step(app);CHECK_FALSE(app.advance());
    CHECK(serialize_game(app.game())==before);
    REQUIRE(app.submit(*decision_context(app.game()),{D::card_pay}));drain(app);
    CHECK(app.game().player(a).cash==1490);
}

TEST_CASE("Interactive mortgage operation remains locked to a legal pre-roll human seat","[app][flow]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.construction_timing=TransactionTiming::between_and_own_turn;
    auto g=setup(false,rules);start(g);
    (void)g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    g.advanced_relocate(b,g.board().at_position(17).id);(void)g.roll_movement(b,DiceRoll{1,2});g.resolve_no_action_landing(b);end_window(g);
    auto app=interactive(g);const auto deed=g.board().at_position(3).id;
    app.request_transaction(TransactionKind::mortgage);REQUIRE(app.open_transaction()==TransactionKind::mortgage);
    CHECK_FALSE(app.submit_transaction(b,{D::debt_mortgage,deed}));
    const auto cash=app.game().player(a).cash;
    REQUIRE(app.submit_transaction(a,{D::debt_mortgage,deed}));drain(app);
    REQUIRE(app.game().property(deed).mortgage_principal);
    CHECK(app.game().player(a).cash==cash+30);
    REQUIRE(app.submit_transaction(a,{D::redeem,deed}));drain(app);
    CHECK_FALSE(app.game().property(deed).mortgage_principal);
    CHECK(app.game().player(a).cash==cash-3);
    app.close_transaction();CHECK(app.game().phase()==P::awaiting_roll);
}

TEST_CASE("Own-turn trade timing permits a human offer to the current AI, but before-roll-only does not","[app][flow]") {
    for(auto timing:{TransactionTiming::before_roll,TransactionTiming::own_turn}) {
        SetupRules rules;rules.construction_timing=TransactionTiming::before_roll;rules.trade_timing=timing;
        auto g=setup(true,rules);start(g);
        (void)g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
        REQUIRE(g.current_player()==b);REQUIRE(g.phase()==P::awaiting_roll);
        auto app=interactive(g);app.request_transaction(TransactionKind::trade);
        CHECK(app.open_transaction().has_value()==(timing==TransactionTiming::own_turn));
        CHECK(app.transaction_actors(TransactionKind::construction).empty());
        if(app.open_transaction()) {
            TradeTerms terms;terms.proposer=a;terms.recipient=b;terms.offered.deeds={g.board().at_position(3).id};terms.requested.cash=50;
            REQUIRE(app.submit_trade(terms,app.game().preview_trade(terms)));drain(app);
            CHECK(app.game().phase()==P::awaiting_trade);
        }
    }
}

TEST_CASE("Purchase financing holds the landing and exposes only authorized mortgages","[app][flow]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.auctions_enabled=true;
    auto g=setup(false,rules);start(g);
    const auto rail=g.board().at_position(5).id;
    const auto target=g.board().at_position(8).id;
    (void)g.roll_movement(a,DiceRoll{2,3});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    (void)g.roll_movement(b,DiceRoll{1,2});g.purchase_landing(b,g.preview_purchase(b));end_window(g);
    g.advanced_set_cash(a,50);
    (void)g.roll_movement(a,DiceRoll{1,2});
    REQUIRE(g.pending_landing()->space==target);
    REQUIRE_FALSE(g.can_purchase_landing(a));
    auto app=interactive(g);
    const auto before=serialize_game(app.game());
    CHECK(app.transaction_actors(TransactionKind::construction).empty());
    CHECK(app.transaction_actors(TransactionKind::trade).empty());
    CHECK(app.transaction_actors(TransactionKind::mortgage)==std::vector<PlayerId>{a});
    app.request_transaction(TransactionKind::mortgage);
    REQUIRE(app.open_transaction()==TransactionKind::mortgage);
    CHECK(serialize_game(app.game())==before);
    CHECK_FALSE(app.submit_transaction(b,{D::debt_mortgage,g.board().at_position(3).id}));
    CHECK_FALSE(app.submit_transaction(a,{D::build,rail}));
    REQUIRE(app.submit_transaction(a,{D::debt_mortgage,rail}));drain(app);
    CHECK(app.game().player(a).cash==150);
    CHECK(app.game().can_purchase_landing(a));
    CHECK(app.transaction_error(a,{D::redeem,rail}).has_value());
    CHECK(app.transaction_error(a,{D::debt_mortgage,rail}).has_value());
    const auto funded=serialize_game(app.game());
    app.update(10000);CHECK_FALSE(app.advance());
    app.close_transaction();step(app);
    CHECK(serialize_game(app.game())==funded);
    CHECK(app.game().pending_landing()->space==target);
    REQUIRE(app.submit(*decision_context(app.game()),{D::purchase}));drain(app);
    CHECK(app.game().property(target).owner==a);
}

TEST_CASE("Confirmed multi-asset counteroffer preserves all assets until explicit acceptance","[app][trade]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test release",CardAction::release_card,0,0,{}}}};
    rules.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,{{2,"Test release",CardAction::release_card,0,0,{}}}};
    auto g=setup(false,rules);start(g);
    const auto at=[&](std::size_t n){return g.board().at_position(n).id;};
    const auto land=[&](PlayerId id,std::size_t n) {
        g.advanced_relocate(id,at((n+37)%40));
        (void)g.roll_movement(id,DiceRoll{1,2});
    };
    const auto buy=[&](PlayerId id,std::size_t n) {land(id,n);g.purchase_landing(id,g.preview_purchase(id));end_window(g);};
    buy(a,3);buy(b,5);buy(a,6);buy(b,8);
    land(a,7);(void)g.draw_card(a);end_window(g);
    land(b,17);(void)g.draw_card(b);end_window(g);
    REQUIRE(g.player(a).jail_cards.size()==1);REQUIRE(g.player(b).jail_cards.size()==1);
    g.mortgage(a,at(3));
    const TradeTerms terms{a,b,{25,{at(3),at(6)},g.player(a).jail_cards},
        {50,{at(5),at(8)},g.player(b).jail_cards},{{at(3),MortgageTransferChoice::retain}}};
    auto app=interactive(g);app.request_transaction(TransactionKind::trade);
    REQUIRE(app.submit_trade(terms,app.game().preview_trade(terms)));drain(app);
    const auto id=app.game().pending_trade()->id;
    const TradeTerms counter{b,a,{60,terms.requested.deeds,terms.requested.jail_cards},terms.offered,
        {{at(3),MortgageTransferChoice::redeem}}};
    const auto preview=app.game().preview_trade(counter);
    CHECK(preview.mortgages.front().redeemed);
    const auto before=serialize_game(app.game());
    CHECK_FALSE(app.submit_counter(id+1,counter,preview));
    CHECK_FALSE(app.respond_trade(a,id,true));
    auto stale=preview;stale.accounts[0].cash_after+=1;
    CHECK_FALSE(app.submit_counter(id,counter,stale));
    CHECK(serialize_game(app.game())==before);
    REQUIRE(app.submit_counter(id,counter,preview));drain(app);
    CHECK(app.game().pending_trade()->round==2);
    CHECK(app.game().property(at(3)).owner==a);
    CHECK(app.game().player(a).jail_cards==terms.offered.jail_cards);
    CHECK_FALSE(app.respond_trade(a,id,true));
    const auto final_id=app.game().pending_trade()->id;
    CHECK_FALSE(app.respond_trade(b,final_id,true));
    REQUIRE(app.respond_trade(a,final_id,true));drain(app);
    CHECK_FALSE(app.game().pending_trade());
    CHECK(app.game().property(at(3)).owner==b);
    CHECK_FALSE(app.game().property(at(3)).mortgage_principal);
    CHECK(app.game().property(at(6)).owner==b);
    CHECK(app.game().property(at(5)).owner==a);
    CHECK(app.game().property(at(8)).owner==a);
    CHECK(app.game().player(a).jail_cards==terms.requested.jail_cards);
    CHECK(app.game().player(b).jail_cards==terms.offered.jail_cards);
    CHECK(app.game().player(b).cash==preview.accounts[0].cash_after);
    CHECK(app.game().player(a).cash==preview.accounts[1].cash_after);
    CHECK_FALSE(app.respond_trade(a,final_id,true));
}

TEST_CASE("Custom auction bids honor minimum cash actor and configurable delay","[app][auction]") {
    auto g=setup();start(g);g.roll_movement(a,DiceRoll{1,2});g.decline_landing(a);
    Controller app(g,{Speed::normal,true,true,0},TurnFlow::interactive);
    const auto ctx=*decision_context(g);
    const auto before=serialize_game(g);
    CHECK_FALSE(app.submit_bid(ctx,0));
    CHECK_FALSE(app.submit_bid(ctx,1501));
    auto wrong=ctx;wrong.actor=b;
    CHECK_FALSE(app.submit_bid(wrong,25));
    CHECK(serialize_game(app.game())==before);
    REQUIRE(app.submit_bid(ctx,25));auto event=app.take_event();REQUIRE(event);
    CHECK(event->bid_amount==25);CHECK(app.ready());
    CHECK_FALSE(app.submit_bid(ctx,50));
    REQUIRE(app.submit_bid(*decision_context(app.game()),40));drain(app);
    REQUIRE(app.submit(*decision_context(app.game()),{D::auction_pass}));drain(app);
    CHECK(app.game().property(g.board().at_position(3).id).owner==b);
    CHECK(app.game().player(b).cash==1460);
}

TEST_CASE("Debt financing is debtor-only and auto pays after sufficient mortgage","[app][debt]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.auctions_enabled=false;rules.income_tax_mode=IncomeTaxMode::flat;
    auto g=setup(false,rules);start(g);
    const auto at=[&](std::size_t n){return g.board().at_position(n).id;};
    g.roll_movement(a,DiceRoll{2,3});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    g.advanced_relocate(b,at(7));g.roll_movement(b,DiceRoll{1,2});(void)g.resolve_no_action_landing(b);end_window(g);
    g.advanced_set_cash(a,150);g.advanced_relocate(a,at(1));g.roll_movement(a,DiceRoll{1,2});(void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());auto app=interactive(g);
    CHECK(app.transaction_actors(TransactionKind::mortgage)==std::vector<PlayerId>{a});
    CHECK(app.transaction_actors(TransactionKind::trade)==std::vector<PlayerId>{a});
    app.request_transaction(TransactionKind::mortgage);REQUIRE(app.open_transaction());
    CHECK_FALSE(app.submit_transaction(b,{D::debt_mortgage,at(5)}));
    REQUIRE(app.submit_transaction(a,{D::debt_mortgage,at(5)}));drain(app);
    CHECK_FALSE(app.open_transaction());app.update(0);
    const auto paid=app.take_event();REQUIRE(paid);REQUIRE(paid->tax_payment);
    CHECK(paid->tax_payment->obligation.cause==PaymentCause::income_tax);
    CHECK(paid->tax_payment->paid==200);
    CHECK_FALSE(app.game().pending_debt());
    CHECK(app.game().player(a).cash==50);
}

TEST_CASE("Bankruptcy requires explicit matching confirmation","[app][debt]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.income_tax_mode=IncomeTaxMode::flat;
    auto g=setup(false,rules);start(g);
    g.advanced_set_cash(a,0);g.advanced_relocate(a,g.board().at_position(1).id);
    g.roll_movement(a,DiceRoll{1,2});(void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());auto app=interactive(g);
    const auto context=*decision_context(g);const auto preview=g.preview_bankruptcy(a);
    auto stale=preview;stale.written_off+=1;
    CHECK_FALSE(app.submit(context,{D::bankruptcy}));
    CHECK_FALSE(app.confirm_bankruptcy(context,stale));
    CHECK(serialize_game(app.game())==serialize_game(g));
    REQUIRE(app.confirm_bankruptcy(context,preview));
    CHECK_FALSE(app.game().player(a).active);
}

TEST_CASE("Auction funding protects the leader and permits only the current bidder's assets","[app][auction]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto g=setup(false,rules);start(g);
    const auto at=[&](std::size_t n){return g.board().at_position(n).id;};
    g.roll_movement(a,DiceRoll{2,3});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    g.roll_movement(b,DiceRoll{1,2});g.purchase_landing(b,g.preview_purchase(b));end_window(g);
    g.roll_movement(a,DiceRoll{1,2});g.decline_landing(a);g.bid(a,25);
    auto app=interactive(g);app.request_transaction(TransactionKind::mortgage);
    REQUIRE(app.open_transaction());CHECK(app.transaction_actors(TransactionKind::mortgage)==std::vector<PlayerId>{b});
    CHECK_FALSE(app.submit_transaction(a,{D::debt_mortgage,at(5)}));
    REQUIRE(app.submit_transaction(b,{D::debt_mortgage,at(3)}));drain(app);
    REQUIRE(app.game().auction());CHECK(app.game().auction()->leader==a);
    CHECK(app.game().auction()->high_bid==25);CHECK(app.game().player(a).cash==g.player(a).cash);
    app.close_transaction();REQUIRE(app.submit_bid(*decision_context(app.game()),40));drain(app);
    CHECK(app.game().auction()->leader==b);
}

TEST_CASE("Accepted debtor trade resumes the same debt and settles automatically","[app][debt][trade]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.income_tax_mode=IncomeTaxMode::flat;
    auto g=setup(false,rules);start(g);
    const auto at=[&](std::size_t n){return g.board().at_position(n).id;};
    g.roll_movement(a,DiceRoll{2,3});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    g.advanced_relocate(b,at(7));g.roll_movement(b,DiceRoll{1,2});(void)g.resolve_no_action_landing(b);end_window(g);
    g.advanced_set_cash(a,50);g.advanced_relocate(a,at(1));g.roll_movement(a,DiceRoll{1,2});(void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());auto app=interactive(g);
    app.request_transaction(TransactionKind::trade);REQUIRE(app.open_transaction()==TransactionKind::trade);
    TradeTerms terms;terms.proposer=a;terms.recipient=b;terms.offered.deeds={at(5)};terms.requested.cash=175;
    const auto quote=g.preview_trade(terms);
    REQUIRE(app.submit_trade(terms,quote));drain(app);
    const auto id=app.game().pending_trade()->id;
    REQUIRE(app.respond_trade(b,id,true));drain(app);
    CHECK(app.game().pending_debt()==g.pending_debt());step(app);
    CHECK_FALSE(app.game().pending_debt());CHECK(app.game().player(a).cash==25);
    CHECK(app.game().property(at(5)).owner==b);
}


TEST_CASE("Card acknowledgment pauses time and gates chained movement without mutating the engine","[app][pacing]") {
    auto rules=make_rule_preset(RulePreset::timed_game,90000).rules;
    rules.advanced_controls_enabled=true;
    rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Back three",CardAction::backward,3,0,{}}}};
    auto g=setup(false,rules);start(g);
    const auto at=[&](std::size_t n){return g.board().at_position(n).id;};
    g.advanced_relocate(a,at(33));
    (void)g.roll_movement(a,DiceRoll{1,2}); // Chance at 36
    Controller app(g,{Speed::normal,true},TurnFlow::interactive);
    app.update(0);
    const auto event=app.take_event();REQUIRE(event);REQUIRE(event->path);
    CHECK(event->path->kind==TravelKind::backward);CHECK(event->path->steps==3);
    REQUIRE(app.waiting_for_card_ack());REQUIRE(app.displayed_token());
    CHECK(app.displayed_token()->location==at(36));
    const auto bytes=serialize_game(app.game());
    app.update(60000);
    CHECK(serialize_game(app.game())==bytes);
    CHECK(app.game().timer().elapsed_ms==g.timer().elapsed_ms);
    CHECK(app.human_actions().empty());
    REQUIRE(app.advance());CHECK_FALSE(app.waiting_for_card_ack());
    CHECK(serialize_game(app.game())==bytes);
    app.update(200);REQUIRE(app.displayed_token());CHECK(app.displayed_token()->location==at(35));
    app.update(400);CHECK_FALSE(app.displayed_token());
    app.update(300); // Community Chest at 33
    const auto next=app.take_event();REQUIRE(next);REQUIRE(next->card);
    CHECK(next->card->deck==DeckKind::community_chest);
    CHECK(app.waiting_for_card_ack());
}

TEST_CASE("Dice animation is independent of token movement and authoritative RNG","[app][pacing]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto g=setup(false,rules);start(g);g.advanced_set_next_throw(a,DiceRoll{3,4});
    auto expected=g;(void)expected.roll_movement(a);
    Preferences prefs{Speed::very_fast,false};prefs.dice_animation=true;
    Controller app(g,prefs);
    REQUIRE(app.advance());const auto event=app.take_event();REQUIRE(event);
    CHECK(event->dice==DiceRoll{3,4});
    CHECK(app.animated_dice().has_value());CHECK_FALSE(app.displayed_token());
    app.update(649);CHECK(app.animated_dice().has_value());CHECK_FALSE(app.ready());
    app.update(1);CHECK_FALSE(app.animated_dice());CHECK(app.ready());
    CHECK(serialize_game(app.game())==serialize_game(expected));
    prefs.speed=Speed::normal;prefs.animations=true;
    Controller travel(g,prefs);REQUIRE(travel.advance());REQUIRE(travel.take_event());
    travel.update(649);REQUIRE(travel.displayed_token());CHECK(travel.displayed_token()->location==g.player(a).location);
    travel.update(201);REQUIRE(travel.displayed_token());CHECK(travel.displayed_token()->location==g.board().at_position(1).id);
}

TEST_CASE("A rent event reports actual settlement exactly once","[app][pacing]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto g=setup(false,rules);start(g);
    (void)g.roll_movement(a,DiceRoll{2,3});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    (void)g.roll_movement(b,DiceRoll{2,3});
    auto app=interactive(g);app.update(0);
    const auto event=app.take_event();REQUIRE(event);REQUIRE(event->rent_payment);
    CHECK(event->rent_payment->payer==b);CHECK(event->rent_payment->recipient==a);
    CHECK(event->rent_payment->amount==25);
    REQUIRE(app.advance());drain(app);app.update(0);
    if(const auto next=app.take_event()) CHECK_FALSE(next->rent_payment);
    app.replace_game(app.game());app.update(0);
    if(const auto next=app.take_event()) CHECK_FALSE(next->rent_payment);
}


TEST_CASE("Percentage income tax reports the actual amount after choice only","[app][tax]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.income_tax_mode=IncomeTaxMode::choice;
    auto g=setup(false,rules);start(g);
    g.advanced_set_cash(a,1170);
    g.advanced_relocate(a,g.board().at_position(1).id);
    g.roll_movement(a,DiceRoll{1,2});
    auto app=interactive(g);
    CHECK(net_worth_hidden(app.game(),a));
    CHECK_FALSE(app.take_event());
    REQUIRE(app.submit(*decision_context(app.game()),{D::tax_percentage}));
    const auto event=app.take_event();REQUIRE(event);REQUIRE(event->tax_payment);
    CHECK(event->tax_payment->obligation.payer==a);
    CHECK(event->tax_payment->obligation.cause==PaymentCause::income_tax);
    CHECK(event->tax_payment->paid==117);
    CHECK(event->tax_payment->written_off==0);
    CHECK(app.game().player(a).cash==1053);
    CHECK_FALSE(net_worth_hidden(app.game(),a));
    REQUIRE(app.advance());app.update(0);
    if(const auto next=app.take_event()) CHECK_FALSE(next->tax_payment);
    app.replace_game(app.game());app.update(0);
    if(const auto next=app.take_event()) CHECK_FALSE(next->tax_payment);
}

namespace {
GameState cheat_fixture(bool human_owner,unsigned cheat_probability=100) {
    SetupRules rules;rules.cheating_enabled=true;
    auto profile=make_predefined_ai_profile("normal");
    profile.settings.cheat_probability=cheat_probability;
    profile.settings.observant=0;
    const PlayerSetup human{"Human",ControllerKind::human,{}};
    const PlayerSetup ai{"AI",ControllerKind::predefined_ai,"custom",profile};
    GameState g(make_us_board(),rules,human_owner?std::vector<PlayerSetup>{human,ai}:
        std::vector<PlayerSetup>{ai,human},42);
    start(g);
    g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));
    g.roll_movement(b,DiceRoll{1,2});
    return g;
}
}

TEST_CASE("Interactive human rent decision begins on arrival and expires without spending attempt","[app][cheating]") {
    auto g=cheat_fixture(false);
    auto app=interactive(g);
    CHECK_FALSE(app.game().pending_rent_decision());
    CHECK(app.human_actions().empty());
    app.update(0);
    REQUIRE(app.game().pending_rent_decision());
    CHECK(app.human_actions().size()==2);
    app.update(4999);
    REQUIRE(app.game().pending_rent_decision());
    CHECK_FALSE(app.persistence_ready());
    CHECK(app.game().pending_rent_decision()->elapsed_ms==4999);
    const auto amount=app.game().pending_rent_decision()->obligation.amount;
    app.request_pause(true);CHECK(app.pause_pending());CHECK_FALSE(app.paused());
    app.update(1);
    REQUIRE_FALSE(app.game().pending_rent_decision());
    const auto event=app.take_event();REQUIRE(event);REQUIRE(event->rent_payment);
    CHECK(event->rent_payment->amount==amount);CHECK(app.game().player(b).advanced.cheats_left==5);
    app.update(0);CHECK(app.paused());
}

TEST_CASE("Interactive challenge is invisible and Space collects rent immediately without advancing another move","[app][cheating]") {
    auto g=cheat_fixture(true);
    auto app=interactive(g);app.update(0);
    REQUIRE(app.game().pending_rent_challenge());
    const auto initial=app.take_event();REQUIRE(initial);CHECK_FALSE(initial->rent_payment);
    CHECK(app.human_actions().empty());
    const auto moves=app.game().completed_moves();
    const auto debt=app.game().pending_rent_challenge()->obligation;
    REQUIRE(app.advance());
    CHECK_FALSE(app.game().pending_rent_challenge());
    const auto event=app.take_event();REQUIRE(event);REQUIRE(event->rent_payment);
    CHECK(event->rent_payment->amount==debt.amount);
    CHECK(event->actor==b);
    CHECK(app.game().completed_moves()==moves+1);
}

TEST_CASE("Unchallenged AI rent evasion times out without payment or bill","[app][cheating]") {
    auto g=cheat_fixture(true);
    auto app=interactive(g);app.update(0);drain(app);
    REQUIRE(app.game().pending_rent_challenge());
    app.request_pause(true);CHECK(app.pause_pending());CHECK_FALSE(app.paused());
    app.update(9999);CHECK(app.human_actions().empty());REQUIRE(app.game().pending_rent_challenge());
    app.update(1);
    REQUIRE_FALSE(app.game().pending_rent_challenge());
    const auto event=app.take_event();REQUIRE(event);CHECK_FALSE(event->rent_payment);
    app.update(0);CHECK(app.paused());
    CHECK(app.game().last_debt_settlement()->paid==0);
}

TEST_CASE("Fast Mode leaves saved pacing intact and releases only AI card acknowledgment","[app][fast]") {
    SetupRules rules;rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Test award",CardAction::collect_bank,100,0,{}}}};
    auto g=setup(true,rules);start(g);
    g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));end_window(g);
    g.roll_movement(b,DiceRoll{3,4});
    Preferences prefs{Speed::very_slow,true,true,5000,true,true,5000};
    Controller app(g,prefs,TurnFlow::interactive);
    app.update(0);REQUIRE(app.take_event());REQUIRE(app.waiting_for_card_ack());
    app.set_fast_mode(true);
    CHECK_FALSE(app.waiting_for_card_ack());CHECK(app.ready());
    const auto effective=app.effective_preferences();
    CHECK_FALSE(effective.animations);CHECK_FALSE(effective.sound);
    CHECK_FALSE(effective.dice_animation);CHECK_FALSE(effective.financial_animation);
    CHECK(effective.ai_delay_ms==0);CHECK(effective.auction_delay_ms==0);
    app.set_fast_mode(false);
    CHECK(app.effective_preferences().speed==prefs.speed);
    CHECK(app.effective_preferences().sound);CHECK(app.effective_preferences().dice_animation);
    CHECK(app.effective_preferences().ai_delay_ms==5000);

    auto human=setup(false,rules);start(human);human.roll_movement(a,DiceRoll{3,4});
    app.replace_game(human);app.set_fast_mode(true);
    app.update(0);REQUIRE(app.take_event());CHECK(app.waiting_for_card_ack());
    const auto state=serialize_game(app.game());
    app.update(100000);CHECK(serialize_game(app.game())==state);
    REQUIRE(app.acknowledge_card());
    // A genuine purchase choice remains explicit.
    auto purchase=setup();start(purchase);purchase.roll_movement(a,DiceRoll{1,2});
    app.replace_game(purchase);
    app.update(100000);
    CHECK(serialize_game(app.game())==serialize_game(purchase));
    CHECK_FALSE(app.human_actions().empty());
}

TEST_CASE("Fast Mode executes AI trades and auctions but leaves human responders in control","[app][fast]") {
    auto ai_game=setup(true);start(ai_game);
    ai_game.substitute_controller(a,ControllerKind::random_ai,AiDifficulty::normal);
    ai_game.roll_movement(a,DiceRoll{1,2});ai_game.purchase_landing(a,ai_game.preview_purchase(a));end_window(ai_game);
    ai_game.roll_movement(b,DiceRoll{1,2});(void)ai_game.resolve_owned_landing(b);end_window(ai_game);
    const TradeTerms terms{a,b,{0,{ai_game.board().at_position(3).id},{}},{60,{},{}},{}};
    ai_game.propose_trade(terms,ai_game.preview_trade(terms));
    Controller app(ai_game,{Speed::very_slow,true,true,5000,true,true,5000},TurnFlow::interactive);
    app.set_fast_mode(true);app.update(0);
    const auto reply=app.take_event();REQUIRE(reply);
    CHECK(reply->actor==b);CHECK(app.ready());
    // Identical pending trade, but a human recipient must not be answered automatically.
    auto mixed=setup(false);start(mixed);
    mixed.roll_movement(a,DiceRoll{1,2});mixed.purchase_landing(a,mixed.preview_purchase(a));end_window(mixed);
    mixed.roll_movement(b,DiceRoll{1,2});(void)mixed.resolve_owned_landing(b);end_window(mixed);
    mixed.propose_trade(terms,mixed.preview_trade(terms));
    app.replace_game(mixed);app.update(100000);
    CHECK(serialize_game(app.game())==serialize_game(mixed));
    CHECK_FALSE(app.human_actions().empty());

    auto auction=setup(true);start(auction);
    auction.substitute_controller(a,ControllerKind::random_ai,AiDifficulty::normal);
    auction.roll_movement(a,DiceRoll{1,2});auction.decline_landing(a);
    REQUIRE(auction.auction());
    app.replace_game(auction);
    for(unsigned i=0;i<200&&app.game().auction();++i) {
        app.update(0);REQUIRE(app.take_event());CHECK(app.ready());
    }
    CHECK_FALSE(app.game().auction());
}

TEST_CASE("Fast Mode preserves real human rent detection time","[app][fast]") {
    auto app=interactive(cheat_fixture(true));app.set_fast_mode(true);app.update(0);drain(app);
    REQUIRE(app.game().pending_rent_challenge());
    for(unsigned i=0;i<100;++i) app.update(0);
    REQUIRE(app.game().pending_rent_challenge());
    app.update(9999);REQUIRE(app.game().pending_rent_challenge());
    app.update(1);CHECK_FALSE(app.game().pending_rent_challenge());
}

TEST_CASE("Continuous AI play has no artificial delays and preserves seeded decisions","[app][fast][throughput]") {
    SetupRules rules;rules.starting_cash=20000;rules.continue_with_sole_survivor=true;
    rules.free_parking_fixed_reward=5000;
    GameState game(make_us_board(),rules,{{"AI A",ControllerKind::predefined_ai,"normal"},
        {"AI B",ControllerKind::predefined_ai,"normal"}},42);
    game.enable_transaction_windows();
    auto reference=game;
    Controller app(game,{Speed::very_slow,true,true,5000,true,true,5000},TurnFlow::interactive);
    app.set_fast_mode(true);
    for(unsigned i=0;i<60;++i) {
        REQUIRE(step_ai(reference));
        app.update(0);REQUIRE(app.take_event());CHECK(app.ready());
        CHECK(serialize_game(app.game())==serialize_game(reference));
    }
    // Solo throughput isolates presentation pacing from expensive multi-party
    // trade search and keeps the performance check portable to Debug runners.
    auto solo=setup(true,rules);start(solo);solo.resign(a,true);
    REQUIRE(solo.solo_playing());app.replace_game(std::move(solo));
    const auto started_at=std::chrono::steady_clock::now();
    const auto target=app.game().completed_moves()+300;
    for(unsigned i=0;i<30000&&app.game().completed_moves()<target;++i) {
        app.update(0);REQUIRE(app.take_event());CHECK(app.ready());
    }
    CHECK(app.game().completed_moves()>=target);
    CHECK(std::chrono::steady_clock::now()-started_at<std::chrono::seconds(60));
    app.request_pause(true);
    const auto paused=serialize_game(app.game());app.update(0);
    CHECK(serialize_game(app.game())==paused);
}

TEST_CASE("Live rule changes preserve host state and require a safe confirmed boundary","[app][rule_changes]") {
    auto g=setup();start(g);
    Controller app(std::move(g),{},TurnFlow::interactive);
    app.set_fast_mode(true);
    app.request_pause(true);
    REQUIRE(app.can_edit_rules());
    auto desired=app.game().rules();desired.free_parking_fixed_reward=5000;
    const auto before=serialize_game(app.game());
    const auto preview=app.preview_rule_changes(desired);
    CHECK(serialize_game(app.game())==before);
    auto locked=desired;locked.starting_cash=9999;
    CHECK_THROWS(app.preview_rule_changes(locked));
    app.apply_rule_changes(desired,preview);
    CHECK(app.game().rules().free_parking_fixed_reward==5000);
    CHECK(app.paused());
    CHECK(app.fast_mode());
    CHECK(app.game().audit_history().back().kind==AuditKind::rule_change);
    CHECK_THROWS(app.apply_rule_changes(desired,preview));
    app.request_transaction(TransactionKind::mortgage);
    CHECK_FALSE(app.can_edit_rules());
    CHECK_THROWS(app.preview_rule_changes(desired));
    app.close_transaction();
    app.request_pause(false);
    REQUIRE(app.submit(*decision_context(app.game()),{DecisionKind::roll_movement}));
    CHECK_FALSE(app.can_edit_rules());
    CHECK_THROWS(app.apply_rule_changes(desired,preview));
}

TEST_CASE("A confirmed parking reward edit after victory keeps the competitive snapshot","[app][rule_changes]") {
    auto g=setup();g.roll_for_order(a,DiceRoll{1,2});g.roll_for_order(b,DiceRoll{5,6});g.resign(b,true);
    if(!g.solo_playing()) g.continue_solo();
    Controller app(std::move(g));
    REQUIRE(app.game().competitive_result());
    REQUIRE(app.can_edit_rules());
    const auto result=app.game().competitive_result();
    auto desired=app.game().rules();desired.free_parking_fixed_reward=5000;
    app.apply_rule_changes(desired,app.preview_rule_changes(desired));
    CHECK(app.game().solo_playing());
    CHECK(app.game().competitive_result()->outcome.winner==result->outcome.winner);
    CHECK(app.game().competitive_result()->completed_moves==result->completed_moves);
    CHECK(app.game().competitive_result()->audit_entries==result->audit_entries);
    CHECK(app.game().competitive_result()->seats.front().cash==result->seats.front().cash);
    CHECK(app.game().rules().free_parking_fixed_reward==5000);
    const auto restored=deserialize_game(serialize_game(app.game()));
    CHECK(restored.rules().free_parking_fixed_reward==5000);
    CHECK(restored.competitive_result()->outcome.winner==result->outcome.winner);
    CHECK(restored.competitive_result()->seats.front().cash==result->seats.front().cash);
    auto solo=restored;
    solo.roll_movement(a,DiceRoll{6,6});
    solo.purchase_landing(a,solo.preview_purchase(a));
    const auto cash=solo.player(a).cash;
    solo.roll_movement(a,DiceRoll{4,4});
    solo.resolve_no_action_landing(a);
    CHECK(solo.player(a).cash==cash+5000);
}

TEST_CASE("Persistence gates animation and preserves explicit human end-turn acknowledgment","[app][session]") {
    auto g=setup();start(g);
    Controller app(std::move(g),{},TurnFlow::interactive);
    app.set_fast_mode(true);
    REQUIRE(app.persistence_ready());
    REQUIRE(app.submit(*decision_context(app.game()),{DecisionKind::roll_movement}));
    CHECK_FALSE(app.persistence_ready()); // even instant animations have undrained events
    REQUIRE(app.take_event());
    auto plain=setup();start(plain);
    // A native pre-roll boundary belonging to B can still await A's UI acknowledgement.
    plain.roll_movement(a,DiceRoll{1,2});plain.purchase_landing(a,plain.preview_purchase(a));
    if(plain.phase()==TurnPhase::awaiting_turn_end) plain.continue_turn(a);
    if(plain.phase()==TurnPhase::between_turns) plain.continue_turn(b);
    REQUIRE(plain.current_player()==b);
    app.restore_game(plain,a);
    CHECK(app.persistence_ready());
    CHECK(app.end_ack_actor()==a);
    const auto bytes=serialize_game(app.game());
    REQUIRE(app.advance());
    CHECK_FALSE(app.waiting_for_end_ack());
    CHECK(serialize_game(app.game())==bytes);
}

TEST_CASE("Live advanced edits require authorization and safe boundaries", "[app][advanced]") {
    auto ordinary=setup(true);start(ordinary);
    Controller locked(std::move(ordinary));
    AdvancedEdit edit;edit.action=AdvancedAction::cash;edit.player=a;edit.cash=2000;
    const auto original=serialize_game(locked.game());
    CHECK_THROWS(locked.apply_advanced(edit));
    CHECK(serialize_game(locked.game())==original);
    SetupRules rules;rules.advanced_controls_enabled=true;
    auto game=setup(true,rules);
    Controller pending(game);
    CHECK_THROWS(pending.apply_advanced(edit));
    start(game);
    Controller app(std::move(game));
    app.apply_advanced(edit);
    CHECK(app.game().player(a).cash==2000);
    CHECK_FALSE(app.game().audit_history().empty());
    const auto valid=serialize_game(app.game());
    edit.cash=-1;
    CHECK_THROWS(app.apply_advanced(edit));
    CHECK(serialize_game(app.game())==valid);
    edit.action=AdvancedAction::next_throw;edit.roll=DiceRoll{2,3};
    app.apply_advanced(edit);
    CHECK(app.game().player(a).next_throw==edit.roll);
    edit.action=AdvancedAction::eliminate;edit.player=b;
    CHECK_THROWS(app.apply_advanced(edit));
    CHECK(app.game().player(b).active);
    REQUIRE(app.advance());
    CHECK_THROWS(app.apply_advanced(edit));
}

TEST_CASE("Ordinary resignation is current-human only and confirmed", "[app]") {
    auto game=setup(true);start(game);
    Controller app(std::move(game));
    const auto original=serialize_game(app.game());
    CHECK_THROWS(app.resign(b,true));
    CHECK_THROWS(app.resign(a,false));
    CHECK(serialize_game(app.game())==original);
    app.resign(a,true);
    CHECK_FALSE(app.game().player(a).active);
}

TEST_CASE("GO credit waits for card acknowledgement and arrival", "[app][pacing]") {
    SetupRules rules;rules.advanced_controls_enabled=true;
    rules.go_landing_bonus=true;
    auto g=setup(false,rules);start(g);
    const auto at=[&](std::size_t n){return g.board().at_position(n).id;};
    // Build a custom forward card with salary, then land on Chance at 36.
    rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Advance to GO",CardAction::forward,0,0,at(0),true}}};
    g=setup(false,rules);start(g);
    g.advanced_relocate(a,at(33));
    (void)g.roll_movement(a,DiceRoll{1,2});
    Controller app(g,{Speed::normal,true},TurnFlow::interactive);
    app.update(0);
    const auto event=app.take_event();REQUIRE(event);
    REQUIRE(go_credit(*event));CHECK(go_credit(*event)->amount==400);
    CHECK(go_credit(*event)->salary==200);CHECK(go_credit(*event)->bonus==200);
    REQUIRE(app.pending_go_credit());
    app.update(10000);CHECK(app.pending_go_credit().has_value());
    REQUIRE(app.advance());
    app.update(799);CHECK(app.pending_go_credit().has_value());
    app.update(1);CHECK_FALSE(app.pending_go_credit());
}
