#pragma once
#include "property_game/application.hpp"
#include "property_game/history.hpp"
#include "save_browser.hpp"
#include <iomanip>
#include <sstream>

namespace retro {
inline std::string money_label(const std::string& currency,property_game::Money amount) {
    return currency+std::to_string(amount);
}
inline std::vector<std::string> finance_statistics(const property_game::PlayerFinanceStatistics& f,
                                                   const std::string& currency) {
    const auto line=[&](std::string label,property_game::Money amount){return label+": "+money_label(currency,amount);};
    return {line("Rent paid",f.rent_paid),line("Rent received",f.rent_received),
        line("Taxes paid",f.taxes_paid),line("Jail fines paid",f.jail_fines_paid),
        line("Card payments",f.card_payments),line("Card receipts",f.card_receipts),
        line("GO salary",f.salary_received),line("GO landing bonuses",f.go_bonus_received),
        line("Snake eyes rewards",f.snake_eyes_received),line("Free Parking payouts",f.parking_fixed_received),
        line("Free Parking jackpot",f.parking_jackpot_received),line("Unpaid bank rewards",f.bank_shortfall)};
}
inline void append_activity(std::vector<std::string>& lines,const property_game::PlayerActivityStatistics& a) {
    lines.push_back("");
    lines.push_back("Activity"+std::string(a.complete?"":" (since legacy restore)"));
    const auto add=[&](std::string name,std::uint64_t value){lines.push_back(name+": "+std::to_string(value));};
    add("Completed turns",a.turns);add("Doubles rolled",a.doubles);
    add("Sent to jail",a.jail_entries);add("Jail roll attempts",a.jail_rolls);
    add("Auction bids",a.auction_bids);add("Auctions won",a.auctions_won);add("Completed trades",a.trades);
    lines.push_back("");lines.push_back("Movement dice totals");
    for(std::size_t i=0;i<a.dice_totals.size();++i)
        if(i<11||a.dice_totals[i]) add(std::to_string(i+2),a.dice_totals[i]);
}
inline std::vector<std::string> current_statistics(const property_game::GameState& game,property_game::PlayerId id,
                                                   std::optional<property_game::app::GoCredit> pending={}) {
    using namespace property_game;
    const auto& player=game.player(id);
    auto f=game.player_statistics(id);
    const auto deferred=pending&&pending->player==id?pending->amount:0;
    if(pending&&pending->player==id) {
        f.salary_received-=pending->salary;
        f.go_bonus_received-=pending->bonus;
    }
    const auto& currency=game.board().currency();
    std::vector<std::string> lines{player.setup.name+(player.active?"":" (bankrupt/out)"),"Cash: "+money_label(currency,player.cash-deferred)};
    const auto net=app::visible_net_worth(game,id);
    lines.push_back(net?"Net worth: "+money_label(currency,*net-deferred):"Net worth: unavailable");
    std::uint64_t deeds=0,houses=0,hotels=0,mortgages=0;
    for(const auto& space:game.board().spaces()) if(space.deed) {
        const auto& property=game.property(space.id);
        if(property.owner!=id) continue;
        ++deeds;if(property.mortgage_principal) ++mortgages;
        const auto units=property.development_costs.size();
        if(units==game.rules().houses_before_hotel+1U) ++hotels;else houses+=units;
    }
    lines.push_back("Deeds: "+std::to_string(deeds)+" / mortgaged: "+std::to_string(mortgages));
    lines.push_back("Houses: "+std::to_string(houses)+" / hotels: "+std::to_string(hotels));
    lines.push_back("Moves: "+std::to_string(f.completed_moves));
    lines.push_back("Completed circuits: "+std::to_string(player.completed_circuits));
    lines.push_back("");lines.push_back("Finances");
    const auto financial=finance_statistics(f,currency);lines.insert(lines.end(),financial.begin(),financial.end());
    const auto ledger_total=[&](Money PropertyLedger::*field) {
        try {
            Money amount=0;
            for(const auto& space:game.board().spaces())
                for(const auto& period:game.square_statistics(space.id).ownership_periods)
                    if(period.owner==id) amount=checked_add(amount,period.ledger.*field);
            return money_label(currency,amount);
        } catch(const std::overflow_error&) {return std::string("Above display range");}
    };
    lines.push_back("Construction spending: "+ledger_total(&PropertyLedger::construction_cost));
    lines.push_back("Building sale receipts: "+ledger_total(&PropertyLedger::building_resale));
    lines.push_back("Deed acquisition spending: "+ledger_total(&PropertyLedger::acquisition_cash));
    append_activity(lines,player.activity);
    lines.push_back("");lines.push_back("Board visits (all arrivals)");
    for(const auto& space:game.board().spaces()) lines.push_back(space.name+": "+
        std::to_string(game.square_statistics(space.id).player_arrivals.at(static_cast<std::size_t>(id)-1U)));
    return lines;
}
inline std::vector<std::string> result_summary(const property_game::HistoricalGame& game,bool full=false) {
    using namespace property_game;
    std::vector<std::string> lines{
        "Competitive moves: "+std::to_string(game.moves),
        "Duration: "+(game.elapsed_ms?elapsed_label(*game.elapsed_ms):std::string("Unavailable")),
        std::string(history_category_name(game.category)), ""};
    std::vector<const HistorySeat*> standings;
    for(const auto& s:game.seats) standings.push_back(&s);
    std::stable_sort(standings.begin(),standings.end(),[&](const auto* a,const auto* b) {
        const auto aw=winner(game.outcome,a->result.player),bw=winner(game.outcome,b->result.player);
        if(aw!=bw) return aw;
        if(a->result.active!=b->result.active) return a->result.active;
        return a->result.net_worth>b->result.net_worth;
    });
    if(game.recorded_at) lines.insert(lines.begin(),"Recorded: "+save_date(*game.recorded_at));
    if(game.outcome.kind==VictoryKind::draw) lines.push_back("Draw - no winner");
    for(const auto* s:standings) {
        const auto& seat=s->result;
        lines.push_back(seat.name+(winner(game.outcome,seat.player)?" - WINNER":seat.active?"":" - OUT"));
        lines.push_back("Cash: "+money_label(game.currency,seat.cash)+" / Net: "+money_label(game.currency,seat.net_worth));
        lines.push_back("Rent received: "+money_label(game.currency,seat.finance.rent_received)+
            " / paid: "+money_label(game.currency,seat.finance.rent_paid));
        if(!s->exemption.empty()) lines.push_back("Aggregate: "+s->exemption);
        lines.push_back("");
    }
    if(full) for(const auto& seat:game.seats) {
        lines.push_back(seat.result.name+" - detailed statistics");
        lines.push_back("Moves: "+std::to_string(seat.result.finance.completed_moves));
        const auto financial=finance_statistics(seat.result.finance,game.currency);
        lines.insert(lines.end(),financial.begin(),financial.end());
        append_activity(lines,seat.result.activity);
        lines.push_back("");
    }
    return lines;
}
inline std::string average_label(long double total,std::uint64_t count) {
    std::ostringstream out;out<<std::fixed<<std::setprecision(1)<<(count?total/static_cast<long double>(count):0.0L);
    return out.str();
}
inline std::vector<std::string> aggregate_details(const property_game::HistoricalAggregate& row,
                                                  const std::string& currency) {
    return {row.label,"Games: "+std::to_string(row.games),"Wins: "+std::to_string(row.wins),
        "Shared wins: "+std::to_string(row.shared_wins),"Draws: "+std::to_string(row.draws),
        "Win rate: "+average_label(100.0L*static_cast<long double>(row.wins)+100.0L*static_cast<long double>(row.shared_wins),row.games)+"%",
        "Average final net: "+currency+average_label(row.net_worth,row.games),
        "Average rent paid: "+currency+average_label(row.rent_paid,row.games),
        "Average rent received: "+currency+average_label(row.rent_received,row.games),
        "Average moves: "+average_label(row.moves,row.games),"","Results depend on opponents and rules."};
}
} // namespace retro
