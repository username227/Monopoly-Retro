#include "property_game/game_state.hpp"

#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>
#include <utility>

using namespace property_game;
namespace {
constexpr auto a = static_cast<PlayerId>(1);
constexpr auto b = static_cast<PlayerId>(2);
constexpr auto c = static_cast<PlayerId>(3);
constexpr auto at(unsigned n) { return static_cast<SpaceId>(n); }
GameState start(SetupRules rules = {}, BoardDefinition board = make_us_board(), bool three = false) {
    rules.dice_sides = 20;
    std::vector<PlayerSetup> players{{"A", ControllerKind::human, {}}, {"B", ControllerKind::human, {}}};
    if (three) players.push_back({"C", ControllerKind::human, {}});
    GameState g(std::move(board), rules, std::move(players), 42);
    g.roll_for_order(a, DiceRoll{5,5});
    g.roll_for_order(b, DiceRoll{1,2});
    if (three) g.roll_for_order(c, DiceRoll{2,2});
    return g;
}
void buy(GameState& g, PlayerId p, DiceRoll roll) {
    g.roll_movement(p, roll);
    g.purchase_landing(p, g.preview_purchase(p));
}
void pass(GameState& g, PlayerId p, DiceRoll roll) {
    g.roll_movement(p, roll);
    g.resolve_no_action_landing(p);
}
void trade(GameState& g, const TradeTerms& terms) {
    const auto preview = g.preview_trade(terms);
    g.propose_trade(terms, preview);
    g.accept_trade(terms.recipient, g.pending_trade()->id, preview);
}
const PropertyLedger& ledger(const GameState& g, unsigned n) {
    return g.square_statistics(at(n)).lifetime;
}
}

