#include "property_game/save_game.hpp"
#include "property_game/session_save.hpp"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <fstream>
#include <limits>

using namespace property_game;
namespace {
constexpr auto a = static_cast<PlayerId>(1);
constexpr auto b = static_cast<PlayerId>(2);
constexpr auto at(unsigned n) { return static_cast<SpaceId>(n); }
GameState fresh(SetupRules r = {}, BoardDefinition board = make_us_board()) {
    r.dice_sides = 20;
    return GameState(std::move(board),r,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::predefined_ai,"profile"}},42);
}
GameState started(SetupRules r = {}, BoardDefinition board = make_us_board()) {
    auto g = fresh(r,std::move(board));
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    return g;
}
GameState roundtrip(const GameState& g) {
    const auto bytes = serialize_game(g);
    auto copy = deserialize_game(bytes);
    CHECK(serialize_game(copy) == bytes);
    CHECK(copy.rng_state() == g.rng_state());
    CHECK(copy.intervention_rng_state() == g.intervention_rng_state());
    return copy;
}
void same(const GameState& g,const GameState& copy) { CHECK(serialize_game(g) == serialize_game(copy)); }
void buy(GameState& g, PlayerId player,DiceRoll roll) {
    g.roll_movement(player,roll);
    g.purchase_landing(player,g.preview_purchase(player));
}
void pass(GameState& g,PlayerId player,DiceRoll roll) {
    g.roll_movement(player,roll);
    g.resolve_no_action_landing(player);
}
struct TempDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("mretro-test-" + std::to_string(new_game_seed()));
    TempDirectory() { REQUIRE(std::filesystem::create_directory(path)); }
    ~TempDirectory() { std::error_code ec; std::filesystem::remove_all(path,ec); }
};
void rechecksum(SaveBytes& bytes) {
    std::uint64_t h = UINT64_C(14695981039346656037);
    for (std::size_t i=32;i<bytes.size();++i) { h ^= bytes[i]; h *= UINT64_C(1099511628211); }
    for (unsigned i=0;i<8U;++i) bytes[24U+i]=static_cast<std::uint8_t>(h>>(8U*i));
}
}

