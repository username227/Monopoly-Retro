#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto c=static_cast<PlayerId>(3);
constexpr auto at(unsigned n) { return static_cast<SpaceId>(n); }
GameState start(SetupRules r, bool three=false) {
    r.dice_sides=20;
    std::vector<PlayerSetup> players{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}};
    if (three) players.push_back({"C",ControllerKind::human,{}});
    GameState g(make_us_board(),r,std::move(players),321);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    if (three) g.roll_for_order(c,DiceRoll{2,3});
    return g;
}
void park(GameState& g,PlayerId p,DiceRoll dice={9,11}) {
    g.roll_movement(p,dice);
    g.resolve_no_action_landing(p);
}
void buy(GameState& g,PlayerId p,DiceRoll dice) {
    g.roll_movement(p,dice);
    g.purchase_landing(p,g.preview_purchase(p));
}
void conserved(const GameState& g) {
    Money total=g.bank().cash_reserve.value()+g.bank().parking_escrow;
    for (const auto& p : g.players()) total=checked_add(total,p.cash);
    CHECK(total==g.rules().bank_budget);
}
}

TEST_CASE("Ordinary resignation does not unlock advanced controls or consume a movement","[rules][resign]") {
    SetupRules r; r.bank_budget=4000; r.bankruptcy_auctions_enabled=false;
    auto g=start(r);
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.resign(b,true),std::logic_error);
    CHECK_THROWS_AS(g.resign(a,false),std::logic_error);
    CHECK_THROWS_AS(g.advanced_eliminate(b,true),std::logic_error);
    CHECK(serialize_game(g)==before);
    g.resign(a,true);
    CHECK_FALSE(g.player(a).active);
    CHECK(g.player(a).cash==0);
    CHECK(g.bank().cash_reserve==2500);
    CHECK(g.completed_moves()==0);
    CHECK(g.victory().winner==b);
    CHECK(g.phase()==TurnPhase::finished);
    CHECK(g.audit_history().empty());
    CHECK_FALSE(g.advanced_controls_enabled());
    conserved(g);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}

TEST_CASE("Resignation returns houses mortgages and held cards then resumes auction queue across saves","[rules][resign][save]") {
    SetupRules r; r.require_complete_group=false; r.bank_budget=9000;
    r.auctions_enabled=false; // bankruptcy auctions remain independently enabled
    r.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test release",CardAction::release_card,0,0,{}}}};
    auto g=start(r,true);
    g.roll_movement(a,DiceRoll{1,1});
    (void)g.draw_card(a);
    REQUIRE(g.player(a).jail_cards.size()==1U);
    buy(g,a,{1,2}); // railroad 5
    park(g,b); park(g,c);
    buy(g,a,{1,2}); // street 8
    park(g,b); park(g,c);
    g.build(a,at(8),g.preview_build(a,at(8)));
    g.mortgage(a,at(5));
    const auto moves=g.completed_moves();
    const auto cash=g.player(a).cash;
    const auto reserve=*g.bank().cash_reserve;
    g.resign(a,true);
    CHECK_FALSE(g.player(a).active);
    CHECK(g.player(a).cash==0);
    CHECK(g.bank().cash_reserve==reserve+cash);
    CHECK(g.bank().houses_available==32U);
    CHECK_FALSE(g.property(at(5)).mortgage_principal);
    CHECK_FALSE(g.property(at(8)).owner);
    CHECK(g.property(at(8)).development_costs.empty());
    CHECK(g.player(a).jail_cards.empty());
    CHECK(g.returned_jail_cards().size()==1U);
    CHECK(g.deck(DeckKind::community_chest).order==std::vector<std::uint64_t>{1});
    REQUIRE(g.auction());
    REQUIRE(g.bankruptcy_context()->voluntary_resignation);
    CHECK_FALSE(g.bankruptcy_context()->advanced_elimination);
    CHECK(g.victory().kind==VictoryKind::none);
    auto restored=deserialize_game(serialize_game(g));
    CHECK(serialize_game(restored)==serialize_game(g));
    while (restored.auction()) {
        const auto bidder=restored.auction()->next_bidder;
        restored.pass_auction(bidder);
    }
    CHECK(restored.completed_moves()==moves);
    CHECK(restored.current_player()==b);
    CHECK(restored.phase()==TurnPhase::awaiting_roll);
    CHECK_FALSE(restored.bankruptcy_context());
    CHECK(restored.audit_history().empty());
    conserved(restored);
}

TEST_CASE("Resignation waits for mandatory landing resolution and honors solo continuation","[rules][resign]") {
    SetupRules r; r.continue_with_sole_survivor=true;
    r.bankruptcy_auctions_enabled=false;
    auto g=start(r);
    g.roll_movement(a,DiceRoll{1,2});
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.resign(a,true),std::logic_error);
    CHECK(serialize_game(g)==before);
    g.purchase_landing(a,g.preview_purchase(a));
    park(g,b);
    g.resign(a,true);
    CHECK(g.current_player()==b);
    CHECK(g.victory().winner==b);
    g.resign(b,true);
    CHECK(g.phase()==TurnPhase::finished);
    CHECK(g.victory().kind==VictoryKind::draw);
    CHECK(g.completed_moves()==2U);
}

TEST_CASE("Finite bank cannot use earmarked tax funds for mortgage advances","[rules][bank][mortgage]") {
    SetupRules r; r.bank_budget=3000; r.free_parking_tax_jackpot=true; r.income_tax_mode=IncomeTaxMode::flat;
    auto g=start(r);
    buy(g,a,{1,2});
    g.roll_movement(b,DiceRoll{1,3});
    (void)g.resolve_tax_landing(b);
    CHECK(g.bank().parking_escrow==200);
    CHECK(g.bank().cash_reserve==60);
    park(g,a,{18,19}); // GO salary spends the available reserve
    park(g,b,{2,4}); // just visiting
    REQUIRE(g.bank().cash_reserve==0);
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.mortgage(a,at(3)),std::logic_error);
    CHECK(serialize_game(g)==before);
    conserved(g);
}

TEST_CASE("First-circuit restriction also excludes deed trades to an ineligible buyer","[rules][trade]") {
    SetupRules r; r.first_circuit_required=true;
    auto g=start(r);
    park(g,a,{20,20}); // full circuit, doubles
    buy(g,a,{1,2});
    park(g,b);
    REQUIRE(g.current_player()==a);
    TradeTerms terms{};
    terms.proposer=a; terms.recipient=b; terms.offered.deeds={at(3)}; terms.requested.cash=60;
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.preview_trade(terms),std::logic_error);
    CHECK(serialize_game(g)==before);
    terms.offered.deeds.clear(); terms.offered.cash=1;
    CHECK_NOTHROW(g.preview_trade(terms)); // cash is not a property acquisition
}
