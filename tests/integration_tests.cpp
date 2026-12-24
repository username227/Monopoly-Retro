#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto at(unsigned n) { return static_cast<SpaceId>(n); }
constexpr auto a = static_cast<PlayerId>(1);
constexpr auto b = static_cast<PlayerId>(2);
constexpr auto c = static_cast<PlayerId>(3);

struct Coverage {
    unsigned purchases{}, bids{}, draws{}, rents{}, taxes{}, builds{}, trades{}, mortgages{}, bankruptcies{}, restores{}, interventions{};
    std::uint64_t moves{}, actions{};
};

GameState make_game(const SetupRules& rules,std::size_t count,std::uint64_t seed) {
    std::vector<PlayerSetup> players;
    for (std::size_t i=0;i<count;++i) {
        players.push_back({"Seat "+std::to_string(i+1),ControllerKind::human,{}});
    }
    return GameState(make_us_board(),rules,std::move(players),seed);
}

// Independent checks at every public-command boundary, including mid-turn states.
void check_balances(const GameState& g) {
    Money total=g.bank().cash_reserve.value_or(0)+g.bank().parking_escrow;
    std::uint64_t moves=0;
    unsigned houses=0,hotels=0;
    for(const auto& p:g.players()) {
        REQUIRE(p.cash>=0);
        if(g.rules().bank_budget) total=checked_add(total,p.cash);
        moves+=g.player_statistics(p.id).completed_moves;
    }
    REQUIRE(moves==g.completed_moves());
    if(g.rules().bank_budget) REQUIRE(total==*g.rules().bank_budget);
    for(const auto& space:g.board().spaces()) {
        if(!space.deed) continue;
        const auto& deed=g.property(space.id);
        if(deed.owner) REQUIRE(g.player(*deed.owner).active);
        else REQUIRE((!deed.mortgage_principal && deed.development_costs.empty()));
        const auto levels=static_cast<unsigned>(deed.development_costs.size());
        if(levels>g.rules().houses_before_hotel) ++hotels;
        else houses+=levels;
        const auto& stats=g.square_statistics(space.id);
        if(deed.owner) {
            REQUIRE_FALSE(stats.ownership_periods.empty());
            REQUIRE(stats.ownership_periods.back().owner==*deed.owner);
            REQUIRE_FALSE(stats.ownership_periods.back().ended_at_move);
        }
    }
    if(g.bank().houses_available) REQUIRE(houses+*g.bank().houses_available==g.rules().house_limit);
    if(g.bank().hotels_available) REQUIRE(hotels+*g.bank().hotels_available==g.rules().hotel_limit);
}

// Optional action discovery may reject a candidate. Mandatory decisions and
// confirmed transactions must succeed; exceptions from those fail the test.
template<class F> auto candidate(F&& f) -> std::optional<decltype(f())> {
    try { return f(); } catch(const std::logic_error&) { return std::nullopt; }
}