TEST_CASE("Save before starting order and during tied rerolls preserves exact random progression","[save]") {
    auto g = fresh();
    auto copy = roundtrip(g);
    g.roll_for_order(a,DiceRoll{5,6}); copy.roll_for_order(a,DiceRoll{5,6}); same(g,copy);
    copy = roundtrip(g);
    g.roll_for_order(b,DiceRoll{6,5}); copy.roll_for_order(b,DiceRoll{6,5}); same(g,copy);
    copy = roundtrip(g);
    CHECK(g.roll_for_order(a).dice == copy.roll_for_order(a).dice);
    CHECK(g.roll_for_order(b).dice == copy.roll_for_order(b).dice);
    same(g,copy);
}
TEST_CASE("Self-contained custom board and card snapshots restore exactly and subsequent shuffle is deterministic","[save]") {
    auto spaces = make_us_board().spaces();
    spaces[3].name = "Custom avenue"; spaces[3].deed->price = 777; spaces[3].deed->mortgage_value = 333;
    spaces[3].id = at(1234);
    SetupRules r; r.advanced_controls_enabled = true;
    r.chance_deck = {CardEdition::custom,ShuffleMode::reshuffle_after_draw,
        {{11,"Test prize",CardAction::collect_bank,75,0,{}},{12,"Test prize 2",CardAction::collect_bank,25,0,{}}}};
    auto g = started(r,BoardDefinition("custom",7,"credits",spaces,TaxDefaults{123,17,42,82}));
    g.roll_movement(a,DiceRoll{3,4});
    auto copy = roundtrip(g);
    CHECK(copy.board().profile_id() == "custom");
    CHECK(copy.board().version() == 7U);
    CHECK(copy.board().by_id(at(1234)).deed->price == 777);
    CHECK(copy.board().taxes().historical_income_percent == 17U);
    const auto first = g.draw_card(a);
    CHECK(copy.draw_card(a).card == first.card); same(g,copy);
    for (unsigned i=0;i<20;++i) {
        const auto next = *g.current_player();
        g.advanced_relocate(next,at(0)); copy.advanced_relocate(next,at(0));
        g.roll_movement(next,DiceRoll{3,4}); copy.roll_movement(next,DiceRoll{3,4});
        CHECK(g.draw_card(next).card == copy.draw_card(next).card); same(g,copy);
    }
}
TEST_CASE("Save preserves gated advanced settings audit diagnostics and very wide cash values","[save]") {
    SetupRules r; r.advanced_controls_enabled = true; r.bank_budget = 3000;
    auto g = started(r);
    g.advanced_set_cash(a,0); g.advanced_set_cash(b,0); // budget smaller than original starting distribution
    g.advanced_set_cash(a,INT64_C(5000000000));
    g.advanced_set_diagnostic_log(true);
    auto settings= g.player(a).advanced;
    settings.luck_direction=LuckDirection::unlucky;
    settings.luck_probability=75; settings.luck_activations_remaining=UINT64_C(4294967297);
    g.advanced_set_player_settings(a,settings);
    g.advanced_set_next_throw(a,DiceRoll{9,11});
    auto copy=roundtrip(g);
    CHECK(copy.advanced_controls_enabled());
    CHECK(copy.audit_history()==g.audit_history());
    CHECK(copy.player(a).advanced == settings);
    CHECK(copy.player(a).cash == INT64_C(5000000000));
    CHECK(g.roll_movement(a).dice == copy.roll_movement(a).dice);
    g.resolve_no_action_landing(a);copy.resolve_no_action_landing(a);same(g,copy);
    auto locked=roundtrip(started());
    CHECK_FALSE(locked.advanced_controls_enabled());
    CHECK_THROWS(locked.advanced_set_cash(a,1000));
}
TEST_CASE("Property auction resumes high bid and remaining bidders without double purchase","[save]") {
    auto g=started();
    g.roll_movement(a,DiceRoll{1,2}); g.decline_landing(a);
    g.bid(a,41);
    auto copy=roundtrip(g);
    CHECK(copy.minimum_bid()==42);
    g.bid(b,51);copy.bid(b,51);g.pass_auction(a);copy.pass_auction(a);
    CHECK(copy.property(at(3)).owner==b); same(g,copy);
}
TEST_CASE("Pending building auction keeps actual cost basis and inventory","[save]") {
    SetupRules r; r.require_complete_group=false; r.house_limit=1; r.bank_budget=4000;
    auto g=started(r);
    buy(g,a,{1,2}); buy(g,b,{2,4});
    g.start_building_auction(a,{{a,at(3)},{b,at(6)}});
    g.bid_building(a,51,g.preview_building_bid(a,51));
    auto copy=roundtrip(g);
    g.bid_building(b,61,g.preview_building_bid(b,61));copy.bid_building(b,61,copy.preview_building_bid(b,61));
    g.pass_building(a);copy.pass_building(a);
    CHECK(copy.property(at(6)).development_costs[0].cost==61);
    CHECK(copy.bank().houses_available==0U);same(g,copy);
    (void)roundtrip(copy);
}
TEST_CASE("Pending trade counteroffer restores same identity and complete preview","[save]") {
    SetupRules r; r.bank_budget=4000;
    auto g=started(r);buy(g,a,{1,2});buy(g,b,{2,3});
    TradeTerms terms{a,b,{0,{at(3)},{}},{10,{at(5)},{}},{}};
    g.propose_trade(terms,g.preview_trade(terms));
    TradeTerms counter{b,a,{15,{at(5)},{}},{0,{at(3)},{}},{}};
    g.counter_trade(b,g.pending_trade()->id,counter,g.preview_trade(counter));
    auto copy=roundtrip(g);
    g.accept_trade(a,g.pending_trade()->id,g.pending_trade()->preview);
    copy.accept_trade(a,copy.pending_trade()->id,copy.pending_trade()->preview);
    same(g,copy); CHECK(copy.property(at(5)).owner==a);
    (void)roundtrip(copy);
}
TEST_CASE("Pending rent debt and financing trade restore without duplicate settlement","[save]") {
    SetupRules r; r.advanced_controls_enabled=true; r.bank_budget=4000;
    auto g=started(r);buy(g,a,{1,2});
    g.advanced_set_cash(b,0);g.roll_movement(b,DiceRoll{1,2});
    REQUIRE(g.resolve_owned_landing(b));REQUIRE(g.pending_debt());
    auto copy=roundtrip(g);
    TradeTerms terms{b,a,{0,{},{}},{20,{},{}},{}};
    g.propose_trade(terms,g.preview_trade(terms));copy.propose_trade(terms,copy.preview_trade(terms));
    copy=roundtrip(copy);
    g.accept_trade(a,g.pending_trade()->id,g.pending_trade()->preview);
    copy.accept_trade(a,copy.pending_trade()->id,copy.pending_trade()->preview);
    g.pay_pending_debt(b);copy.pay_pending_debt(b);same(g,copy);
    CHECK_THROWS(copy.pay_pending_debt(b));
    CHECK(copy.square_statistics(at(3)).lifetime.rent_received==4);
}
TEST_CASE("Queued compulsory jail fine saves movement dice and resumes exact original roll","[save]") {
    SetupRules r; r.advanced_controls_enabled=true; r.jail_attempt_limit=1;
    auto g=started(r);
    g.roll_movement(a,DiceRoll{14,16});pass(g,b,{9,11});
    g.advanced_set_cash(a,0);g.roll_movement(a,DiceRoll{1,2});
    REQUIRE(g.phase()==TurnPhase::awaiting_jail_fine);
    auto copy=roundtrip(g);
    // Cash-only financing trade is legal while the debtor is jailed.
    TradeTerms terms{a,b,{0,{},{}},{50,{},{}},{}};
    for(auto* state:{&g,&copy}) {
        state->propose_trade(terms,state->preview_trade(terms));
        state->accept_trade(b,state->pending_trade()->id,state->pending_trade()->preview);
        state->pay_pending_debt(a);
    }
    same(g,copy);CHECK(copy.player(a).location==at(13));CHECK_FALSE(copy.player(a).jailed);
}
TEST_CASE("Held release card and ambiguous card choice are captured with exact deck provenance","[save]") {
    SetupRules r; r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test release",CardAction::release_card,0,0,{}}}};
    r.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,{{2,"Test choice",CardAction::pay_or_chance,10,0,{}}}};
    auto g=started(r);g.roll_movement(a,DiceRoll{3,4});g.draw_card(a);
    g.roll_movement(b,DiceRoll{1,1});g.draw_card(b);
    REQUIRE(g.phase()==TurnPhase::awaiting_card_choice);
    auto copy=roundtrip(g);
    CHECK(copy.player(a).jail_cards.size()==1U);
    CHECK(copy.deck(DeckKind::chance).order.empty());
    g.choose_card_action(b,CardChoice::pay);copy.choose_card_action(b,CardChoice::pay);
    same(g,copy);
}
TEST_CASE("Bankruptcy inherited mortgage decision resumes and victory is preserved","[save]") {
    SetupRules r; r.starting_cash=1000; r.bankruptcy_auctions_enabled=false;
    auto spaces=make_us_board().spaces();
    spaces[3].deed->price=1000;spaces[3].deed->mortgage_value=500;
    spaces[5].deed->price=1000;spaces[5].deed->mortgage_value=500;
    std::get<RailroadRents>(spaces[5].deed->rents).by_count[0]=10000;
    auto g=started(r,BoardDefinition("test",1,"$",spaces));
    buy(g,a,{1,2});buy(g,b,{2,3});
    g.mortgage(a,at(3));g.roll_movement(a,DiceRoll{1,1});REQUIRE(g.resolve_owned_landing(a));
    g.declare_bankruptcy(a,g.preview_bankruptcy(a));
    REQUIRE(g.phase()==TurnPhase::awaiting_bankruptcy_mortgages);
    auto copy=roundtrip(g);
    g.choose_bankruptcy_mortgages(b,{{at(3),MortgageTransferChoice::redeem}});
    copy.choose_bankruptcy_mortgages(b,{{at(3),MortgageTransferChoice::redeem}});
    copy=roundtrip(copy);
    REQUIRE(copy.pending_debt());
    g.mortgage(b,at(5));copy.mortgage(b,at(5));
    g.pay_pending_debt(b);copy.pay_pending_debt(b);same(g,copy);
    REQUIRE(copy.phase()==TurnPhase::finished);
    CHECK(roundtrip(copy).victory().winner==b);
}
TEST_CASE("Pending intervention preserves identifier and independent RNG; manual and automatic confirmations resume","[save]") {
    SetupRules r; r.advanced_controls_enabled=true; r.first_stalemate_enabled=true;
    auto g=started(r);buy(g,a,{1,2});buy(g,b,{2,3});
    g.advanced_request_first_stalemate();
    auto copy=roundtrip(g);
    REQUIRE(copy.pending_stalemate());
    g.decide_stalemate(g.pending_stalemate()->id,true);copy.decide_stalemate(copy.pending_stalemate()->id,true);same(g,copy);
    for(auto* state:{&g,&copy}) {
        state->advanced_relocate(a,at(0));state->advanced_relocate(b,at(0));
    }
    while(g.completed_moves()<150U) {
        pass(g,*g.current_player(),{9,11});
        pass(copy,*copy.current_player(),{9,11});
    }
    copy=roundtrip(copy);
    REQUIRE(copy.pending_stalemate());
    g.decide_stalemate(g.pending_stalemate()->id,false);copy.decide_stalemate(copy.pending_stalemate()->id,false);same(g,copy);
}
TEST_CASE("File APIs atomically replace a slot and allow named saves","[save]") {
    TempDirectory dir;
    const auto slot=save_slot_path(dir.path,10);
    CHECK_THROWS_AS(save_slot_path(dir.path,0),SaveError);
    CHECK_THROWS_AS(save_slot_path(dir.path,11),SaveError);
    auto g=started();save_game(g,slot);same(g,load_game(slot));
    pass(g,a,{9,11});save_game(g,slot);same(g,load_game(slot));
    const auto named=dir.path/"named game.mretro";save_game(g,named);same(g,load_game(named));
    const auto target=dir.path/"existing-directory";
    REQUIRE(std::filesystem::create_directory(target));
    std::ofstream(target/"untouched").put('x');
    CHECK_THROWS_AS(save_game(g,target),SaveError);
    CHECK(std::filesystem::exists(target/"untouched"));
    same(g,load_game(slot));
    CHECK(std::none_of(std::filesystem::directory_iterator(dir.path),std::filesystem::directory_iterator{},
        [](const auto& entry){return entry.path().filename().string().starts_with(".mretro-tmp-");}));
}
TEST_CASE("Corrupt truncated oversized incompatible and structurally invalid saves reject without replacing game","[save]") {
    auto g=started();
    const auto valid=serialize_game(g);
    for(std::size_t size:{std::size_t{0},std::size_t{8},std::size_t{31},valid.size()-1}) {
        CHECK_THROWS_AS(deserialize_game(std::span(valid).first(size)),SaveError);
    }
    auto bad=valid;bad[8]=static_cast<std::uint8_t>(save_format_version+1U);CHECK_THROWS_AS(deserialize_game(bad),SaveError);
    bad=valid;bad.back()^=1U;CHECK_THROWS_AS(deserialize_game(bad),SaveError);
    bad=valid;bad.push_back(0);CHECK_THROWS_AS(deserialize_game(bad),SaveError);
    // Recompute checksum for a bad profile string length; parser must still reject.
    bad=valid;for(unsigned i=32;i<40;++i)bad[i]=255;rechecksum(bad);
    CHECK_THROWS_AS(deserialize_game(bad),SaveError);
    // Empty profile (valid lengths/checksum but invalid board metadata).
    bad=valid;const auto length=static_cast<std::size_t>(bad[32]);REQUIRE((length>0U && length<256U));
    std::fill(bad.begin()+32,bad.begin()+40,std::uint8_t{0});
    bad.erase(bad.begin()+40,bad.begin()+40+static_cast<std::ptrdiff_t>(length));
    const auto n=static_cast<std::uint64_t>(bad.size()-32U);
    for(unsigned i=0;i<8U;++i)bad[16U+i]=static_cast<std::uint8_t>(n>>(8U*i));
    rechecksum(bad);
    CHECK_THROWS_AS(deserialize_game(bad),SaveError);
    CHECK(serialize_game(g)==valid);
}