TEST_CASE("Statistics start at zero; rankings share ties and use stable board order", "[statistics]") {
    auto g = start();
    const auto ranking = g.wealth_ranking();
    REQUIRE(ranking.size() == 2);
    CHECK(ranking[0].player == a);
    CHECK(ranking[0].rank == 1);
    CHECK(ranking[1].rank == 1);
    CHECK(g.square_statistics(at(0)).arrivals == 0);
    CHECK(g.player_statistics(a).completed_moves == 0);
    const auto top = g.top_properties();
    REQUIRE(top.size() == 10);
    CHECK(top[0].space == at(1));
    CHECK(top[1].space == at(3));
    CHECK(top[1].arrivals == 0);
}
TEST_CASE("Actual arrivals include card destinations and jail but not passed GO or repeated jail rolls", "[statistics]") {
    SetupRules r;
    r.chance_deck = {CardEdition::custom, ShuffleMode::cycle,
        {{1, "Test move", CardAction::forward, 0, 0, at(5)}}};
    auto g = start(r);
    g.roll_movement(a, DiceRoll{3,4}); // chance
    CHECK(g.square_statistics(at(7)).arrivals == 1);
    g.draw_card(a); // Reading via GO
    CHECK(g.square_statistics(at(5)).arrivals == 1);
    CHECK(g.square_statistics(at(0)).arrivals == 0);
    CHECK(g.player_statistics(a).salary_received == 200);
    g.purchase_landing(a);
    CHECK(g.player_statistics(a).completed_moves == 1);
    CHECK(g.square_statistics(at(5)).player_arrivals[0] == 1);
    g.roll_movement(b, DiceRoll{14,16});
    CHECK(g.square_statistics(at(30)).arrivals == 1);
    CHECK(g.square_statistics(at(10)).arrivals == 1);
    pass(g, a, DiceRoll{7,8}); // parking
    g.roll_movement(b, DiceRoll{1,2}); // failed jail roll
    CHECK(g.square_statistics(at(10)).arrivals == 1);
    CHECK(g.player_statistics(b).completed_moves == 2);
    CHECK(g.top_properties()[0].space == at(5));
}
TEST_CASE("Rent, buildings, mortgage and book worth use actual cash and cost basis", "[statistics]") {
    SetupRules r;
    r.require_complete_group = false;
    auto g = start(r);
    buy(g, a, DiceRoll{1,2});
    CHECK(ledger(g,3).acquisition_cash == 60);
    g.roll_movement(b, DiceRoll{1,2});
    REQUIRE(g.resolve_owned_landing(b));
    CHECK(ledger(g,3).rent_received == 4);
    CHECK(g.player_statistics(b).rent_paid == 4);
    CHECK(g.player_statistics(a).rent_received == 4);
    CHECK(g.square_statistics(at(3)).arrivals == 2);
    CHECK(g.square_statistics(at(3)).ownership_periods[0].arrivals == 1);
    auto plan = g.preview_build(a, at(3));
    CHECK(ledger(g,3).construction_cost == 0);
    g.build(a, at(3), plan);
    const auto w = g.wealth(a);
    CHECK(w.deed_face_value == 60);
    CHECK(w.building_basis == 50);
    CHECK(w.book_net_worth == 1504);
    CHECK(w.houses == 1);
    CHECK(w.liquidation.building_refund == 25);
    CHECK(w.liquidation.mortgage_advances == 30);
    CHECK(w.liquidation.total_cash == w.cash + 55);
    CHECK(ledger(g,3).construction_cost == 50);
    g.sell(a, at(3), g.preview_sell(a, at(3)));
    CHECK(ledger(g,3).building_resale == 25);
    CHECK(ledger(g,3).forced_basis_removed == 0);
    CHECK(ledger(g,3).operating_return() == -21);
    CHECK(ledger(g,3).acquisition_adjusted_return() == -81);
    g.mortgage(a, at(3));
    const auto m = g.wealth(a);
    CHECK(m.mortgage_principal == 30);
    CHECK(m.redemption_interest == 3);
    CHECK(m.gross_tax_worth - m.book_net_worth == 30);
    CHECK(ledger(g,3).mortgage_advances == 30);
    g.redeem(a, at(3));
    CHECK(ledger(g,3).mortgage_principal_repaid == 30);
    CHECK(ledger(g,3).mortgage_interest_paid == 3);
}
TEST_CASE("Auction ledger records committed bid, not face price or rejected bids", "[statistics]") {
    auto g = start();
    g.roll_movement(a, DiceRoll{1,2});
    g.decline_landing(a);
    g.bid(a, 17);
    CHECK(ledger(g,3).acquisition_cash == 0);
    g.bid(b, 19);
    CHECK_THROWS_AS(g.bid(a, 19), std::logic_error);
    CHECK(ledger(g,3).acquisition_cash == 0);
    g.pass_auction(a);
    CHECK(ledger(g,3).acquisition_cash == 19);
    CHECK(g.square_statistics(at(3)).ownership_periods[0].owner == b);
}
TEST_CASE("Cash bundle allocation and ownership periods preserve lifetime history", "[statistics]") {
    auto g = start();
    buy(g, a, DiceRoll{1,2}); // Baltic 60
    pass(g, b, DiceRoll{9,11});
    buy(g, a, DiceRoll{1,2}); // Oriental 100
    pass(g, b, DiceRoll{9,11});
    TradeTerms terms{a,b,{0,{at(6),at(3)},{}},{101,{},{}},{}};
    const auto quoted = g.preview_trade(terms);
    CHECK(g.square_statistics(at(3)).ownership_periods.size() == 1);
    g.propose_trade(terms, quoted);
    g.accept_trade(b,g.pending_trade()->id,quoted);
    const auto& first = g.square_statistics(at(3));
    const auto& second = g.square_statistics(at(6));
    REQUIRE(first.ownership_periods.size() == 2);
    REQUIRE(second.ownership_periods.size() == 2);
    CHECK(first.ownership_periods[0].ended_at_move.has_value());
    CHECK(first.ownership_periods[0].ledger.disposition_cash == 38);
    CHECK(first.ownership_periods[1].ledger.acquisition_cash == 38);
    CHECK(second.ownership_periods[1].ledger.acquisition_cash == 63);
    CHECK(first.lifetime.acquisition_cash == 98);
    CHECK(second.lifetime.acquisition_cash == 163);
    CHECK(first.arrivals == 1);
    CHECK(first.ownership_periods[1].arrivals == 0);
}
TEST_CASE("Noncash exchange discloses nominal face value without inventing cash expense", "[statistics]") {
    auto g = start();
    buy(g,a,DiceRoll{1,2});
    buy(g,b,DiceRoll{2,3});
    trade(g,{a,b,{0,{at(3)},{}},{0,{at(5)},{}},{}});
    CHECK(ledger(g,3).noncash_acquired_face_value == 60);
    CHECK(ledger(g,5).noncash_acquired_face_value == 200);
    CHECK(g.square_statistics(at(3)).ownership_periods.back().ledger.acquisition_cash == 0);
    CHECK(g.square_statistics(at(5)).ownership_periods.back().ledger.acquisition_cash == 0);
}
TEST_CASE("Development redistribution does not create phantom purchases or sales", "[statistics]") {
    SetupRules r;
    r.require_complete_group = false;
    r.house_limit = 4;
    r.hotel_limit = 1;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[1], spaces[6]);
    auto g = start(r, BoardDefinition{"test",1,"$",spaces});
    buy(g,a,DiceRoll{1,2});
    pass(g,b,DiceRoll{9,11});
    for (int n=0;n<5;++n) g.build(a,at(3),g.preview_build(a,at(3)));
    buy(g,a,DiceRoll{1,2});
    const auto adjacent = g.board().at_position(6).id;
    CHECK(ledger(g,3).construction_cost == 250);
    CHECK(g.square_statistics(adjacent).lifetime.construction_cost == 0);
    CHECK(ledger(g,3).forced_building_resale == 25);
    CHECK(ledger(g,3).forced_basis_removed == 50);
    CHECK(g.wealth(a).building_basis == 200);
}
TEST_CASE("Partial bankruptcy rent is recorded once and inherited titles start a new period", "[statistics]") {
    SetupRules r;
    r.starting_cash = 1000;
    r.bankruptcy_auctions_enabled = false;
    r.mortgage_transfer_mode = MortgageTransferMode::immediate_redemption;
    auto spaces = make_us_board().spaces();
    spaces[3].deed->price = 1000; spaces[3].deed->mortgage_value = 500;
    spaces[5].deed->price = 1000; spaces[5].deed->mortgage_value = 500;
    std::get<RailroadRents>(spaces[5].deed->rents).by_count[0] = 10000;
    auto g = start(r, BoardDefinition{"test",1,"$",spaces});
    buy(g,a,DiceRoll{1,2}); buy(g,b,DiceRoll{2,3});
    g.mortgage(a,at(3));
    g.roll_movement(a,DiceRoll{1,1});
    (void)g.resolve_owned_landing(a);
    CHECK(ledger(g,5).rent_received == 0);
    CHECK(g.wealth(a).outstanding_debt == 10000);
    const auto preview = g.preview_bankruptcy(a);
    CHECK(ledger(g,5).rent_received == 0);
    g.declare_bankruptcy(a,preview);
    CHECK(ledger(g,5).rent_received == 500);
    CHECK(ledger(g,5).rent_written_off == 9500);
    CHECK(g.player_statistics(a).rent_paid == 500);
    CHECK(g.player_statistics(b).rent_received == 500);
    CHECK(g.square_statistics(at(3)).ownership_periods.back().owner == b);
    CHECK(ledger(g,3).noncash_acquired_face_value == 1000);
    g.mortgage(b,at(5));
    g.pay_pending_debt(b);
    CHECK(ledger(g,3).mortgage_principal_repaid == 500);
    CHECK(ledger(g,3).mortgage_interest_paid == 50);
    CHECK(ledger(g,5).rent_received == 500);
    REQUIRE(g.wealth_ranking().size() == 1);
    CHECK(g.wealth_ranking()[0].player == b);
}
TEST_CASE("Wide statistics counters reject overflow and signed returns can reach minimum", "[statistics]") {
    std::uint64_t count = 32767;
    increment_stat_counter(count);
    CHECK(count == 32768);
    count = UINT64_C(2147483647);
    increment_stat_counter(count);
    CHECK(count == UINT64_C(2147483648));
    count = std::numeric_limits<std::uint64_t>::max() - 1;
    increment_stat_counter(count);
    CHECK_THROWS_AS(increment_stat_counter(count), std::overflow_error);
    CHECK(count == std::numeric_limits<std::uint64_t>::max());
    PropertyLedger l{};
    l.construction_cost = std::numeric_limits<Money>::max();
    l.acquisition_cash = 1;
    CHECK(l.acquisition_adjusted_return() == std::numeric_limits<Money>::min());
}
TEST_CASE("Finite-bank liquidation estimate reports feasible cash, not unavailable mortgage money", "[statistics]") {
    SetupRules r;
    r.bank_budget = 3000;
    r.require_complete_group = false;
    auto g = start(r);
    buy(g,a,DiceRoll{1,2});
    pass(g,b,DiceRoll{9,11});
    g.build(a,at(3),g.preview_build(a,at(3)));
    pass(g,a,DiceRoll{8,9});
    pass(g,b,DiceRoll{9,11});
    REQUIRE(g.bank().cash_reserve == 0);
    const auto w = g.wealth(a);
    CHECK(w.liquidation.building_refund == 0);
    CHECK(w.liquidation.mortgage_advances == 0);
    CHECK(w.liquidation.total_cash == w.cash);
    CHECK_FALSE(w.liquidation.exact_maximum);
}
