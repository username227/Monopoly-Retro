#include "save_codec.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string_view>
#include <limits>
#include <set>
#include <tuple>

namespace property_game {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw SaveError(message);
}
template<class T> bool contains(const std::vector<T>& items, const T& item) {
    return std::find(items.begin(),items.end(),item) != items.end();
}
template<class T> bool unique(const std::vector<T>& items) {
    return std::set<T>(items.begin(),items.end()).size() == items.size();
}
std::uint64_t add_counter(std::uint64_t a, std::uint64_t b) {
    require(b <= std::numeric_limits<std::uint64_t>::max()-a,"Saved counter overflow");
    return a+b;
}
// Luck records are historical: dice-side rules may have changed since the
// event. Validate against the maximum legal face range, not today's setting.
std::optional<std::uint64_t> parse_unsigned(std::string_view value) {
    if (value.empty()) return std::nullopt;
    std::uint64_t number=0;
    const auto result=std::from_chars(value.data(),value.data()+value.size(),number);
    if (result.ec!=std::errc{} || result.ptr!=value.data()+value.size()) return std::nullopt;
    return number;
}
bool parse_luck_number(std::string_view value,int low,int high) {
    if (value.empty()) return false;
    int number=0;
    const auto result=std::from_chars(value.data(),value.data()+value.size(),number);
    return result.ec==std::errc{} && result.ptr==value.data()+value.size() &&
           number>=low && number<=high;
}
bool parse_luck_roll(std::string_view value,bool& speed) {
    const auto plus=value.find('+');
    if (plus==std::string_view::npos || !parse_luck_number(value.substr(0,plus),1,20)) return false;
    const auto first=value.substr(0,plus);
    value.remove_prefix(plus+1);
    const auto slash=value.find('/');
    speed=slash!=std::string_view::npos;
    if (!parse_luck_number(value.substr(0,slash),1,speed?6:20)) return false;
    if (!speed) return true;
    return parse_luck_number(first,1,6) &&
           value.substr(slash).starts_with("/speed=") &&
           parse_luck_number(value.substr(slash+7),1,5);
}
bool valid_luck_audit(const AuditEntry& a) {
    std::string_view after=a.after;
    if (!after.starts_with("luck=")) return false;
    after.remove_prefix(5);
    const auto split=after.find("; ");
    if (split==std::string_view::npos) return false;
    const auto setting=after.substr(0,split);
    if (!parse_luck_number(setting,-100,-1) && !parse_luck_number(setting,1,100)) return false;
    bool natural_speed=false,selected_speed=false;
    return parse_luck_roll(a.before,natural_speed) && parse_luck_roll(after.substr(split+2),selected_speed) &&
           natural_speed==selected_speed && (!natural_speed || a.field=="luck.movement");
}
constexpr auto ledger_fields = std::array{
    &PropertyLedger::rent_received,&PropertyLedger::rent_written_off,&PropertyLedger::acquisition_cash,
    &PropertyLedger::disposition_cash,&PropertyLedger::construction_cost,&PropertyLedger::building_resale,
    &PropertyLedger::forced_building_resale,&PropertyLedger::building_basis_removed,&PropertyLedger::forced_basis_removed,
    &PropertyLedger::mortgage_advances,&PropertyLedger::mortgage_principal_repaid,&PropertyLedger::mortgage_interest_paid,
    &PropertyLedger::mortgage_transfer_fees,&PropertyLedger::mortgage_principal_written_off,&PropertyLedger::noncash_acquired_face_value};
void validate_ledger(const PropertyLedger& ledger) {
    for (const auto field : ledger_fields) require(ledger.*field >= 0,"Negative property statistic");
    require(ledger.forced_building_resale <= ledger.building_resale &&
            ledger.forced_basis_removed <= ledger.building_basis_removed,"Invalid forced-sale statistic");
}
}

