#pragma once

#include "property_game/session_save.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <string_view>

namespace property_game {

enum class HistoryCategory { human_game, ai_only, intervened_human, intervened_ai, legacy };
inline std::string_view history_category_name(HistoryCategory category) {
    switch(category) {
    case HistoryCategory::human_game:return "Human games";
    case HistoryCategory::ai_only:return "AI-only games";
    case HistoryCategory::intervened_human:return "Human games - intervened";
    case HistoryCategory::intervened_ai:return "AI-only - intervened";
    case HistoryCategory::legacy:return "Legacy / inexact";
    }
    return "";
}
inline bool policy_edit(std::string_view field) {
    constexpr std::array<std::string_view,14> fields{
        "controller","ai_difficulty","never_sell","sell_willingness","luck","luck_direction",
        "luck_probability","luck_activations_remaining","luck_candidates","observant",
        "cheat_probability","cheats_left","stupid","unmortgage"};
    return std::find(fields.begin(),fields.end(),field)!=fields.end();
}
inline bool actual_intervention(const AuditEntry& entry) {
    if(entry.kind==AuditKind::manual_intervention||entry.kind==AuditKind::automatic_intervention||
       entry.kind==AuditKind::luck_intervention) return true;
    // Presentation and diagnostics are not changes to competitive gameplay.
    return entry.kind==AuditKind::advanced_edit&&entry.field!="colour"&&
        entry.field!="diagnostic_log"&&entry.field!="keep_going";
}
inline bool winner(const VictoryState& result,PlayerId seat) {
    return result.winner==seat||
        std::find(result.shared_winners.begin(),result.shared_winners.end(),seat)!=result.shared_winners.end();
}
struct HistorySeat {
    CompetitiveSeatResult result;
    std::string aggregate_key; // empty = ineligible, guest, or nonstandard
    std::string aggregate_label;
    std::string exemption;
};
struct HistoricalGame {
    std::uint64_t seed{},moves{};
    std::string board,currency;
    std::optional<std::uint64_t> elapsed_ms;
    VictoryState outcome;
    HistoryCategory category{};
    std::vector<HistorySeat> seats;
    std::optional<std::filesystem::file_time_type> recorded_at{};
};
inline HistoricalGame historical_game(const SavedSession& session) {
    const auto& game=session.game;
    if(!game.competitive_result()) throw SaveError("No competitive result");
    const auto& result=*game.competitive_result();
    HistoricalGame out{game.initial_seed(),result.completed_moves,game.board().profile_id(),game.board().currency(),
        session.presentation.competitive_elapsed_ms,result.outcome,HistoryCategory::human_game,{}};
    if(!out.elapsed_ms&&result.elapsed_ms) out.elapsed_ms=result.elapsed_ms;
    bool human=false,intervened=false;
    for(const auto& seat:result.seats) human=human||seat.controller==ControllerKind::human||seat.human_profile_id!=0;
    const auto& audit=game.audit_history();
    for(std::size_t i=0;i<result.audit_entries;++i) {
        const auto& entry=audit.at(i);
        intervened=intervened||actual_intervention(entry);
        if(entry.field=="controller"&&(entry.before=="human"||entry.after=="human")) human=true;
    }
    out.category=!result.exact?HistoryCategory::legacy:human?
        (intervened?HistoryCategory::intervened_human:HistoryCategory::human_game):
        (intervened?HistoryCategory::intervened_ai:HistoryCategory::ai_only);
    for(const auto& seat:result.seats) {
        HistorySeat row{seat,{},{},{}};
        bool customized=seat.custom_ai;
        for(std::size_t i=0;i<result.audit_entries;++i) {
            const auto& entry=audit.at(i);
            if(entry.affected_player==seat.player&&entry.kind==AuditKind::advanced_edit&&policy_edit(entry.field))
                customized=true;
        }
        if(!result.exact) row.exemption="Inexact legacy result";
        else if(seat.controller_type_changed) row.exemption="Controller changed";
        else if(seat.controller==ControllerKind::human) {
            if(seat.human_profile_id) {
                row.aggregate_key="human:"+std::to_string(seat.human_profile_id);
                row.aggregate_label=seat.name;
            } else row.exemption="Guest";
        } else if(customized) row.exemption="Customized AI";
        else if(seat.controller==ControllerKind::random_ai&&seat.personality) {
            const auto level=seat.personality->difficulty;
            row.aggregate_label=level==AiDifficulty::easy?"Random - Easy":level==AiDifficulty::hard?"Random - Hard":"Random - Normal";
            row.aggregate_key="ai:"+row.aggregate_label;
        } else if(seat.personality_id&&seat.personality) {
            const auto& id=*seat.personality_id;
            if((id=="easy"||id=="normal"||id=="hard"||id=="stupid")&&
               *seat.personality==make_predefined_ai_profile(id).personality) {
                row.aggregate_key="ai:"+id;row.aggregate_label=seat.personality->name;
            } else row.exemption="Nonstandard AI";
        } else row.exemption="Nonstandard AI";
        out.seats.push_back(std::move(row));
    }
    return out;
}

// The initial seed is a stable lineage identifier, including for pre-v17
// saves. Deliberately replaying that seed or branching an earlier save does
// not create an additional competitive result; the first recorded result wins.
inline std::filesystem::path history_path(const std::filesystem::path& root,std::uint64_t seed) {
    return root/(std::to_string(seed)+".mretro");
}
inline bool record_history(const std::filesystem::path& root,const SavedSession& session) {
    if(root.empty()) throw SaveError("History directory unavailable");
    if(!session.game.competitive_result()) return false;
    std::filesystem::create_directories(root);
    const auto target=history_path(root,session.game.initial_seed());
    if(std::filesystem::exists(target)) return false;
    // Stage a complete checksummed save, then publish without replacing an
    // existing result (even if two application instances finish concurrently).
    const auto staging=root/(".history-"+std::to_string(new_game_seed()));
    if(!std::filesystem::create_directory(staging)) throw SaveError("Cannot reserve history staging directory");
    try {
        const auto temporary=staging/"result.mretro";
        save_session(session,temporary);
        std::error_code error;
        std::filesystem::create_hard_link(temporary,target,error);
        if(error&&!std::filesystem::exists(target)) throw SaveError("Cannot publish game history: "+error.message());
        std::error_code cleanup;
        std::filesystem::remove_all(staging,cleanup);
        return !error;
    } catch(...) {
        std::error_code cleanup;
        std::filesystem::remove_all(staging,cleanup);
        throw;
    }
}
struct HistoryListing {
    std::vector<HistoricalGame> games;
    std::size_t unreadable{};
};
inline HistoryListing load_history(const std::filesystem::path& root) {
    HistoryListing result;
    if(root.empty()||!std::filesystem::exists(root)) return result;
    std::vector<std::filesystem::directory_entry> entries;
    for(const auto& entry:std::filesystem::directory_iterator(root))
        if(entry.path().extension()==".mretro"&&entry.is_regular_file()&&!entry.is_symlink()) entries.push_back(entry);
    std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b) {
        const auto at=a.last_write_time(),bt=b.last_write_time();
        return at!=bt?at>bt:a.path()<b.path();
    });
    for(const auto& entry:entries) {
        try {
            auto record=historical_game(load_session(entry.path()));
            if(entry.path().filename()!=history_path({},record.seed).filename()) throw SaveError("Mismatched history identity");
            record.recorded_at=entry.last_write_time();
            result.games.push_back(std::move(record));
        } catch(const std::exception&) {++result.unreadable;}
    }
    return result;
}
struct HistoricalAggregate {
    std::string key,label;
    std::uint64_t games{},wins{},shared_wins{},draws{};
    long double net_worth{},rent_paid{},rent_received{},moves{};
};
inline std::vector<HistoricalAggregate> aggregate_history(const HistoryListing& history,HistoryCategory category,
                                                         std::string_view board) {
    std::map<std::string,HistoricalAggregate> rows;
    for(const auto& game:history.games) {
        if(game.category!=category||game.board!=board) continue; // never mix currencies
        for(const auto& seat:game.seats) {
            if(seat.aggregate_key.empty()) continue;
            auto& row=rows[seat.aggregate_key];
            if(row.key.empty()) {row.key=seat.aggregate_key;row.label=seat.aggregate_label;}
            increment_stat_counter(row.games);
            if(winner(game.outcome,seat.result.player)) {
                if(game.outcome.kind==VictoryKind::shared) increment_stat_counter(row.shared_wins);
                else increment_stat_counter(row.wins);
            } else if(game.outcome.kind==VictoryKind::draw) increment_stat_counter(row.draws);
            row.net_worth+=static_cast<long double>(seat.result.net_worth);
            row.rent_paid+=static_cast<long double>(seat.result.finance.rent_paid);
            row.rent_received+=static_cast<long double>(seat.result.finance.rent_received);
            row.moves+=static_cast<long double>(seat.result.finance.completed_moves);
        }
    }
    std::vector<HistoricalAggregate> result;
    for(auto& item:rows) result.push_back(std::move(item.second));
    return result;
}
} // namespace property_game