void step(GameState& g,Coverage& count,std::uint64_t action) {
    using P=TurnPhase;
    if(g.phase()==P::awaiting_start_order) {
        g.roll_for_order(g.next_order_player().value()); return;
    }
    if(g.phase()==P::awaiting_stalemate_confirmation) {
        g.decide_stalemate(g.pending_stalemate()->id,action%2U==0U);
        ++count.interventions; return;
    }
    if(g.phase()==P::awaiting_auction) {
        const auto id=g.auction()->next_bidder;
        const auto minimum=g.minimum_bid();
        const auto price=g.board().by_id(g.auction()->space).deed->price;
        if(minimum && *minimum<=price/2 && g.player(id).cash>=price/2+30) {
            const auto offer=candidate([&]{return g.preview_bid(id,price/2);});
            if(offer) { g.bid(id,price/2,*offer); ++count.bids; return; }
        }
        g.pass_auction(id); return;
    }
    if(g.phase()==P::awaiting_bankruptcy_mortgages) {
        const auto context=g.bankruptcy_context().value();
        std::vector<MortgageDecision> choices;
        for(const auto space:context.inherited_mortgages) choices.push_back({space,MortgageTransferChoice::retain});
        g.choose_bankruptcy_mortgages(context.mortgage_recipient.value(),choices); return;
    }
    if(g.phase()==P::awaiting_debt || g.phase()==P::awaiting_jail_fine) {
        const auto debt=g.pending_debt().value();
        const auto id=debt.payer;
        if(g.player(id).cash>=debt.amount) { g.pay_pending_debt(id); return; }
        const auto sale=g.preview_liquidate_all(id);
        if(!sale.changes.empty()) { g.liquidate_all(id,sale); return; }
        for(const auto& s:g.board().spaces()) {
            if(!s.deed || g.property(s.id).owner!=id || g.property(s.id).mortgage_principal) continue;
            if(g.bank().cash_reserve && *g.bank().cash_reserve<s.deed->mortgage_value) continue;
            // Some inherited deeds are locked during mortgage fee settlement.
            if(g.bankruptcy_context() && std::find(g.bankruptcy_context()->inherited_mortgages.begin(),
                g.bankruptcy_context()->inherited_mortgages.end(),s.id)!=g.bankruptcy_context()->inherited_mortgages.end()) continue;
            g.mortgage(id,s.id); ++count.mortgages; return;
        }
        g.declare_bankruptcy(id,g.preview_bankruptcy(id)); ++count.bankruptcies; return;
    }
    const auto id=g.current_player().value();
    if(g.phase()==P::awaiting_card_choice) {
        g.choose_card_action(id,CardChoice::draw_chance); return;
    }
    if(g.phase()==P::awaiting_roll) {
        // One optional legal action per selected boundary, then always roll.
        const auto p=g.player(id);
        if(p.jailed && !p.jail_cards.empty()) g.use_jail_card(id,p.jail_cards.front());
        if(action%3U==0U && !p.jailed) {
            for(const auto& s:g.board().spaces()) {
                if(!s.deed || g.property(s.id).owner!=id) continue;
                if(g.property(s.id).mortgage_principal && g.player(id).cash>g.redemption_cost(s.id)+300) {
                    g.redeem(id,s.id); break;
                }
                if(s.kind!=SpaceKind::street || g.player(id).cash<250) continue;
                const auto plan=candidate([&]{return g.preview_build(id,s.id);});
                if(plan && plan->charge+100<=g.player(id).cash) {g.build(id,s.id,*plan); ++count.builds; break;}
            }
        }
        // Try a small, mutually funded sale of an undeveloped deed to combine
        // trades, auctions and construction in the same uninterrupted games.
        if(action%17U==0U && !p.jailed) {
            for(const auto& s:g.board().spaces()) {
                if(!s.deed || !g.property(s.id).owner || g.property(s.id).owner==id ||
                    g.property(s.id).mortgage_principal || g.player(id).cash<s.deed->price+150) continue;
                TradeTerms terms{id,*g.property(s.id).owner,{s.deed->price,{},{}},{0,{s.id},{}},{}};
                const auto plan=candidate([&]{return g.preview_trade(terms);});
                if(plan) {
                    g.propose_trade(terms,*plan);
                    const auto offer=g.pending_trade().value();
                    g.accept_trade(terms.recipient,offer.id,offer.preview);
                    ++count.trades; break;
                }
            }
        }
        g.roll_movement(id); return;
    }
    REQUIRE(g.phase()==P::awaiting_landing);
    const auto& s=g.board().by_id(g.pending_landing()->space);
    if(s.deed) {
        if(g.property(s.id).owner) { (void)g.resolve_owned_landing(id); ++count.rents; }
        else if(g.can_purchase_landing(id) && action%4U!=0U) { g.purchase_landing(id,g.preview_purchase(id)); ++count.purchases; }
        else g.decline_landing(id);
    } else if(s.kind==SpaceKind::chance || s.kind==SpaceKind::community_chest) {
        (void)g.draw_card(id); ++count.draws;
    } else if(s.kind==SpaceKind::income_tax || s.kind==SpaceKind::luxury_tax) {
        const auto choice=s.kind==SpaceKind::income_tax && g.rules().income_tax_mode==IncomeTaxMode::choice ?
            std::optional{TaxChoice::flat}:std::nullopt;
        (void)g.resolve_tax_landing(id,choice); ++count.taxes;
    } else g.resolve_no_action_landing(id);
}