void SaveCodec::validate(const GameState& g) {
    using P = TurnPhase;
    const auto& r = g.rules_;
    validate_rule_values(r);
    const auto count = g.players_.size();
    require(!r.cheating_enabled || std::count_if(g.players_.begin(),g.players_.end(),
        [](const auto& p){return p.active && p.setup.controller==ControllerKind::human;})<=1,
        "Cheating requires at most one human seat");
    const auto known = [&](PlayerId p) {
        const auto number = static_cast<std::size_t>(p);
        return number >= 1 && number <= count;
    };
    const auto active = [&](PlayerId p) { return known(p) && g.player(p).active; };
    const auto known_optional = [&](std::optional<PlayerId> p) { return !p || known(*p); };
    const auto check_dice = [&](DiceRoll roll) { validate_roll(roll,r.dice_sides); };
    const auto check_deed = [&](SpaceId s) { require(g.board_.by_id(s).deed.has_value(),"Expected saved deed"); };
    const auto validate_activity=[&](const PlayerActivityStatistics& a) {
        std::uint64_t rolls=0;
        for(auto n:a.dice_totals) rolls=add_counter(rolls,n);
        require(a.doubles<=rolls&&a.jail_rolls<=rolls&&(!a.complete||a.auctions_won<=a.auction_bids),
            "Invalid player activity statistics");
    };
    for(const auto& p:g.players_) validate_activity(p.activity);
    require(g.square_stats_.size() == g.board_.spaces().size() && g.player_stats_.size() == count,"Wrong statistics dimensions");
    require(g.bank_.cash_reserve.has_value() == r.bank_budget.has_value() && g.bank_.parking_escrow >= 0 &&
            (!g.bank_.cash_reserve || *g.bank_.cash_reserve >= 0),"Invalid saved cash reserve");
    require(r.free_parking_tax_jackpot || g.bank_.parking_escrow == 0,"Parking escrow without enabled jackpot");
    Money circulating = 0;
    if (r.bank_budget) circulating = checked_add(*g.bank_.cash_reserve,g.bank_.parking_escrow);
    std::uint64_t moves = 0;
    std::set<std::uint64_t> profile_ids;
    for (std::size_t i=0;i<count;++i) {
        const auto& p = g.players_[i];
        require(p.id == static_cast<PlayerId>(i+1) && p.cash >= 0,"Invalid player ID or cash");
        (void)g.board_.by_id(p.location);
        require(p.failed_jail_rolls <= r.jail_attempt_limit &&
                (p.jailed ? p.active && p.location == g.jail_space() : p.failed_jail_rolls == 0),
                "Invalid incarceration state");
        if (!p.active) require(p.cash == 0 && p.jail_cards.empty(),"Eliminated player still has assets");
        if (p.next_throw) {
            require(r.advanced_controls_enabled,"Queued throw in locked game");
            check_dice(*p.next_throw);
        }
        const auto& a = p.advanced;
        require(a.sell_willingness <= 100U && a.luck_probability <= 100U && a.observant <= 99U &&
                a.cheat_probability <= 100U && a.colour <= 0xffffffU &&
                a.luck_candidates >= 1U && a.luck_candidates <= 20U,"Invalid saved player policy");
        const bool ai=p.setup.controller!=ControllerKind::human;
        if(p.setup.human_profile_id) require(profile_ids.insert(p.setup.human_profile_id).second &&
            (!ai || p.controller_type_changed || g.victory_.kind!=VictoryKind::none),"Invalid saved human profile");
        require(ai==p.personality.has_value(),"AI personality/controller mismatch");
        require((p.setup.controller==ControllerKind::predefined_ai)==p.setup.personality_id.has_value(),
                "AI profile ID/controller mismatch");
        if(p.setup.personality_id) require(!p.setup.personality_id->empty() &&
            std::any_of(p.setup.personality_id->begin(),p.setup.personality_id->end(),
                [](char ch){return std::isspace(static_cast<unsigned char>(ch))==0;}),
            "Empty profile ID");
        if(p.personality) validate_ai_profile({*p.personality,a});
        if (r.cheating_enabled) require(a.cheats_left<=r.max_cheat_attempts,"Invalid remaining cheat attempts");
        if (!r.advanced_controls_enabled && !ai) {
            auto expected=AdvancedPlayerSettings{};
            if (r.cheating_enabled) expected.cheats_left=a.cheats_left;
            require(a==expected,"Advanced settings in locked human seat");
        }
        if (r.bank_budget) circulating = checked_add(circulating,p.cash);
        const auto& s = g.player_stats_[i];
        require(s.rent_paid >= 0 && s.rent_received >= 0 && s.taxes_paid >= 0 && s.jail_fines_paid >= 0 &&
                s.card_payments >= 0 && s.card_receipts >= 0 && s.salary_received >= 0 && s.bank_shortfall >= 0 &&
                s.go_bonus_received >= 0 && s.snake_eyes_received >= 0 &&
                s.parking_fixed_received >= 0 && s.parking_jackpot_received >= 0,
                "Negative player statistic");
        moves = add_counter(moves,s.completed_moves);
    }
    require(!r.bank_budget || circulating == *r.bank_budget,"Finite bank total does not balance");
    require(moves == g.completed_moves_,"Move statistics do not balance");
    std::uint64_t houses = 0, hotels = 0;
    std::set<std::uint64_t> serials;
    for (std::size_t i=0;i<g.properties_.size();++i) {
        const auto& space = g.board_.at_position(i);
        const auto& record = g.properties_[i];
        const auto& stats = g.square_stats_[i];
        require(record.has_value() == space.deed.has_value(),"Deed records do not match saved board");
        require(stats.player_arrivals.size() == count,"Wrong arrival statistics dimensions");
        std::uint64_t arrivals = 0;
        for (const auto n : stats.player_arrivals) arrivals = add_counter(arrivals,n);
        require(arrivals == stats.arrivals,"Arrival statistics do not balance");
        validate_ledger(stats.lifetime);
        PropertyLedger total{};
        std::uint64_t period_arrivals = 0, previous_end = 0;
        std::optional<PlayerId> current_owner;
        for (std::size_t j=0;j<stats.ownership_periods.size();++j) {
            const auto& period = stats.ownership_periods[j];
            require(known(period.owner) && period.acquired_at_move >= previous_end &&
                    period.acquired_at_move <= g.completed_moves_,"Invalid ownership period");
            if (period.ended_at_move) {
                require(*period.ended_at_move >= period.acquired_at_move &&
                        *period.ended_at_move <= g.completed_moves_,"Invalid ownership period end");
                previous_end = *period.ended_at_move;
            } else {
                require(j+1 == stats.ownership_periods.size(),"Multiple open ownership periods");
                current_owner = period.owner;
            }
            validate_ledger(period.ledger);
            for (const auto field : ledger_fields) total.*field = checked_add(total.*field,period.ledger.*field);
            period_arrivals = add_counter(period_arrivals,period.arrivals);
        }
        require(period_arrivals <= arrivals && total == stats.lifetime,"Ownership statistics do not balance");
        if (!record) {
            require(stats.ownership_periods.empty(),"Ownership period on non-deed");
            continue;
        }
        const auto& d = *record;
        require(d.owner == current_owner && (!d.owner || active(*d.owner)),"Invalid deed owner or open ledger");
        require(d.mortgage_interest_due >= 0 &&
                (d.mortgage_principal ? d.owner && *d.mortgage_principal == space.deed->mortgage_value &&
                    d.mortgage_interest_due <= *d.mortgage_principal : d.mortgage_interest_due == 0),"Invalid saved mortgage");
        if (d.mortgage_principal) (void)g.redemption_cost(space.id);
        const auto units = d.development_costs.size();
        require(units <= r.houses_before_hotel+1U &&
                (units == 0 || (d.owner && space.kind == SpaceKind::street)),"Invalid saved development");
        if (units == r.houses_before_hotel+1U) ++hotels; else houses += units;
        for (const auto& unit : d.development_costs)
            require(unit.cost >= 0 && unit.serial != 0 && unit.serial <= g.last_development_serial_ &&
                    serials.insert(unit.serial).second,"Invalid or duplicate development serial");
        if (units && r.require_complete_group) require(g.complete_group(*d.owner,space.id),"Incomplete developed group");
        if (units && r.require_even_building) {
            std::vector<std::size_t> levels;
            for (const auto member : g.owned_group(*d.owner,space.id)) levels.push_back(g.property(member).development_costs.size());
            require(g.even_levels(levels),"Uneven development");
        }
    }
    const auto inventory = [](std::uint32_t limit,std::optional<std::uint32_t> available,std::uint64_t used) {
        return limit == 0 ? !available : available && used+*available == limit;
    };
    require(inventory(r.house_limit,g.bank_.houses_available,houses) &&
            inventory(r.hotel_limit,g.bank_.hotels_available,hotels),"Building inventory does not balance");

    const auto& chance = g.chance_;
    const auto& chest = g.chest_;
    const auto card_definition = [&](JailReleaseCard card) -> const CardDefinition& {
        const auto& deck = card.deck == DeckKind::chance ? chance : chest;
        const auto it = std::find_if(deck.definitions.begin(),deck.definitions.end(),
                                     [&](const auto& c){return c.id == card.card_id;});
        require(it != deck.definitions.end(),"Unknown saved card ID");
        return *it;
    };
    for (const auto kind : {DeckKind::chance,DeckKind::community_chest}) {
        const auto& deck = g.deck(kind);
        const auto& setup = kind == DeckKind::chance ? r.chance_deck : r.community_chest_deck;
        require(deck.kind == kind && deck.edition == setup.edition && deck.shuffle == setup.shuffle &&
                (setup.edition == CardEdition::custom ? deck.definitions == setup.custom_cards : setup.custom_cards.empty()),
                "Deck settings do not match snapshot");
        std::set<std::uint64_t> owned;
        for (auto id : deck.order) {
            (void)card_definition({kind,id});
            require(owned.insert(id).second,"Duplicate available card");
        }
        for (const auto& p : g.players_) for (const auto& card : p.jail_cards) if (card.deck == kind) {
            require(card_definition(card).action == CardAction::release_card &&
                    owned.insert(card.card_id).second,"Duplicate or invalid held card");
        }
        if (g.pending_card_ && g.pending_card_->identity.deck == kind) {
            const auto card = g.pending_card_->identity;
            require(card_definition(card).action != CardAction::release_card &&
                    owned.insert(card.card_id).second,"Duplicate or invalid in-flight card");
        }
        require(owned.size() == deck.definitions.size(),"Missing card from saved deck");
    }
    for (const auto& card : g.returned_jail_cards_)
        require(card_definition(card).action == CardAction::release_card,"Invalid returned card history");
    if (g.last_card_draw_) {
        const auto& draw = *g.last_card_draw_;
        require((draw.status == CardDrawStatus::drawn) == draw.card.has_value() &&
                draw.bank_paid >= 0 && draw.bank_shortfall >= 0 &&
                draw.go_bonus.paid >= 0 && draw.go_bonus.shortfall >= 0,"Invalid last card draw");
        if (draw.card) require(*draw.card == card_definition({draw.deck,draw.card->id}),"Last draw mismatches snapshot");
    }
    require(g.card_chain_count_ <= 64U && g.consecutive_doubles_ <= 2U,"Invalid turn-chain counter");

    require(g.ai_trade_initiators_.size()<=count && unique(g.ai_trade_initiators_) &&
            (g.ai_trade_initiators_.empty() || g.last_trade_id_>0), "Invalid automated turn initiators");
    for(const auto actor:g.ai_trade_initiators_)
        require(known(actor), "Invalid automated turn initiator");
    if (g.ai_trade_window_) {
        const auto& w = *g.ai_trade_window_;
        require(known(w.actor) && w.completed_moves <= g.completed_moves_ &&
                g.last_trade_id_ > 0 && !w.approached.empty() && w.approached.size() < count &&
                w.approached.size() <= g.last_trade_id_ &&
                unique(w.approached) && (!w.debt_id || (*w.debt_id > 0 && *w.debt_id <= g.last_obligation_id_)),
                "Invalid automated trade window");
        for (const auto peer : w.approached)
            require(known(peer) && peer != w.actor, "Invalid automated trade peer");
    }
    std::set<std::tuple<PlayerId,PlayerId,bool,GroupId>> rebuffed_goals;
    require(g.ai_trade_rebuffs_.size()<=count*(count-1U)*2U*(BoardDefinition::space_count+1U),"Too many rejected AI trade records");
    for(const auto& rebuff:g.ai_trade_rebuffs_) {
        const auto& t=rebuff.terms;
        require(known(t.proposer) && known(t.recipient) && t.proposer!=t.recipient &&
                rebuff.actor_cash>=0 && rebuff.peer_cash>=0,
                "Invalid rejected AI trade record");
        for(const auto* bundle:{&t.offered,&t.requested}) {
            require(bundle->cash>=0 && unique(bundle->deeds),"Invalid historical trade assets");
            for(const auto id:bundle->deeds) check_deed(id);
            for(const auto& card:bundle->jail_cards) require(card.card_id>0,"Invalid historical trade card");
        }
        for(const auto& choice:t.mortgage_choices) check_deed(choice.space);
        const bool buying=!t.requested.deeds.empty() || !t.requested.jail_cards.empty();
        const auto& goals=(buying?t.requested:t.offered).deeds;
        require((goals.empty() && rebuff.goal==GroupId{}) ||
                std::any_of(goals.begin(),goals.end(),[&](SpaceId id) {
                    return g.board_.by_id(id).deed.value().group==rebuff.goal;
                }),"Invalid rejected trade objective group");
        require(rebuffed_goals.emplace(t.proposer,t.recipient,buying,rebuff.goal).second,
                "Duplicate rejected AI trade objective");
    }
    const auto& trade = g.pending_trade_;
    require((g.phase_ == P::awaiting_trade) == trade.has_value(),"Trade phase mismatch");
    const auto phase = trade ? trade->resume_phase : g.phase_;
    if (trade) {
        require(transaction_boundary(phase) || phase == P::awaiting_landing || phase == P::awaiting_auction ||
                phase == P::awaiting_debt || phase == P::awaiting_jail_fine,"Invalid trade resume phase");
        require(trade->id != 0 && trade->id == g.last_trade_id_ && trade->round >= 1U && trade->round <= 32U,
                "Invalid saved offer identity");
    }
    require(known_optional(g.current_player_) && known_optional(g.victory_.winner),"Invalid saved turn or winner");
    require((g.victory_.kind == VictoryKind::winner) == g.victory_.winner.has_value(),"Invalid victory record");
    if (g.victory_.winner) require(active(*g.victory_.winner),"Inactive winner");
    const auto survivors = std::count_if(g.players_.begin(),g.players_.end(),[](const auto& p){return p.active;});
    require(g.competitive_result_.has_value()==(g.victory_.kind!=VictoryKind::none),"Missing or premature competitive result");
    if(g.competitive_result_) {
        const auto& result=*g.competitive_result_;
        require(result.completed_moves<=g.completed_moves_ && result.elapsed_ms<=g.timer_.elapsed_ms &&
            result.audit_entries<=g.audit_history_.size() && result.seats.size()==count && result.squares.size()==g.square_stats_.size(),"Invalid competitive result dimensions");
        const auto& outcome=result.outcome;
        require(outcome.kind!=VictoryKind::none && known_optional(outcome.winner) &&
            (outcome.kind==VictoryKind::winner)==outcome.winner.has_value(),"Invalid competitive outcome");
        std::uint64_t final_moves=0;
        std::size_t final_survivors=0;
        for(std::size_t i=0;i<count;++i) {
            const auto& seat=result.seats[i];const auto& live=g.players_[i];
            require(seat.player==live.id && seat.name==live.setup.name && seat.human_profile_id==live.setup.human_profile_id &&
                seat.controller_type_changed==live.controller_type_changed && seat.cash>=0 && seat.net_worth>=seat.cash &&
                (seat.active||!live.active) && (seat.active||(seat.cash==0&&seat.net_worth==0)),
                "Invalid competitive seat");
            require(seat.personality.has_value()==(seat.controller!=ControllerKind::human),"Invalid competitive personality");
            if(seat.personality) validate_ai_personality(*seat.personality);
            if(seat.active) ++final_survivors;
            validate_activity(seat.activity);
            const auto& f=seat.finance;
            require(f.rent_paid>=0&&f.rent_received>=0&&f.taxes_paid>=0&&f.jail_fines_paid>=0&&
                f.card_payments>=0&&f.card_receipts>=0&&f.salary_received>=0&&f.bank_shortfall>=0&&
                f.go_bonus_received>=0&&f.snake_eyes_received>=0&&f.parking_fixed_received>=0&&f.parking_jackpot_received>=0,
                "Invalid competitive finance statistics");
            final_moves=add_counter(final_moves,f.completed_moves);
        }
        require(final_moves==result.completed_moves,"Competitive move count does not balance");
        for(const auto& square:result.squares) {
            require(square.player_arrivals.size()==count,"Invalid competitive square statistics");
            std::uint64_t arrivals=0;
            for(auto n:square.player_arrivals) arrivals=add_counter(arrivals,n);
            require(arrivals==square.arrivals,"Invalid competitive arrivals");
            validate_ledger(square.lifetime);
            for(const auto& period:square.ownership_periods) {
                require(known(period.owner)&&period.acquired_at_move<=result.completed_moves&&
                    (!period.ended_at_move||(*period.ended_at_move>=period.acquired_at_move&&*period.ended_at_move<=result.completed_moves)),
                    "Invalid competitive ownership period");
                validate_ledger(period.ledger);
            }
        }
        if(outcome.winner) require(result.seats[static_cast<std::size_t>(*outcome.winner)-1].active,"Competitive winner was inactive");
        if(outcome.reason==VictoryReason::last_survivor)
            require(outcome.shared_winners.empty() && ((outcome.kind==VictoryKind::winner&&final_survivors==1)||
                (outcome.kind==VictoryKind::draw&&final_survivors==0)),"Invalid last-survivor result");
        else {
            std::vector<PlayerId> leaders;Money best=-1;
            for(const auto& seat:result.seats) if(seat.active) {
                if(seat.net_worth>best) {leaders.clear();best=seat.net_worth;}
                if(seat.net_worth==best) leaders.push_back(seat.player);
            }
            require((leaders.empty()&&outcome.kind==VictoryKind::draw&&outcome.shared_winners.empty())||
                (leaders.size()==1&&outcome.kind==VictoryKind::winner&&outcome.winner==leaders.front()&&outcome.shared_winners.empty())||
                (leaders.size()>1&&outcome.kind==VictoryKind::shared&&outcome.shared_winners==leaders),"Invalid competitive ranking");
        }
        const bool same=outcome.kind==g.victory_.kind&&outcome.winner==g.victory_.winner&&
            outcome.reason==g.victory_.reason&&outcome.shared_winners==g.victory_.shared_winners;
        require(same||(outcome.reason==VictoryReason::last_survivor&&outcome.kind==VictoryKind::winner&&
            survivors==0&&g.victory_.kind==VictoryKind::draw&&phase==P::finished),"Competitive result changed");
    }
    const auto deed_count = std::count_if(g.board_.spaces().begin(),g.board_.spaces().end(),
        [](const auto& s){return s.deed.has_value();});
    require(r.starting_deeds_per_player <= static_cast<std::size_t>(deed_count)/count,"Invalid starting deed count");
    require(g.timer_.elapsed_ms <= r.time_limit_ms &&
            (!g.timer_.paused || (r.victory_mode == VictoryMode::timed && phase != P::finished && phase != P::awaiting_start_order)) &&
            (phase != P::awaiting_start_order || g.timer_.elapsed_ms == 0),"Invalid game timer");
    const bool first = r.victory_mode == VictoryMode::first_bankruptcy &&
        survivors < static_cast<std::ptrdiff_t>(count);
    const bool expired = r.victory_mode == VictoryMode::timed && g.timer_.elapsed_ms == r.time_limit_ms;
    const bool ranked = g.victory_.reason != VictoryReason::last_survivor;
    if (ranked) {
        require(phase == P::finished && (first || expired) &&
                g.victory_.reason == (first ? VictoryReason::first_bankruptcy : VictoryReason::time_limit),
                "Invalid ranked victory reason");
        std::vector<PlayerId> leaders;
        for (const auto& entry : g.wealth_ranking()) if (entry.rank == 1U) leaders.push_back(entry.player);
        if (leaders.empty()) require(g.victory_.kind == VictoryKind::draw && g.victory_.shared_winners.empty(),"Invalid ranked draw");
        else if (leaders.size()==1U) require(g.victory_.kind == VictoryKind::winner &&
                g.victory_.winner == leaders.front() && g.victory_.shared_winners.empty(),"Incorrect ranked winner");
        else require(g.victory_.kind == VictoryKind::shared && g.victory_.shared_winners == leaders,"Incorrect shared victory");
    } else {
        require(g.victory_.shared_winners.empty() && g.victory_.kind != VictoryKind::shared,"Invalid ordinary victory");
        if (survivors > 1) require(g.victory_.kind == VictoryKind::none && phase != P::finished,"Premature saved victory");
        if (phase == P::finished)
            require(!first && !expired &&
                    ((survivors == 0 && g.victory_.kind == VictoryKind::draw) ||
                     (survivors == 1 && g.victory_.kind == VictoryKind::winner && !r.continue_with_sole_survivor)),
                    "Invalid finished game");
    }
    require((!first && !expired) || !transaction_boundary(g.phase_),"Alternative victory not resolved at safe boundary");
    if (phase == P::awaiting_start_order) {
        validate_starting_distribution(g.board_,r,count);
        for (const auto& player : g.players_) {
            std::uint32_t owned=0;
            auto expected=effective_starting_cash(r);
            for (const auto& square : g.board_.spaces()) {
                if (!square.deed || g.property(square.id).owner != player.id) continue;
                ++owned;
                if (r.starting_deeds_paid) expected=checked_subtract(expected,square.deed->price);
            }
            // Replay explicitly audited initial cash overrides, including saves during order selection.
            for(const auto& entry:g.audit_history_) {
                if(entry.kind!=AuditKind::advanced_edit || entry.field!="cash" || entry.affected_player!=player.id ||
                    entry.turn_player || entry.completed_moves!=0) continue;
                const auto before=parse_unsigned(entry.before),after=parse_unsigned(entry.after);
                require(before && after && *before==static_cast<std::uint64_t>(expected) &&
                    *after<=static_cast<std::uint64_t>(std::numeric_limits<Money>::max()),"Invalid initial cash audit");
                expected=static_cast<Money>(*after);
            }
            require(owned==r.starting_deeds_per_player && expected==player.cash,"Invalid initial deed allocation");
        }
    }
    if (phase == P::awaiting_start_order)
        require(survivors == static_cast<std::ptrdiff_t>(count) && g.victory_.kind == VictoryKind::none,
                "Eliminated player before starting order");
    if (phase == P::awaiting_start_order || phase == P::finished) require(!g.current_player_,"Unexpected current player");
    else require(g.current_player_ && (active(*g.current_player_) || g.bankruptcy_ || g.pending_card_),"Missing live turn player");
    if (phase == P::awaiting_start_order) {
        require(g.completed_moves_ == 0 && g.order_candidates_.size() >= 2 &&
                g.order_rolls_.size() < g.order_candidates_.size() && unique(g.order_candidates_),"Invalid starting-order context");
    } else require(g.order_candidates_.size() == 1 && g.order_rolls_.empty(),"Invalid completed order");
    for (auto id : g.order_candidates_) require(known(id),"Unknown order candidate");
    for (std::size_t i=0;i<g.order_rolls_.size();++i) {
        require(g.order_rolls_[i].player == g.order_candidates_[i],"Order roll sequence mismatch");
        check_dice(g.order_rolls_[i].dice);
    }
    if (g.speed_roll_) {
        const auto& s = *g.speed_roll_;
        require(r.speed_die_enabled && known(s.player) && g.current_player_ == s.player &&
                g.player(s.player).completed_circuits > 0 && !g.player(s.player).jailed &&
                s.face >= SpeedFace::one && s.face <= SpeedFace::express,
                "Invalid speed roll context");
        check_dice(s.dice);
        const bool triple = s.face <= SpeedFace::three && s.dice.doubles() &&
                            s.dice.first == static_cast<std::uint32_t>(s.face);
        require(s.extra_roll == (s.dice.doubles() && !triple) &&
                (!s.express_pending || s.face == SpeedFace::express), "Invalid speed roll flags");
        require(phase == P::awaiting_speed_choice || phase == P::awaiting_landing ||
                phase == P::awaiting_card_choice || phase == P::awaiting_debt ||
                phase == P::awaiting_rent_challenge || phase == P::awaiting_auction || phase == P::awaiting_bankruptcy_mortgages,
                "Unexpected speed roll phase");
        require(active(s.player) || g.bankruptcy_ || g.pending_card_, "Inactive speed roll player");
        if (phase == P::awaiting_speed_choice)
            require(active(s.player) && (s.face == SpeedFace::bus || triple), "Invalid speed choice");
        if (g.pending_landing_) require(g.pending_landing_->dice == s.dice &&
            g.pending_landing_->extra_roll == s.extra_roll, "Speed landing mismatch");
    } else require(phase != P::awaiting_speed_choice, "Missing speed choice context");
    if (g.pending_landing_) {
        const auto& l = *g.pending_landing_;
        require(g.current_player_ == l.player && g.player(l.player).location == l.space &&
                l.card_rent_multiplier <= 100U,"Invalid pending landing");
        (void)g.board_.by_id(l.space); check_dice(l.dice);
    }
    if (phase == P::awaiting_landing || phase == P::awaiting_card_choice || phase == P::awaiting_rent_challenge ||
        (phase == P::awaiting_auction && !g.bankruptcy_)) require(g.pending_landing_.has_value(),"Missing landing");
    if (transaction_boundary(phase) || phase == P::awaiting_start_order || phase == P::finished ||
        phase == P::awaiting_building_auction || phase == P::awaiting_stalemate_confirmation ||
        phase == P::awaiting_jail_fine || phase == P::awaiting_speed_choice) require(!g.pending_landing_,"Unexpected landing");
    require((phase == P::awaiting_jail_fine) == g.pending_jail_fine_.has_value(),"Jail-fine phase mismatch");
    require((phase == P::awaiting_debt || phase == P::awaiting_jail_fine) == g.pending_debt_.has_value(),"Debt phase mismatch");
    const auto obligation = [&](const CashObligation& d) {
        require(d.id != 0 && d.id <= g.last_obligation_id_ && known(d.payer) &&
                known_optional(d.recipient) && d.recipient != d.payer && d.amount >= 0,"Invalid saved obligation");
        require((d.cause == PaymentCause::rent) == d.rent_origin.has_value(),"Invalid rent origin");
        if (d.rent_origin) {
            const auto& o = *d.rent_origin;
            check_deed(o.space);
            const auto& periods = g.square_statistics(o.space).ownership_periods;
            require(o.period < periods.size() && periods[o.period].owner == d.recipient,"Invalid rental ownership period");
        }
        if (d.cause != PaymentCause::rent && d.cause != PaymentCause::card)
            require(!d.recipient,"Unexpected non-bank creditor");
    };
    require((phase==P::awaiting_rent_challenge)==g.pending_rent_challenge_.has_value(),
        "Rent challenge phase mismatch");
    if (g.pending_rent_challenge_) {
        const auto& c=*g.pending_rent_challenge_;
        const auto& d=c.obligation;
        obligation(d);
        require(r.cheating_enabled && c.elapsed_ms<rent_challenge_deadline_ms && d.id==g.last_obligation_id_ &&
            d.cause==PaymentCause::rent && d.amount>0 && active(d.payer) && d.recipient && active(*d.recipient) &&
            g.player(d.payer).setup.controller!=ControllerKind::human &&
            g.player(*d.recipient).setup.controller==ControllerKind::human && g.current_player_==d.payer &&
            g.pending_landing_ && g.pending_landing_->space==d.rent_origin->space &&
            g.property(d.rent_origin->space).owner==d.recipient &&
            !g.property(d.rent_origin->space).mortgage_principal &&
            (r.jailed_receive_rent || !g.player(*d.recipient).jailed) &&
            (!g.last_debt_settlement_ || g.last_debt_settlement_->obligation.id<d.id),
            "Invalid pending rent challenge");
    }
    if(g.pending_rent_decision_) {
        const auto& c=*g.pending_rent_decision_;
        const auto& d=c.obligation;
        obligation(d);
        require(phase==P::awaiting_landing && !g.pending_rent_challenge_ &&
            g.can_attempt_rent_cheat(d.payer) && c.elapsed_ms<rent_decision_deadline_ms &&
            d.id==g.last_obligation_id_ && d.cause==PaymentCause::rent && d.amount>0 &&
            d.recipient && g.player(*d.recipient).setup.controller!=ControllerKind::human &&
            g.pending_landing_ && d.rent_origin && g.pending_landing_->space==d.rent_origin->space &&
            g.property(d.rent_origin->space).owner==d.recipient &&
            (!g.last_debt_settlement_ || g.last_debt_settlement_->obligation.id<d.id),
            "Invalid pending human rent decision");
    }
    if (g.last_debt_settlement_) {
        const auto& settlement = *g.last_debt_settlement_;
        obligation(settlement.obligation);
        require(settlement.paid >= 0 && settlement.written_off >= 0 &&
                checked_add(settlement.paid,settlement.written_off) == settlement.obligation.amount,"Invalid settlement");
    }
    if (g.pending_debt_) {
        const auto& d = *g.pending_debt_;
        obligation(d);
        require(d.id == g.last_obligation_id_ && active(d.payer) &&
                (!d.recipient || active(*d.recipient)) && d.amount > 0 &&
                (!g.last_debt_settlement_ || g.last_debt_settlement_->obligation.id < d.id),"Already settled or invalid debt");
        if (d.cause == PaymentCause::jail_fine) {
            require(g.pending_jail_fine_ && g.pending_jail_fine_->player == d.payer &&
                    g.current_player_ == d.payer && g.player(d.payer).jailed &&
                    g.player(d.payer).failed_jail_rolls == r.jail_attempt_limit &&
                    g.pending_jail_fine_->amount == d.amount && d.amount == r.jail_fine,"Invalid compulsory jail fine");
            check_dice(g.pending_jail_fine_->movement_roll);
        } else if (d.cause == PaymentCause::card) require(g.pending_card_.has_value(),"Missing card debt context");
        else if (d.cause == PaymentCause::mortgage_transfer)
            require(g.bankruptcy_ && g.bankruptcy_->mortgage_recipient == d.payer,"Missing inheritance debt context");
        else require(g.pending_landing_ && g.pending_landing_->player == d.payer,"Missing landing debt context");
        require((d.cause == PaymentCause::jail_fine) == (phase == P::awaiting_jail_fine),"Wrong jail-fine phase");
    }
    if (g.pending_card_) {
        const auto& p = *g.pending_card_;
        require(g.current_player_ == p.drawer && g.pending_landing_ && g.card_chain_count_ > 0 &&
                (phase == P::awaiting_card_choice || phase == P::awaiting_debt || g.bankruptcy_),"Invalid in-flight card");
        if (phase == P::awaiting_card_choice)
            require(card_definition(p.identity).action == CardAction::pay_or_chance && p.remaining.empty(),"Invalid card choice");
        for (const auto& payment : p.remaining)
            require(known(payment.payer) && known_optional(payment.recipient) &&
                    payment.recipient != payment.payer && payment.amount >= 0,"Invalid queued card payment");
    } else require(phase != P::awaiting_card_choice,"Missing card choice context");

    require((phase == P::awaiting_auction) == g.auction_.has_value(),"Property auction phase mismatch");
    if (g.auction_) {
        const auto& a = *g.auction_;
        check_deed(a.space);
        require(!g.property(a.space).owner && unique(a.remaining) && contains(a.remaining,a.next_bidder) &&
                (!a.leader || contains(a.remaining,*a.leader)) && a.leader != a.next_bidder &&
                (a.leader ? a.high_bid >= r.auction_opening : a.high_bid == 0),"Invalid property auction");
        require(g.bankruptcy_ ? r.bankruptcy_auctions_enabled : r.auctions_enabled,"Auction disabled by rules");
        for (auto id : a.remaining)
            require(active(id) && g.acquisition_eligible(id) &&
                    (!g.player(id).jailed || r.jailed_can_auction),"Ineligible auction participant");
        if (!g.bankruptcy_) require(g.pending_landing_->space == a.space,"Auction does not match landing");
        if (a.leader) (void)g.plan_acquisition(*a.leader,a.space,a.high_bid);
    }
    require((phase == P::awaiting_building_auction) == g.building_auction_.has_value(),"Building auction phase mismatch");
    require(g.building_auction_ || g.building_auction_resume_ == P::awaiting_roll,
            "Orphan building auction resume phase");
    const auto window = g.building_auction_ ? g.building_auction_resume_ : phase;
    if (window == P::awaiting_turn_end || window == P::between_turns) {
        require(g.transaction_windows_enabled_ && g.completed_moves_ > 0 &&
                g.consecutive_doubles_ == 0, "Invalid transaction window");
        require(window == P::awaiting_turn_end ?
                (r.trade_timing != TransactionTiming::before_roll || r.construction_timing != TransactionTiming::before_roll) :
                (r.trade_timing == TransactionTiming::between_and_own_turn || r.construction_timing == TransactionTiming::between_and_own_turn),
                "Transaction window disabled by rules");
    }
    if (g.building_auction_) {
        require(transaction_boundary(g.building_auction_resume_), "Invalid building auction resume phase");
        require(g.building_auction_resume_ == P::awaiting_roll ||
                (g.building_auction_resume_ == P::awaiting_turn_end && r.construction_timing != TransactionTiming::before_roll) ||
                (g.building_auction_resume_ == P::between_turns && r.construction_timing == TransactionTiming::between_and_own_turn),
                "Building auction timing not allowed");
        const auto& a = *g.building_auction_;
        require(r.auctions_enabled,"Building auction disabled by rules");
        std::set<PlayerId> bidders;
        for (const auto& d : a.remaining) {
            check_deed(d.space);
            require(active(d.player) && (!g.player(d.player).jailed || r.jailed_can_build_sell) &&
                    g.board_.by_id(d.space).kind == SpaceKind::street && g.property(d.space).owner == d.player &&
                    bidders.insert(d.player).second,"Invalid building auction participant");
        }
        require(bidders.contains(a.next_bidder) &&
                (a.leader ? contains(a.remaining,*a.leader) && a.leader->player != a.next_bidder &&
                            a.high_bid >= r.auction_opening : a.high_bid == 0),"Invalid building auction");
        if (a.leader) (void)g.plan_build(a.leader->player,a.leader->space,a.high_bid);
    }
    if (g.bankruptcy_) {
        const auto& b = *g.bankruptcy_;
        require(phase == P::awaiting_auction || phase == P::awaiting_bankruptcy_mortgages ||
                (phase == P::awaiting_debt && g.pending_debt_->cause == PaymentCause::mortgage_transfer),
                "Unexpected bankruptcy context");
        require(unique(b.auction_queue) && unique(b.inherited_mortgages) && unique(b.redeem_after_payment) &&
                known_optional(b.mortgage_recipient),"Invalid bankruptcy queue");
        for (auto id : b.auction_queue) {
            check_deed(id);
            require(!g.property(id).owner && (!g.auction_ || g.auction_->space != id),"Invalid queued bankruptcy deed");
        }
        if (b.mortgage_recipient) require(active(*b.mortgage_recipient) && !b.inherited_mortgages.empty(),"Invalid mortgage heir");
        else require(b.inherited_mortgages.empty(),"Missing mortgage heir");
        for (auto id : b.inherited_mortgages)
            require(g.property(id).owner == b.mortgage_recipient && g.property(id).mortgage_principal.has_value(),"Invalid inherited mortgage");
        for (auto id : b.redeem_after_payment) require(contains(b.inherited_mortgages,id),"Invalid mortgage redemption list");
        if (phase == P::awaiting_bankruptcy_mortgages) require(b.mortgage_recipient && b.redeem_after_payment.empty(),"Invalid mortgage decision");
        if (b.advanced_elimination) require(r.advanced_controls_enabled && phase == P::awaiting_auction &&
                !b.voluntary_resignation,"Invalid advanced elimination context");
        if (b.voluntary_resignation) require(phase == P::awaiting_auction && g.current_player_ &&
                !active(*g.current_player_) && !g.pending_landing_ && !g.pending_card_ &&
                !g.pending_debt_ && !b.mortgage_recipient,"Invalid resignation context");
    } else require(phase != P::awaiting_bankruptcy_mortgages,"Missing bankruptcy context");
    if (g.last_bankruptcy_) {
        const auto& b = *g.last_bankruptcy_;
        obligation(b.debt);
        require(b.liquidation.player == b.debt.payer && b.cash_to_creditor >= 0 && b.written_off >= 0 &&
                checked_add(b.cash_to_creditor,b.written_off) == b.debt.amount &&
                b.redistribution_refund_due >= b.redistribution_refund_paid && b.redistribution_refund_paid >= 0,
                "Invalid bankruptcy history");
        for (auto id : b.deeds) check_deed(id);
        for (const auto& c : b.jail_cards) require(card_definition(c).action == CardAction::release_card,"Invalid historical jail card");
        const auto changes = [&](const std::vector<DevelopmentChange>& list) {
            for (const auto& change : list) {
                check_deed(change.space);
                for (const auto* units : {&change.before,&change.after}) {
                    require(units->size() <= r.houses_before_hotel+1U,"Invalid historical development level");
                    for (const auto& u : *units)
                        require(u.cost >= 0 && u.serial > 0 && u.serial <= g.last_development_serial_,"Invalid historical development unit");
                }
            }
        };
        changes(b.liquidation.changes); changes(b.redistribution);
        require(b.liquidation.charge >= 0 && b.liquidation.refund_due >= b.liquidation.refund_paid &&
                b.liquidation.refund_paid >= 0,"Invalid historical liquidation");
    }

    std::optional<AuditEntry> open_cheat;
    std::vector<std::uint64_t> cheat_counts(count,0);
    std::uint64_t last_cheat_id=0;
    for (std::size_t i=0;i<g.audit_history_.size();++i) {
        const auto& a = g.audit_history_[i];
        require(a.sequence == i+1 && a.completed_moves <= g.completed_moves_ &&
                (i == 0 || a.completed_moves >= g.audit_history_[i-1].completed_moves) &&
                known_optional(a.turn_player) && known_optional(a.affected_player) && !a.field.empty() &&
                (r.advanced_controls_enabled || a.kind == AuditKind::automatic_intervention ||
                 a.kind == AuditKind::rule_change || a.kind == AuditKind::cheating || a.kind == AuditKind::controller_substitution),"Invalid embedded audit history");
        if (a.kind==AuditKind::cheating) {
            require(r.cheating_enabled && a.affected_player && a.turn_player==a.affected_player,
                "Invalid cheating audit actor");
            if (a.field=="rent_cheat.attempt") {
                require(!open_cheat,"Overlapping cheating audit attempts");
                const auto id=parse_unsigned(a.before), remaining=parse_unsigned(a.after);
                require(id && *id>last_cheat_id && *id<=g.last_obligation_id_ && remaining,
                    "Invalid cheating attempt audit values");
                last_cheat_id=*id;
                auto& attempts=cheat_counts[static_cast<std::size_t>(*a.affected_player)-1U];
                require(attempts<r.max_cheat_attempts,"Cheating audit exceeds attempt budget");
                ++attempts;
                require(*remaining<=r.max_cheat_attempts-attempts,"Invalid audited remaining attempts");
                open_cheat=a;
            } else {
                require(a.field=="rent_cheat.outcome" && open_cheat &&
                    open_cheat->affected_player==a.affected_player && open_cheat->completed_moves==a.completed_moves &&
                    open_cheat->before==a.before && (a.after=="caught" || a.after=="evaded"),
                    "Cheating audit outcome without matching attempt");
                open_cheat.reset();
            }
        }
        if (a.kind == AuditKind::luck_intervention) {
            require(r.advanced_controls_enabled && a.turn_player && a.turn_player == a.affected_player &&
                    (a.field == "luck.movement" || a.field == "luck.jail" || a.field == "luck.utility") &&
                    valid_luck_audit(a), "Invalid luck audit entry");
        }
        if (a.kind == AuditKind::rule_change) {
            const auto catalog = rule_catalog();
            const auto field = std::find_if(catalog.begin(),catalog.end(),[&](const auto& d){return d.key == a.field;});
            require(field != catalog.end() && field->policy != RuleChangePolicy::setup_only &&
                    (field->policy != RuleChangePolicy::advanced_only || r.advanced_controls_enabled) &&
                    !a.affected_player && a.turn_player && a.before != a.after, "Invalid rule-change audit entry");
        }
    }
    require(open_cheat.has_value()==g.pending_rent_challenge_.has_value(),"Unmatched cheating audit");
    if (open_cheat) require(open_cheat->affected_player==g.pending_rent_challenge_->obligation.payer &&
        open_cheat->before==std::to_string(g.pending_rent_challenge_->obligation.id) &&
        open_cheat->after==std::to_string(g.player(*open_cheat->affected_player).advanced.cheats_left),
        "Pending challenge audit mismatch");
    if (r.cheating_enabled) for (std::size_t i=0;i<count;++i)
        require(g.players_[i].advanced.cheats_left<=r.max_cheat_attempts-cheat_counts[i],
            "Remaining attempts conflict with audit history");
    std::uint64_t last_event = 0;
    for (const auto& event : g.diagnostic_events_) {
        require(event.completed_moves >= last_event && event.completed_moves <= g.completed_moves_,"Invalid diagnostic history");
        last_event = event.completed_moves;
    }
    const auto& s = g.stalemate_counters_;
    require(s.first_moves < (s.first_initial_check_done ? 75U : 150U) && s.second_moves < 10000U &&
            (r.first_stalemate_enabled || (s.first_moves == 0 && !s.first_initial_check_done)) &&
            (r.second_stalemate_enabled || (s.second_moves == 0 && !s.second_due)),"Invalid intervention counters");
    require((phase == P::awaiting_stalemate_confirmation) == g.pending_stalemate_.has_value(),"Intervention phase mismatch");
    if (g.pending_stalemate_) {
        const auto& n = *g.pending_stalemate_;
        require(n.id != 0 && n.id == g.last_stalemate_id_ && n.warning_seconds == 10U &&
                (n.manual ? r.advanced_controls_enabled && n.kind == StalemateKind::property_and_cash :
                 n.kind == StalemateKind::property_and_cash ? r.first_stalemate_enabled : r.second_stalemate_enabled),
                "Invalid pending intervention");
    }
    require(!s.second_due || (g.pending_stalemate_ && g.pending_stalemate_->kind == StalemateKind::property_and_cash),
            "Invalid queued second intervention");
    // Recompute any pending offer against the exact restored state. It must
    // not be accepted with stale fees, ownership, cost basis or cash.
    if (trade) require(g.preview_trade(trade->preview.terms) == trade->preview,"Saved trade preview no longer valid");
}
} // namespace property_game
