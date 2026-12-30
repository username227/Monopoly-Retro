#include "property_game/ai_controller.hpp"
#include "property_game/rule_configuration.hpp"

#include <array>
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace property_game;
namespace {
std::uint64_t number(std::string_view s) {
    std::uint64_t n{};
    const auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    if(r.ec!=std::errc{} || r.ptr!=s.data()+s.size()) throw std::invalid_argument("Invalid numeric argument");
    return n;
}
constexpr std::array<std::string_view,4> profiles{"easy","normal","hard","stupid"};
}
int main(int argc,char** argv) {
    try {
        const auto count=argc>1?number(argv[1]):12;
        const auto start=argc>2?number(argv[2]):1;
        const auto limit=argc>3?number(argv[3]):30000;
        const std::string_view mode=argc>4?argv[4]:"mixed";
        if(argc>5 || count==0 || limit==0 || (mode!="mixed" && mode!="natural" && mode!="timed" && mode!="marathon"))
            throw std::invalid_argument("Usage: property-game-simulate [games] [start-seed] [action-limit] [mixed|natural|timed|marathon]");
        std::array<std::uint64_t,4> wins{},shared_wins{},seats{};
        std::array<std::uint64_t,static_cast<std::size_t>(DecisionKind::continue_turn)+1> actions{};
        std::uint64_t completed=0,capped=0,moves=0,steps=0,attempts=0,caught=0,luck=0,draws=0,shared=0;
        const auto started=std::chrono::steady_clock::now();
        for(std::uint64_t i=0;i<count;++i) {
            const auto seed=start+i;
            const auto preset=(mode=="natural" || mode=="marathon")?RulePreset::historical:
                mode=="timed"?RulePreset::timed_game:static_cast<RulePreset>(i%7);
            auto rules=make_rule_preset(preset,120000).rules;
            if(mode=="marathon") rules.second_stalemate_enabled=true;
            if(mode=="natural"){rules.first_stalemate_enabled=true;rules.second_stalemate_enabled=true;}
            if(mode=="mixed" && i%3==0) {rules.cheating_enabled=true;rules.max_cheat_attempts=5;}
            if(mode=="mixed" && i%5==0) rules.advanced_controls_enabled=true;
            const auto players=mode=="mixed"?static_cast<std::size_t>(2+i%5):std::size_t{4};
            if(mode=="mixed" && i%4==0)
                rules.bank_budget=effective_starting_cash(rules)*static_cast<Money>(players)+8000;
            if(mode=="mixed" && i%7==3) {rules.require_complete_group=false;rules.require_even_building=false;}
            std::vector<PlayerSetup> setup;
            for(std::size_t j=0;j<players;++j) {
                const auto profile=static_cast<std::size_t>((i+j)%profiles.size());
                auto ai=make_predefined_ai_profile(profiles[profile]);
                if(rules.cheating_enabled){ai.settings.cheat_probability=75;ai.settings.observant=50;}
                if(rules.advanced_controls_enabled) {
                    ai.settings.luck_direction=j%2==0?LuckDirection::lucky:LuckDirection::unlucky;
                    ai.settings.luck_probability=10;
                }
                setup.push_back({"Seat "+std::to_string(j+1),ControllerKind::predefined_ai,std::string(profiles[profile]),ai});
                ++seats[profile];
            }
            GameState g(make_us_board(),rules,std::move(setup),seed);
            g.enable_transaction_windows();
            std::uint64_t n=0;
            try {
                for(;n<limit && g.phase()!=TurnPhase::finished;++n) {
                    if(rules.victory_mode==VictoryMode::timed) g.advance_clock(1000);
                    if(g.phase()==TurnPhase::finished) break;
                    const auto action=step_ai(g);
                    if(!action) throw std::logic_error("AI unexpectedly blocked");
                    ++actions[static_cast<std::size_t>(action->kind)];
                    if(n%251==0) {const auto saved=serialize_game(g);g=deserialize_game(saved);}
                }
                (void)serialize_game(g);
            } catch(const std::exception& e) {
                std::cerr<<"seed="<<seed<<" action="<<n<<" phase="<<static_cast<int>(g.phase())
                    <<" moves="<<g.completed_moves()<<" error="<<e.what()<<'\n';return 2;
            }
            for(const auto& a:g.audit_history()) {
                if(a.kind==AuditKind::cheating && a.field=="rent_cheat.attempt") ++attempts;
                if(a.kind==AuditKind::cheating && a.field=="rent_cheat.outcome" && a.after=="caught") ++caught;
                if(a.kind==AuditKind::luck_intervention) ++luck;
            }
            moves+=g.completed_moves();steps+=n;
            if(g.phase()==TurnPhase::finished) {
                ++completed;
                if(g.victory().winner){
                    const auto j=static_cast<std::size_t>(*g.victory().winner)-1;
                    ++wins[static_cast<std::size_t>((i+j)%profiles.size())];
                } else if(g.victory().kind==VictoryKind::shared) {
                    ++shared;
                    for(const auto id:g.victory().shared_winners) {
                        const auto j=static_cast<std::size_t>(id)-1;
                        ++shared_wins[static_cast<std::size_t>((i+j)%profiles.size())];
                    }
                } else if(g.victory().kind==VictoryKind::draw) ++draws;
            } else ++capped;
            std::cout<<"seed="<<seed<<", preset="<<static_cast<int>(preset)<<", seats="<<players
                <<", moves="<<g.completed_moves()<<", actions="<<n<<", finished="<<(g.phase()==TurnPhase::finished)<<std::endl;
        }
        const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
        std::cout<<"completed="<<completed<<" capped="<<capped<<" moves="<<moves<<" actions="<<steps<<" ms="<<ms
            <<" cheat_attempts="<<attempts<<" caught="<<caught<<" luck="<<luck<<" draws="<<draws<<" shared="<<shared<<'\n';
        for(std::size_t i=0;i<profiles.size();++i) std::cout<<profiles[i]<<" seats="<<seats[i]<<" wins="<<wins[i]<<" shared_wins="<<shared_wins[i]<<'\n';
        for(std::size_t i=0;i<actions.size();++i) if(actions[i]) std::cout<<"action["<<i<<"]="<<actions[i]<<'\n';
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