bool exercise(GameState game,Coverage& coverage,std::uint64_t limit) {
    auto replay=deserialize_game(serialize_game(game));
    Coverage ignored;
    const auto seed=game.initial_seed();
    for(std::uint64_t i=0;i<limit && game.phase()!=TurnPhase::finished;++i) {
        CAPTURE(seed,i,game.completed_moves(),static_cast<unsigned>(game.phase()));
        step(game,coverage,i);
        ++coverage.actions;
        step(replay,ignored,i);
        check_balances(game);
        REQUIRE(game.phase()==replay.phase());
        REQUIRE(game.rng_state()==replay.rng_state());
        if(i%13U==0U || game.phase()==TurnPhase::finished) {
            const auto bytes=serialize_game(game);
            REQUIRE(serialize_game(replay)==bytes);
            replay=deserialize_game(bytes);
            ++coverage.restores;
            REQUIRE(serialize_game(replay)==bytes);
        }
    }
    REQUIRE(serialize_game(game)==serialize_game(replay));
    coverage.moves+=game.completed_moves();
    if(game.phase()==TurnPhase::finished) {
        REQUIRE(game.victory().kind!=VictoryKind::none);
        return true;
    }
    return false; // ordinary games can genuinely stall; cap is not a victory
}
}

TEST_CASE("Seeded mixed-rule headless games preserve cash inventory and exact restored continuation","[integration]") {
    Coverage coverage;
    unsigned completed=0;
    for(unsigned seed_index=0;seed_index<32U;++seed_index) {
        const auto n=seed_index%8U;
        SetupRules r;
        r.starting_cash=n<4U?1500:500;
        r.go_salary=n<4U?200:0;
        r.require_complete_group=(n&1U)==0U;
        r.require_even_building=(n&2U)==0U;
        r.bank_budget=n%2U==0U?std::optional<Money>{50000}:std::nullopt;
        r.dice_sides=n==2U?2U:n==3U?20U:6U;
        r.house_limit=n==1U?0U:12U;
        r.hotel_limit=n==1U?0U:4U;
        r.first_stalemate_enabled=n==3U;
        r.first_circuit_required=n==2U;
        r.jailed_receive_rent=n%2U==0U;
        r.jailed_can_auction=n%2U!=0U;
        r.utility_roll_mode=n%2U==0U?UtilityRollMode::movement:UtilityRollMode::fresh;
        r.mortgage_transfer_mode=static_cast<MortgageTransferMode>(n%3U);
        r.income_tax_mode=static_cast<IncomeTaxMode>(n%4U);
        r.chance_deck.edition=static_cast<CardEdition>(n%3U);
        r.community_chest_deck.edition=static_cast<CardEdition>((n+1U)%3U);
        r.chance_deck.shuffle=n%2U==0U?ShuffleMode::cycle:ShuffleMode::reshuffle_after_draw;
        if(exercise(make_game(r,2U+n%5U,1000U+seed_index),coverage,1800U)) ++completed;
    }
    INFO("completed games: "<<completed<<"; purchases: "<<coverage.purchases<<"; bids: "<<coverage.bids
        <<"; draws: "<<coverage.draws<<"; rents: "<<coverage.rents<<"; taxes: "<<coverage.taxes
        <<"; builds: "<<coverage.builds<<"; trades: "<<coverage.trades<<"; mortgages: "<<coverage.mortgages
        <<"; bankruptcies: "<<coverage.bankruptcies<<"; restores: "<<coverage.restores
        <<"; moves: "<<coverage.moves<<"; actions: "<<coverage.actions<<"; interventions: "<<coverage.interventions);
    CHECK(completed>=16U);
    CHECK(coverage.moves>5000U);
    CHECK(coverage.purchases>0U); CHECK(coverage.bids>0U); CHECK(coverage.draws>0U);
    CHECK(coverage.rents>0U); CHECK(coverage.taxes>0U); CHECK(coverage.builds>0U);
    CHECK(coverage.trades>0U); CHECK(coverage.mortgages>0U); CHECK(coverage.bankruptcies>0U);
    CHECK(coverage.restores>100U);
}