TEST_CASE("Rechecksummed inconsistent finite bank and duplicate card state are rejected","[save]") {
    SetupRules r; r.advanced_controls_enabled=true; r.bank_budget=5000;
    constexpr Money unique_cash=INT64_C(123456789);
    auto g=started(r);
    g.advanced_set_cash(a,unique_cash);
    auto bytes=serialize_game(g);
    const auto pattern=[](std::uint64_t value) {
        std::array<std::uint8_t,8> out{};
        for(unsigned i=0;i<8U;++i) out[i]=static_cast<std::uint8_t>(value>>(8U*i));
        return out;
    };
    const auto cash=pattern(static_cast<std::uint64_t>(unique_cash));
    const auto it=std::search(bytes.begin()+32,bytes.end(),cash.begin(),cash.end());
    REQUIRE(it!=bytes.end());
    REQUIRE(std::search(it+8,bytes.end(),cash.begin(),cash.end())==bytes.end());
    *it = static_cast<std::uint8_t>(*it+1U);
    rechecksum(bytes);
    CHECK_THROWS_AS(deserialize_game(bytes),SaveError);

    constexpr std::uint64_t one=UINT64_C(0x0123456789abcdef);
    constexpr std::uint64_t two=UINT64_C(0x0fedcba987654321);
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{one,"Custom A",CardAction::collect_bank,1,0,{}},{two,"Custom B",CardAction::collect_bank,2,0,{}}}};
    auto cards=started(r);
    bytes=serialize_game(cards);
    const auto first=pattern(one),second=pattern(two);
    auto last=std::find_end(bytes.begin()+32,bytes.end(),first.begin(),first.end());
    REQUIRE(last!=bytes.end());
    std::copy(second.begin(),second.end(),last);
    rechecksum(bytes);
    CHECK_THROWS_AS(deserialize_game(bytes),SaveError);
}