TEST_CASE("Queued collect-each debt survives two consecutive bankruptcies and saves without duplicate payment","[integration]") {
    SetupRules r; r.starting_cash=20; r.dice_sides=20; r.advanced_controls_enabled=true;
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Integration collection",CardAction::collect_each,100,0,{}}}};
    auto g=make_game(r,3,123);
    g.roll_for_order(a,DiceRoll{5,6}); g.roll_for_order(b,DiceRoll{1,2}); g.roll_for_order(c,DiceRoll{2,3});
    g.advanced_set_next_throw(b,DiceRoll{4,5});
    g.roll_movement(a,DiceRoll{3,4}); g.draw_card(a);
    REQUIRE(g.pending_debt()->payer==b);
    g=deserialize_game(serialize_game(g));
    g.declare_bankruptcy(b,g.preview_bankruptcy(b));
    CHECK_FALSE(g.player(b).next_throw);
    REQUIRE(g.audit_history().size()==2U);
    CHECK(g.audit_history().back().affected_player==b);
    CHECK(g.audit_history().back().before=="4+5");
    CHECK(g.audit_history().back().after=="canceled by bankruptcy");
    REQUIRE(g.pending_debt()->payer==c);
    REQUIRE(g.completed_moves()==0U);
    g=deserialize_game(serialize_game(g));
    g.declare_bankruptcy(c,g.preview_bankruptcy(c));
    REQUIRE(g.player(a).cash==60);
    REQUIRE(g.completed_moves()==1U);
    REQUIRE(g.victory().winner==a);
    REQUIRE(g.deck(DeckKind::chance).order.size()==1U);
    check_balances(g);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}

TEST_CASE("Overflow during a real GO salary transaction leaves the entire game unchanged","[integration]") {
    SetupRules r; r.advanced_controls_enabled=true; r.dice_sides=20;
    auto g=make_game(r,2,77);
    g.roll_for_order(a,DiceRoll{5,6}); g.roll_for_order(b,DiceRoll{1,2});
    g.advanced_relocate(a,at(38)); g.advanced_set_cash(a,std::numeric_limits<Money>::max());
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.roll_movement(a,DiceRoll{1,2}),std::overflow_error);
    CHECK(serialize_game(g)==before);
}

TEST_CASE("Solo continuation crosses legacy move and cash limits with finite currency and native restoration","[integration][stress]") {
    SetupRules r; r.dice_sides=20; r.go_salary=200000; r.bank_budget=INT64_C(4000000000);
    r.advanced_controls_enabled=true; r.continue_with_sole_survivor=true;
    auto g=make_game(r,2,222);
    g.roll_for_order(a,DiceRoll{5,6}); g.roll_for_order(b,DiceRoll{1,2});
    g.advanced_eliminate(b,true);
    REQUIRE(g.victory().winner==a);
    constexpr std::uint64_t target=32770;
    for(std::uint64_t i=0;i<target;++i) {
        g.roll_movement(a,DiceRoll{9,11});
        g.resolve_no_action_landing(a);
        if(i==16383U || i==32767U) g=deserialize_game(serialize_game(g));
    }
    CHECK(g.phase()==TurnPhase::awaiting_roll);
    CHECK(g.victory().winner==a);
    CHECK(g.completed_moves()==target);
    CHECK(g.player_statistics(a).completed_moves==target);
    CHECK(g.square_statistics(at(0)).arrivals==target/2U);
    CHECK(g.square_statistics(at(20)).arrivals==target/2U);
    CHECK(g.player(a).cash==INT64_C(3277001500));
    check_balances(g);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}