// The fixture uses one human and one neutral profile named "profile":
// two optional flags, name length and bytes, difficulty, preference length and ten group IDs.
constexpr std::size_t fixture_v17_v18_extension=2U*(39U*8U+7U*8U+2U)+8U;
constexpr std::size_t fixture_v11_extension=fixture_v17_v18_extension+1U+18U+1U+25U+8U;
constexpr std::size_t fixture_v10_extension=18U+fixture_v11_extension;
constexpr std::size_t fixture_v7_v8_extension=fixture_v10_extension+2U+8U+7U+8U+8U+10U*8U+1U+8U;

TEST_CASE("Version-one portable fixture has identical length and checksum on both platforms","[save]") {
    SetupRules r; r.starting_cash=1234; r.bank_budget=3000;
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{3,"Test A",CardAction::collect_bank,1,0,{}}}};
    r.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,{{4,"Test B",CardAction::pay_bank,2,0,{}}}};
    const auto current=serialize_game(fresh(r));
    // A game with no bankruptcy queue has an identical v2/v3 payload.
    auto v2=current;
    // v4 appends 50 bytes; disabled v5 adds 18 bytes.
    v2.resize(v2.size()-68U-fixture_v7_v8_extension);
    v2[8]=2;
    const auto v2_body=static_cast<std::uint64_t>(v2.size()-32U);
    for(unsigned i=0;i<8U;++i) v2[16U+i]=static_cast<std::uint8_t>(v2_body>>(8U*i));
    rechecksum(v2);
    CHECK(serialize_game(deserialize_game(v2))==current);
    auto bytes=v2;
    REQUIRE(bytes.size()==12235U+68U);
    bytes.resize(12235U);
    bytes[8]=1;
    const auto body_size=static_cast<std::uint64_t>(bytes.size()-32U);
    for(unsigned i=0;i<8U;++i) bytes[16U+i]=static_cast<std::uint8_t>(body_size>>(8U*i));
    rechecksum(bytes);
    // Fixed version-one fixture. No native endian, ABI or RNG-library bytes.
    REQUIRE(bytes.size()==12235U);
    std::uint64_t sum=0;
    for(unsigned i=0;i<8U;++i)sum |= static_cast<std::uint64_t>(bytes[24U+i])<<(8U*i);
    CHECK(sum==UINT64_C(0xa9281595e550b39e));
    CHECK(current==serialize_game(deserialize_game(bytes)));
}

TEST_CASE("Version-two pending advanced elimination migrates without changing the auction or audit history","[save][resign]") {
    SetupRules r; r.advanced_controls_enabled=true;
    auto g=started(r);
    buy(g,a,{1,2});
    g.advanced_eliminate(a,true);
    REQUIRE(g.auction());
    REQUIRE(g.bankruptcy_context()->advanced_elimination);
    const auto current=serialize_game(g);
    auto legacy=current;
    legacy.resize(legacy.size()-68U-fixture_v7_v8_extension);
    REQUIRE(legacy.back()==0); // v3 resignation flag, absent from v2
    legacy.pop_back();
    legacy[8]=2;
    const auto size=static_cast<std::uint64_t>(legacy.size()-32U);
    for(unsigned i=0;i<8U;++i) legacy[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(legacy);
    auto copy=deserialize_game(legacy);
    const auto migrated=serialize_game(copy);
    CHECK(std::equal(migrated.begin()+32,migrated.end()-fixture_v17_v18_extension,current.begin()+32));
    CHECK_FALSE(copy.player(a).activity.complete);
    CHECK(copy.audit_history()==g.audit_history());
    CHECK_FALSE(copy.bankruptcy_context()->voluntary_resignation);
    copy.pass_auction(b);
    g.pass_auction(b);
    CHECK(copy.phase()==g.phase());
    CHECK(copy.player(a).cash==g.player(a).cash);
    CHECK(copy.player(b).cash==g.player(b).cash);
}

TEST_CASE("A rechecksummed save cannot restore a deed auction disabled by its rules","[save][rules]") {
    const auto enabled=serialize_game(fresh());
    SetupRules r; r.auctions_enabled=false;
    const auto disabled=serialize_game(fresh(r));
    REQUIRE(enabled.size()==disabled.size());
    std::vector<std::size_t> offsets;
    for (std::size_t i=32;i<enabled.size();++i)
        if(enabled[i]!=disabled[i]) offsets.push_back(i);
    REQUIRE(offsets.size()==1U);
    auto g=started();
    g.roll_movement(a,DiceRoll{1,2});
    g.decline_landing(a);
    REQUIRE(g.auction());
    auto altered=serialize_game(g);
    REQUIRE(altered[offsets.front()]==1U);
    altered[offsets.front()]=0;
    rechecksum(altered);
    CHECK_THROWS_AS(deserialize_game(altered),SaveError);
}

TEST_CASE("Version-four saves migrate with speed die disabled and independent seed","[save][speed]") {
    auto g=started();
    const auto current=serialize_game(g);
    auto old=current;
    old.resize(old.size()-18U-fixture_v7_v8_extension);
    old[8]=4;
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    for(unsigned i=0;i<8U;++i) old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(old);
    const auto restored=deserialize_game(old);
    CHECK_FALSE(restored.rules().speed_die_enabled);
    CHECK(restored.rules().speed_die_extra_cash==1000);
    CHECK(serialize_game(restored)==current);
}

TEST_CASE("Version-five sessions migrate to version thirteen without changing the saved state","[save][rule_changes]") {
    const auto current=serialize_game(started());
    auto old=current;
    old.resize(old.size()-fixture_v7_v8_extension);
    old[8]=5; // v6 adds an audit kind without changing payload layout
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    for(unsigned i=0;i<8U;++i) old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(old);
    CHECK(serialize_game(deserialize_game(old))==current);
}


TEST_CASE("Version-six AI labels migrate and invalid saved preference IDs are rejected","[save][ai]") {
    const auto g=started();
    const auto current=serialize_game(g);
    auto legacy=current;
    legacy.resize(legacy.size()-fixture_v7_v8_extension);
    legacy[8]=6;
    const auto size=static_cast<std::uint64_t>(legacy.size()-32U);
    for(unsigned i=0;i<8U;++i) legacy[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(legacy);
    auto restored=deserialize_game(legacy);
    CHECK(restored.player(b).advanced==g.player(b).advanced);
    CHECK(restored.player(b).personality==g.player(b).personality);
    CHECK(serialize_game(restored)==current);
    auto corrupted=current;
    corrupted[corrupted.size()-17U-fixture_v10_extension]=255U;
    rechecksum(corrupted);
    CHECK_THROWS_AS(deserialize_game(corrupted),SaveError);
}

TEST_CASE("Version-seven saves migrate with no automated trade attempt history","[save][ai][trade]") {
    const auto current=serialize_game(started());
    auto old=current;
    old.resize(old.size()-8U-fixture_v10_extension); // v9 luck stream
    REQUIRE(old.back()==0);
    old.pop_back();
    old[8]=7;
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    for(unsigned i=0;i<8U;++i) old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(old);
    CHECK(serialize_game(deserialize_game(old))==current);
    auto corrupted=current;
    corrupted[corrupted.size()-9U-fixture_v10_extension]=1; // a nonempty history flag with no payload
    rechecksum(corrupted);
    CHECK_THROWS_AS(deserialize_game(corrupted),SaveError);
}

TEST_CASE("Rechecksummed automated trade history rejects self or unknown peer IDs","[save][ai][trade]") {
    SetupRules r;r.advanced_controls_enabled=true;
    auto g=started(r);
    g.advanced_set_controller(a,ControllerKind::predefined_ai,"normal");
    const TradeTerms terms{a,b,{1,{},{}},{0,{},{}},{}};
    g.propose_ai_trade(terms,g.preview_trade(terms));
    g.reject_trade(b,g.pending_trade()->id);
    const auto saved=serialize_game(g);
    CHECK_FALSE(deserialize_game(saved).can_ai_propose_trade(a,b));
    auto legacy=saved;
    legacy.resize(legacy.size()-16U); // v18 vector length plus one initiator
    legacy[8]=17;
    const auto body=static_cast<std::uint64_t>(legacy.size()-32U);
    for(unsigned i=0;i<8U;++i) legacy[16U+i]=static_cast<std::uint8_t>(body>>(8U*i));
    rechecksum(legacy);
    CHECK(serialize_game(deserialize_game(legacy))==saved);
    auto invalid_initiator=saved;
    invalid_initiator[invalid_initiator.size()-8U]=255U;
    rechecksum(invalid_initiator);
    CHECK_THROWS_AS(deserialize_game(invalid_initiator),SaveError);
    // Before the v9 stream, the final v8 field is the last (one) peer ID, encoded as eight bytes.
    auto bad=saved;
    REQUIRE(bad[bad.size()-24U-fixture_v10_extension]==static_cast<std::uint8_t>(b));
    bad[bad.size()-24U-fixture_v10_extension]=static_cast<std::uint8_t>(a);
    rechecksum(bad);
    CHECK_THROWS_AS(deserialize_game(bad),SaveError);
    bad=saved;
    bad[bad.size()-24U-fixture_v10_extension]=255U;
    rechecksum(bad);
    CHECK_THROWS_AS(deserialize_game(bad),SaveError);
}

TEST_CASE("Version-eight saves migrate with a fresh independent luck stream","[save][luck]") {
    const auto current=serialize_game(started());
    auto old=current;
    old.resize(old.size()-8U-fixture_v10_extension);
    old[8]=8;
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    for(unsigned i=0;i<8U;++i) old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(old);
    CHECK(serialize_game(deserialize_game(old))==current);
}

TEST_CASE("Luck audit records reject malformed settings and impossible recorded faces","[save][luck]") {
    SetupRules r;r.advanced_controls_enabled=true;
    auto g=started(r);
    g.advanced_set_luck(a,100);
    (void)g.roll_movement(a);
    const auto saved=serialize_game(g);
    const std::string marker="luck=100; ";
    const auto found=std::search(saved.begin(),saved.end(),marker.begin(),marker.end());
    REQUIRE(found!=saved.end());
    const auto offset=static_cast<std::size_t>(found-saved.begin());
    auto bad=saved;
    bad[offset+5U]=static_cast<std::uint8_t>('9');
    rechecksum(bad);
    CHECK_THROWS_AS(deserialize_game(bad),SaveError);
    bad=saved;
    bad[offset+marker.size()]=static_cast<std::uint8_t>('0');
    rechecksum(bad);
    CHECK_THROWS_AS(deserialize_game(bad),SaveError);
}

TEST_CASE("Version-nine sessions migrate with cheating disabled and a fresh independent stream","[save][cheating]") {
    const auto current=serialize_game(started());
    auto old=current;
    old.resize(old.size()-fixture_v10_extension);
    old[8]=9;
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    for(unsigned i=0;i<8U;++i) old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(old);
    CHECK(serialize_game(deserialize_game(old))==current);
}

TEST_CASE("Rechecksummed rent-challenge saves reject expired pending challenge and malformed audit","[save][cheating]") {
    SetupRules r;r.cheating_enabled=true;r.advanced_controls_enabled=true;
    auto g=started(r);
    buy(g,a,{1,2});
    auto settings=g.player(b).advanced;settings.cheat_probability=100;
    g.advanced_set_player_settings(b,settings);
    g.roll_movement(b,DiceRoll{1,2});
    REQUIRE(g.resolve_owned_landing(b));
    REQUIRE(g.pending_rent_challenge());
    const auto current=serialize_game(g);
    auto corrupt=current;
    // The v10 pending challenge's final field is elapsed time.
    corrupt[corrupt.size()-8U-fixture_v11_extension]=0x10U;
    corrupt[corrupt.size()-7U-fixture_v11_extension]=0x27U; // 10000 ms, must already have resolved
    rechecksum(corrupt);
    CHECK_THROWS_AS(deserialize_game(corrupt),SaveError);
    corrupt=current;
    const std::string marker="rent_cheat.attempt";
    const auto found=std::search(corrupt.begin(),corrupt.end(),marker.begin(),marker.end());
    REQUIRE(found!=corrupt.end());
    const auto index=static_cast<std::size_t>(found-corrupt.begin());
    corrupt[index]='X';
    rechecksum(corrupt);
    CHECK_THROWS_AS(deserialize_game(corrupt),SaveError);
}

TEST_CASE("Version-eleven saves migrate with empty trade rejection memory","[save][ai][trade]") {
    const auto current=serialize_game(started());
    auto old=current;
    old.resize(old.size()-28U-fixture_v17_v18_extension); // v15, v12 empty rejected-offer vector and v14 decision flag
    old[8]=11;
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    for(unsigned i=0;i<8U;++i) old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(old);
    CHECK(serialize_game(deserialize_game(old))==current);
}


TEST_CASE("Version-thirteen saves migrate with no human rent decision","[save][cheating]") {
    const auto current=serialize_game(started());
    auto old=current;old.resize(old.size()-20U-fixture_v17_v18_extension);old[8]=13;
    const auto size=static_cast<std::uint64_t>(old.size()-32U);
    for(unsigned i=0;i<8U;++i) old[16U+i]=static_cast<std::uint8_t>(size>>(8U*i));
    rechecksum(old);
    auto g=deserialize_game(old);
    CHECK_FALSE(g.pending_rent_decision());
    CHECK(serialize_game(g)==current);
}

TEST_CASE("Ordinary substitution preserves profile identity and the seat's assets","[save][profiles]") {
    SetupRules r;r.starting_deeds_per_player=1;
    PlayerSetup human{"Guest profile",ControllerKind::human,{}};
    human.human_profile_id=42;
    GameState g(make_us_board(),r,{human,{"AI",ControllerKind::random_ai,{}}},123);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    const auto cash=g.player(a).cash;
    const auto rng=g.rng_state();
    g.substitute_controller(a,ControllerKind::random_ai,AiDifficulty::hard);
    CHECK(g.player(a).setup.human_profile_id==42);
    CHECK(g.player(a).controller_type_changed);
    CHECK(g.player(a).cash==cash);
    CHECK(g.rng_state()==rng);
    REQUIRE(g.player(a).personality);
    CHECK(g.player(a).personality->difficulty==AiDifficulty::hard);
    CHECK(g.audit_history().back().kind==AuditKind::controller_substitution);
    auto copy=deserialize_game(serialize_game(g));
    CHECK(copy.player(a).setup.human_profile_id==42);
    CHECK(copy.player(a).controller_type_changed);
    copy.substitute_controller(a,ControllerKind::human);
    CHECK(copy.player(a).controller_type_changed);
    CHECK_FALSE(copy.player(a).personality);
    CHECK(copy.player(a).cash==cash);
    CHECK(serialize_game(deserialize_game(serialize_game(copy)))==serialize_game(copy));
}

TEST_CASE("Ordinary substitution cannot add a second human in a cheating game","[save][profiles][cheating]") {
    SetupRules r;r.cheating_enabled=true;r.max_cheat_attempts=1;
    GameState g(make_us_board(),r,{{"Human",ControllerKind::human,{}},{"AI",ControllerKind::random_ai,{}}},123);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    const auto bytes=serialize_game(g);
    CHECK_THROWS(g.substitute_controller(b,ControllerKind::human));
    CHECK(serialize_game(g)==bytes);
    g.substitute_controller(a,ControllerKind::random_ai);
    CHECK(g.player(a).advanced.cheats_left==1);
    g.substitute_controller(b,ControllerKind::human);
    CHECK(g.player(b).advanced.cheats_left==1);
    CHECK(g.player(b).controller_type_changed);
    g.roll_movement(a,DiceRoll{1,2});
    CHECK_THROWS(g.substitute_controller(a,ControllerKind::human));
}

TEST_CASE("Version 15 unfinished saves migrate without manufacturing a competitive result","[save][victory]") {
    auto bytes=serialize_game(started());
    bytes.resize(bytes.size()-fixture_v17_v18_extension);
    REQUIRE(bytes.back()==0U);
    bytes.pop_back();bytes[8]=15U;
    const auto size=static_cast<std::uint64_t>(bytes.size()-32U);
    for(unsigned i=0;i<8U;++i) bytes[16U+i]=static_cast<std::uint8_t>(size>>(i*8U));
    rechecksum(bytes);
    const auto g=deserialize_game(bytes);
    CHECK_FALSE(g.competitive_result());
    CHECK(g.phase()==TurnPhase::awaiting_roll);
}

TEST_CASE("GUI session saves preserve native engine bytes and independent presentation","[save][session]") {
    TempDirectory dir;
    auto g=started();
    g.roll_movement(a,DiceRoll{1,2}); // pending purchase
    SessionPresentation p;
    std::swap(p.colors[0],p.colors[1]);std::swap(p.shapes[0],p.shapes[2]);
    p.elapsed_ms=987654;
    const auto path=dir.path/"session.mretro";
    save_session({g,p},path);
    auto restored=load_session(path);
    CHECK(restored.presentation==p);
    same(g,restored.game);
    same(g,load_game(path)); // engine callers also understand the envelope
    g.purchase_landing(a,g.preview_purchase(a));
    restored.game.purchase_landing(a,restored.game.preview_purchase(a));
    same(g,restored.game);
    save_game(g,dir.path/"legacy.mretro");
    const auto legacy=load_session(dir.path/"legacy.mretro");
    same(g,legacy.game);
    CHECK(legacy.presentation==SessionPresentation{});
    auto invalid=p;invalid.colors[0]=invalid.colors[1];
    CHECK_THROWS_AS(save_session({g,invalid},path),SaveError);
    CHECK(load_session(path).presentation==p);
    std::ofstream corrupt(path,std::ios::binary|std::ios::trunc);corrupt<<"broken";corrupt.close();
    CHECK_THROWS_AS(load_session(path),SaveError);
}

TEST_CASE("Solo session persists the acknowledged competitive result and large balances","[save][session]") {
    TempDirectory dir;
    SetupRules r;r.continue_with_sole_survivor=true;r.free_parking_fixed_reward=5000;
    auto g=started(r);
    g.resign(a,true);
    REQUIRE(g.solo_playing());
    SessionPresentation p;p.victory_acknowledged=true;p.elapsed_ms=123456;
    save_session({g,p},dir.path/"solo.mretro");
    const auto restored=load_session(dir.path/"solo.mretro");
    same(g,restored.game);
    CHECK(restored.presentation==p);
    CHECK(restored.game.solo_playing());
    CHECK(restored.game.competitive_result()->outcome.winner==b);
}

TEST_CASE("Version 16 activity migration marks missing counters instead of inventing rolls","[save][statistics]") {
    auto game=started();
    buy(game,a,{1,2});
    auto bytes=serialize_game(game);
    REQUIRE(game.player(a).activity.dice_totals[1]==1U);
    bytes.resize(bytes.size()-fixture_v17_v18_extension);
    bytes[8]=16;
    const auto size=static_cast<std::uint64_t>(bytes.size()-32U);
    for(unsigned i=0;i<8U;++i) bytes[16U+i]=static_cast<std::uint8_t>(size>>(i*8U));
    rechecksum(bytes);
    const auto restored=deserialize_game(bytes);
    CHECK_FALSE(restored.player(a).activity.complete);
    CHECK(restored.player(a).activity.dice_totals[1]==0U);
    CHECK(restored.player_statistics(a).completed_moves==1U);
}
