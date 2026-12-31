#include "new_game.hpp"
#include "atomic_config.hpp"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <random>
#include <stdexcept>
#include <type_traits>

namespace retro {
using namespace property_game;
namespace {
using C=RuleCategory;
constexpr std::array<const char*,7> categories{"General & Economic","Property & Construction","Jail & Trading","Cards & Decks","Game Length & Victory","Special Rules","Advanced Game Controls"};
const std::vector<std::string> controls{"Human","AI"};
const std::vector<std::string> personalities{"Random","Easy","Normal","Hard","Stupid","Custom"};
const std::vector<std::string> difficulties{"Easy","Normal","Hard"};
const std::vector<std::string> colors{"Blue","Red","Green","Gold","Purple","Teal"};
const std::vector<std::string> shapes{"Square","Round","Diamond","Triangle","Cross","Hexagon"};
const std::array<std::string,5> profile_ids{"easy","normal","hard","stupid","custom"};
constexpr std::size_t custom_type=5;
template<class T> T number(std::string_view value) {
    T result{};
    const auto [end,err]=std::from_chars(value.data(),value.data()+value.size(),result);
    if(err!=std::errc{}||end!=value.data()+value.size()) throw std::invalid_argument("Enter a valid whole number");
    if constexpr(std::is_signed_v<T>) if(result<0) throw std::invalid_argument("Enter a nonnegative number");
    return result;
}
template<class T> struct optional_type { static constexpr bool value=false; };
template<class T> struct optional_type<std::optional<T>> { static constexpr bool value=true;using type=T; };
template<auto M> RuleField field(RuleId id,C category,const char* label,std::vector<std::string> choices={}) {
    using T=std::remove_cvref_t<decltype(SetupRules{}.*M)>;
    if constexpr(std::is_same_v<T,bool>) choices={"No","Yes"};
    auto get=[choices](const SetupRules& r) -> std::string {
        const auto& v=r.*M;
        if constexpr(std::is_same_v<T,bool>||std::is_enum_v<T>) return choices.at(static_cast<std::size_t>(v));
        else if constexpr(optional_type<T>::value) return v?std::to_string(*v):"default";
        else return std::to_string(v);
    };
    auto set=[choices](SetupRules& r,std::string_view v) {
        if constexpr(std::is_same_v<T,bool>||std::is_enum_v<T>) {
            const auto it=std::find(choices.begin(),choices.end(),v);
            if(it==choices.end()) throw std::invalid_argument("Invalid choice");
            r.*M=static_cast<T>(it-choices.begin());
            if constexpr(std::is_same_v<T,VictoryMode>) {
                if(r.victory_mode==VictoryMode::timed&&r.time_limit_ms==0) r.time_limit_ms=default_timed_game_ms;
                if(r.victory_mode!=VictoryMode::timed) r.time_limit_ms=0;
                if(r.victory_mode!=VictoryMode::last_survivor) r.continue_with_sole_survivor=false;
            }
        } else if constexpr(optional_type<T>::value) {
            if(v.empty()||v=="default"||v=="none") (r.*M).reset();
            else r.*M=number<typename optional_type<T>::type>(v);
        } else r.*M=number<T>(v);
    };
    return {id,category,label,std::move(choices),std::move(get),std::move(set),
        [](SetupRules& to,const SetupRules& from){to.*M=from.*M;}};
}
template<DeckSetup SetupRules::* M> RuleField deck_field(RuleId id,const char* label,bool edition) {
    const std::vector<std::string> choices=edition?std::vector<std::string>{"Original","2008","Latest","Custom"}:
        std::vector<std::string>{"Cycle","Reshuffle after draw"};
    return {id,C::cards,label,choices,
        [edition,choices](const SetupRules& r){return choices.at(edition?static_cast<std::size_t>((r.*M).edition):static_cast<std::size_t>((r.*M).shuffle));},
        [edition,choices](SetupRules& r,std::string_view v) {
            const auto i=std::find(choices.begin(),choices.end(),v);
            if(i==choices.end()) throw std::invalid_argument("Invalid deck option");
            auto& d=r.*M;
            const auto n=static_cast<std::size_t>(i-choices.begin());
            if(edition) {
                if(n==3&&d.custom_cards.empty()) throw std::invalid_argument("Load a named preset containing custom cards first");
                d.edition=static_cast<CardEdition>(n);
                if(d.edition!=CardEdition::custom) d.custom_cards.clear();
            } else d.shuffle=static_cast<ShuffleMode>(n);
        },[](SetupRules& to,const SetupRules& from){to.*M=from.*M;},
        edition?std::optional{M==&SetupRules::chance_deck?DeckKind::chance:DeckKind::community_chest}:std::nullopt};
}
void validate_lineup(const Lineup& l) {
    if(l.board>1||l.count<2||l.count>6) throw std::invalid_argument("Invalid board or player count");
    std::set<std::size_t> used_colors,used_shapes;
    std::set<std::uint64_t> used_profiles;
    for(std::size_t i=0;i<l.count;++i) for(std::size_t j=0;j<i;++j)
        if((l.seats[i].control==1||l.seats[j].control==1)&&l.seats[i].name==l.seats[j].name)
            throw std::invalid_argument("AI names must be distinct within a game");
    for(std::size_t i=0;i<l.seats.size();++i) {
        const auto& s=l.seats[i];
        if(s.name.size()>24||s.control>1||s.personality>=personalities.size()||s.color>5||s.shape>5)
            throw std::invalid_argument("Invalid player setup");
        validate_ai_profile(s.custom_profile);
        if(s.custom_profile.personality.preferences.size()!=default_ai_preferences().size())
            throw std::invalid_argument("Custom AI needs a complete property ranking");
        if(i<l.count&&(s.name.find_first_not_of(' ')==std::string::npos||
            std::any_of(s.name.begin(),s.name.end(),[](char c){return c<32||c>126;})))
            throw std::invalid_argument("Players need nonblank printable names");
        if(s.profile_id && (s.control!=0 || !used_profiles.insert(s.profile_id).second))
            throw std::invalid_argument("Invalid or duplicate human profile");
        if(!used_colors.insert(s.color).second||!used_shapes.insert(s.shape).second)
            throw std::invalid_argument("Players need distinct colors and tokens");
    }
}
std::filesystem::path preset_path(const std::filesystem::path& directory,std::string_view name) {
    if(name.empty()||name.size()>48||name.find_first_not_of(' ')==std::string_view::npos) throw std::invalid_argument("Enter a preset name (1-48 characters)");
    constexpr std::string_view hex="0123456789abcdef";
    std::string filename;
    for(const char raw:name) {
        const auto c=static_cast<unsigned char>(raw);
        filename.push_back(hex[c>>4U]);filename.push_back(hex[c&15U]);
    }
    return directory/"presets"/(filename+".rules");
}
void swap_appearance(Lineup& lineup,std::size_t seat,std::size_t SeatSetup::*member,std::size_t previous) {
    const auto selected=lineup.seats[seat].*member;
    for(std::size_t j=0;j<lineup.seats.size();++j) if(j!=seat&&lineup.seats[j].*member==selected) {
        // caller has already advanced by one; exchange with prior value
        lineup.seats[j].*member=previous;return;
    }
}
} // namespace

const std::vector<RuleField>& rule_fields() {
    using R=SetupRules;
    using I=RuleId;
#define F(m,c,l) field<&R::m>(I::m,C::c,l)
#define E(m,c,l,...) field<&R::m>(I::m,C::c,l,{__VA_ARGS__})
    static const std::vector<RuleField> data{
        F(starting_cash,economics,"Starting cash"),F(go_salary,economics,"GO salary"),
        F(bank_budget,economics,"Total bank supply (default = unlimited)"),
        E(income_tax_mode,economics,"Income tax","Player choice","Flat","Percentage","Lower amount"),
        F(income_flat,economics,"Fixed income tax (default = board)"),F(income_percent,economics,"Income tax percent (default = board)"),
        F(modern_luxury_tax,economics,"Modern luxury tax"),F(luxury_tax,economics,"Luxury tax (default = board)"),
        F(free_parking_fixed_reward,economics,"Free Parking reward (default = none)"),
        F(free_parking_tax_jackpot,economics,"Free Parking tax pot"),F(go_landing_bonus,economics,"Double salary for landing on GO"),
        F(auctions_enabled,property,"Property auctions"),F(auction_opening,property,"Minimum opening bid"),
        F(auction_increment,property,"Minimum bid increment"),F(bankruptcy_auctions_enabled,property,"Bankruptcy auctions"),
        F(first_circuit_required,property,"First circuit before purchasing"),F(group_bonus_includes_mortgages,property,"Group rent includes mortgaged deeds"),
        E(utility_roll_mode,property,"Utility dice","Movement roll","Fresh roll"),F(require_complete_group,property,"Require complete group to build"),
        F(require_even_building,property,"Require even building"),F(house_limit,property,"House supply (0 = unlimited)"),
        F(hotel_limit,property,"Hotel supply (0 = unlimited)"),F(houses_before_hotel,property,"Houses before hotel (3 or 4)"),
        F(mortgage_interest_percent,property,"Mortgage interest percent"),
        E(mortgage_transfer_mode,property,"Mortgage transfer","Historical choice","Redeem now","Defer"),
        E(construction_timing,property,"Construction timing","Before roll","Own turn","Between and own turn"),
        F(jail_fine,jail_trade,"Jail fine"),F(jail_attempt_limit,jail_trade,"Jail roll attempts"),
        F(jailed_can_auction,jail_trade,"Jailed players may bid"),F(jailed_receive_rent,jail_trade,"Jailed players receive rent"),
        F(jailed_can_build_sell,jail_trade,"Jailed players may build/sell"),F(jailed_can_mortgage_redeem,jail_trade,"Jailed players may mortgage/redeem"),
        F(jailed_can_trade,jail_trade,"Jailed players may trade"),E(trade_timing,jail_trade,"Trade timing","Before roll","Own turn","Between and own turn"),
        deck_field<&R::chance_deck>(I::chance_deck,"Chance edition",true),deck_field<&R::chance_deck>(I::chance_deck,"Chance shuffle",false),
        deck_field<&R::community_chest_deck>(I::community_chest_deck,"Community Chest edition",true),deck_field<&R::community_chest_deck>(I::community_chest_deck,"Community Chest shuffle",false),
        E(victory_mode,length,"Victory mode","Last survivor","First bankruptcy","Timed"),F(time_limit_ms,length,"Time limit (milliseconds)"),
        F(starting_deeds_per_player,length,"Starting deeds per player"),F(starting_deeds_paid,length,"Pay for starting deeds"),
        F(continue_with_sole_survivor,length,"Continue with sole survivor"),F(first_stalemate_enabled,length,"150-move stalemate intervention"),
        F(second_stalemate_enabled,length,"Long-game stalemate intervention"),
        F(dice_sides,special,"Regular die sides (2-20)"),F(speed_die_enabled,special,"Speed Die"),F(speed_die_extra_cash,special,"Speed Die extra cash"),
        F(snake_eyes_reward,special,"Snake-eyes reward (default = none)"),F(cheating_enabled,special,"Enable rent evasion (opt-in)"),
        F(max_cheat_attempts,special,"Maximum cheat attempts per seat"),
        F(advanced_controls_enabled,advanced,"Authorize advanced game controls"),F(diagnostic_log_enabled,advanced,"Diagnostic log")
    };
#undef F
#undef E
    return data;
}
void copy_category(SetupRules& to,const SetupRules& from,C category) {
    for(const auto& f:rule_fields()) if(f.category==category) f.copy(to,from);
}
std::string random_ai_name(const Lineup& lineup,std::size_t seat) {
    static const std::vector<std::string> pool{
        "Aaron","Adam","Adrian","Alan","Alex","Andrew","Anthony","Arthur","Benjamin","Blake",
        "Bradley","Brian","Caleb","Carl","Charles","Chris","Colin","Daniel","David","Derek",
        "Dominic","Edward","Elliot","Eric","Ethan","Felix","Frank","Gabriel","George","Graham",
        "Henry","Hugo","Ian","Isaac","Jack","Jacob","James","Jason","Jeremy","Joe","John",
        "Jonah","Julian","Kevin","Leo","Liam","Louis","Lucas","Marcus","Martin","Matthew",
        "Michael","Nathan","Neil","Nicholas","Oliver","Oscar","Owen","Patrick","Paul","Peter",
        "Robert","Ryan","Samuel","Simon","Steven","Thomas","Victor","William","Zachary",
        "Abigail","Alice","Alicia","Amanda","Amber","Amy","Anna","Audrey","Barbara","Beth",
        "Brenda","Caroline","Catherine","Charlotte","Chloe","Clara","Diana","Eleanor","Elena",
        "Elizabeth","Ella","Emily","Emma","Eva","Fiona","Grace","Hannah","Hazel","Helen",
        "Isabel","Jane","Jennifer","Jessica","Julia","Karen","Kate","Laura","Leah","Lily",
        "Lucy","Maria","Maya","Megan","Mia","Natalie","Nina","Olivia","Paula","Rachel",
        "Rebecca","Rose","Sarah","Sophie","Stella","Susan","Tara","Victoria","Zoe"};
    std::vector<std::string> available;
    for(const auto& name:pool) if(name!=lineup.seats.at(seat).name &&
        std::none_of(lineup.seats.begin(),lineup.seats.end(),[&](const auto& s){return s.name==name;}))
        available.push_back(name);
    static thread_local std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<std::size_t> select(0,available.size()-1);
    return available[select(rng)];
}
Lineup factory_lineup() {
    Lineup l;
    for(std::size_t i=0;i<l.seats.size();++i) l.seats[i]={i==0?"Local player":"Computer "+std::to_string(i),i==0?0U:1U,0,i,i};
    for(std::size_t i=1;i<l.seats.size();++i) {l.seats[i].name=random_ai_name(l,i);l.seats[i].automatic_name=true;}
    return l;
}
Appearance NewGameDraft::appearance() const {
    Appearance a;
    for(std::size_t i=0;i<lineup.seats.size();++i) {a.colors[i]=lineup.seats[i].color;a.shapes[i]=lineup.seats[i].shape;}
    return a;
}
GameState NewGameDraft::build(std::uint64_t seed) const {
    validate_lineup(lineup);
    auto board=lineup.board==0?make_us_board():make_uk_board();
    (void)validate_new_game_rules(board,rules,lineup.count);
    std::vector<PlayerSetup> players;
    // Separate setup stream: choosing an AI level never consumes movement dice.
    DiceGenerator levels(seed ^ UINT64_C(0xec2fa4b10875d631));
    for(std::size_t i=0;i<lineup.count;++i) {
        const auto& s=lineup.seats[i];
        PlayerSetup p{s.name,ControllerKind::human,{}};
        p.human_profile_id=s.profile_id;
        if(s.control==1) {
            if(s.personality==0) {
                p.controller=ControllerKind::random_ai;
                p.random_difficulty=static_cast<AiDifficulty>(levels.uniform_below(3));
            } else {
                p.controller=ControllerKind::predefined_ai;p.personality_id=profile_ids.at(s.personality-1);
                if(s.personality==custom_type) p.profile=s.custom_profile;
            }
        }
        players.push_back(std::move(p));
    }
    GameState game(std::move(board),rules,std::move(players),seed);
    if(rules.advanced_controls_enabled) {
        // Process reductions before increases so a finite bank can fund overrides.
        for(const bool decrease:{true,false}) for(std::size_t i=0;i<lineup.count;++i) {
            const auto& v=initial_overrides[i][0];
            if(v.empty()) continue;
            const auto id=game.players()[i].id;
            const auto cash=number<Money>(v);
            if(decrease?cash<game.player(id).cash:cash>game.player(id).cash) game.advanced_set_cash(id,cash);
        }
        for(std::size_t i=0;i<lineup.count;++i) {
            const auto id=game.players()[i].id;
            const auto& v=initial_overrides[i];
            if(!v[1].empty()) game.advanced_relocate(id,game.board().at_position(number<std::size_t>(v[1])).id);
            if(!v[2].empty()) {
                const auto pos=v[2].find('+');
                if(pos==std::string::npos) throw std::invalid_argument("Next throw must be two dice separated by +");
                game.advanced_set_next_throw(id,DiceRoll{number<std::uint32_t>(std::string_view(v[2]).substr(0,pos)),
                    number<std::uint32_t>(std::string_view(v[2]).substr(pos+1))});
            }
            if(!v[3].empty()) {
                int luck{};const auto res=std::from_chars(v[3].data(),v[3].data()+v[3].size(),luck);
                if(res.ec!=std::errc{}||res.ptr!=v[3].data()+v[3].size()) throw std::invalid_argument("Luck must be -100 to 100");
                game.advanced_set_luck(id,luck);
            }
            auto policy=game.player(id).advanced;
            const auto boolean=[](std::string_view value) {
                const auto n=number<unsigned>(value);
                if(n>1) throw std::invalid_argument("Boolean settings must be 0 or 1");
                return n!=0;
            };
            if(!v[4].empty()) policy.never_sell=boolean(v[4]);
            if(!v[5].empty()) policy.sell_willingness=number<std::uint32_t>(v[5]);
            if(!v[6].empty()) policy.observant=number<std::uint32_t>(v[6]);
            if(!v[7].empty()) policy.cheat_probability=number<std::uint32_t>(v[7]);
            if(!v[8].empty()) policy.cheats_left=number<std::uint64_t>(v[8]);
            if(!v[9].empty()) policy.stupid=boolean(v[9]);
            if(!v[10].empty()) policy.unmortgage=boolean(v[10]);
            if(policy!=game.player(id).advanced) game.advanced_set_player_settings(id,policy);
        }
    }
    game.enable_transaction_windows();
    return game;
}
Lineup load_lineup(const std::filesystem::path& file) {
    std::ifstream in(file);
    Lineup l;std::string magic;
    if(!(in>>magic>>l.board>>l.count)||(magic!="lineup-1"&&magic!="lineup-2"&&magic!="lineup-3"))
        throw std::runtime_error("Invalid lineup file");
    for(auto& s:l.seats) {
        if(!(in>>std::quoted(s.name)>>s.control>>s.personality))
            throw std::runtime_error("Invalid lineup row");
        if(magic!="lineup-3") {
            std::size_t difficulty{};
            if(!(in>>difficulty>>s.color>>s.shape)||difficulty>2||s.personality>4||
                (magic=="lineup-2"&&!(in>>s.profile_id>>s.automatic_name)))
                throw std::runtime_error("Invalid legacy lineup row");
            // The old level overrode the named Easy/Normal/Hard preset.
            if(s.personality>=1&&s.personality<=3) s.personality=difficulty+1;
        } else {
            auto& profile=s.custom_profile;
            auto& settings=profile.settings;
            std::size_t level{};
            if(!(in>>s.color>>s.shape>>s.profile_id>>s.automatic_name>>level>>
                settings.never_sell>>settings.sell_willingness>>settings.unmortgage>>
                settings.observant>>settings.cheat_probability>>settings.stupid)||level>2)
                throw std::runtime_error("Invalid custom AI lineup row");
            profile.personality.difficulty=static_cast<AiDifficulty>(level);
            for(auto& group:profile.personality.preferences) {
                unsigned value{};
                if(!(in>>value)||value<static_cast<unsigned>(GroupId::brown)||value>static_cast<unsigned>(GroupId::utility))
                    throw std::runtime_error("Invalid AI property preference");
                group=static_cast<GroupId>(value);
            }
        }
    }
    validate_lineup(l);return l;
}
void save_lineup(const Lineup& lineup,const std::filesystem::path& file) {
    validate_lineup(lineup);
    const ConfigLock lock(file);
    write_config(file,[&](std::ostream& out) {out<<"lineup-3 "<<lineup.board<<' '<<lineup.count<<'\n';
        for(const auto& s:lineup.seats) {
            const auto& profile=s.custom_profile;
            const auto& settings=profile.settings;
            out<<std::quoted(s.name)<<' '<<s.control<<' '<<s.personality<<' '<<s.color<<' '<<s.shape<<' '<<s.profile_id<<' '<<s.automatic_name<<' '
               <<static_cast<unsigned>(profile.personality.difficulty)<<' '<<settings.never_sell<<' '<<settings.sell_willingness<<' '
               <<settings.unmortgage<<' '<<settings.observant<<' '<<settings.cheat_probability<<' '<<settings.stupid;
            for(const auto group:profile.personality.preferences) out<<' '<<static_cast<unsigned>(group);
            out<<'\n';
        }
    });
}

namespace {
void validate_profiles(const std::vector<HumanProfile>& profiles) {
    std::set<std::uint64_t> ids;
    for(const auto& p:profiles) if(!p.id || !ids.insert(p.id).second || p.name.size()>24 ||
        p.name.find_first_not_of(' ')==std::string::npos || p.color>5 || p.shape>5 ||
        std::any_of(p.name.begin(),p.name.end(),[](char c){return c<32||c>126;}))
        throw std::runtime_error("Invalid human profile");
}
}
namespace {
struct ProfileRegistry {
    std::vector<HumanProfile> entries;
    std::uint64_t highest{};
};
ProfileRegistry read_registry(const std::filesystem::path& file) {
    ProfileRegistry registry;
    if(!std::filesystem::exists(file)) return registry;
    std::ifstream in(file);std::string version;
    if(!(in>>version)||(version!="profiles-1"&&version!="profiles-2")) throw std::runtime_error("Invalid profiles file");
    if(version=="profiles-2"&&!(in>>registry.highest)) throw std::runtime_error("Invalid profile counter");
    while(in>>std::ws && in.peek()!=std::char_traits<char>::eof()) {
        HumanProfile p;
        if(!(in>>p.id>>std::quoted(p.name)>>p.color>>p.shape)) throw std::runtime_error("Invalid profile row");
        if(version=="profiles-2"&&p.id>registry.highest) throw std::runtime_error("Invalid profile counter");
        registry.highest=std::max(registry.highest,p.id);
        registry.entries.push_back(std::move(p));
    }
    validate_profiles(registry.entries);return registry;
}
void write_registry(const ProfileRegistry& registry,const std::filesystem::path& file) {
    validate_profiles(registry.entries);
    if(!file.parent_path().empty()) std::filesystem::create_directories(file.parent_path());
    write_config(file,[&](std::ostream& out) {out<<"profiles-2 "<<registry.highest<<'\n';
    for(const auto& p:registry.entries) out<<p.id<<' '<<std::quoted(p.name)<<' '<<p.color<<' '<<p.shape<<'\n';
    });
}
}
std::vector<HumanProfile> load_profiles(const std::filesystem::path& file) {
    return read_registry(file).entries;
}
void save_profiles(const std::vector<HumanProfile>& profiles,const std::filesystem::path& file) {
    const ConfigLock lock(file);
    auto registry=read_registry(file);registry.entries=profiles;
    for(const auto& p:profiles) registry.highest=std::max(registry.highest,p.id);
    write_registry(registry,file);
}
HumanProfile create_profile(const std::filesystem::path& file,HumanProfile profile) {
    const ConfigLock lock(file);
    auto registry=read_registry(file);
    if(registry.highest==std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("Profile IDs exhausted");
    profile.id=++registry.highest;
    registry.entries.push_back(profile);write_registry(registry,file);return profile;
}
void update_profile(const std::filesystem::path& file,const HumanProfile& profile) {
    const ConfigLock lock(file);
    auto registry=read_registry(file);
    const auto it=std::find_if(registry.entries.begin(),registry.entries.end(),[&](const auto& p){return p.id==profile.id;});
    if(it==registry.entries.end()) throw std::runtime_error("Profile no longer exists");
    *it=profile;write_registry(registry,file);
}
void delete_profile(const std::filesystem::path& file,std::uint64_t id) {
    const ConfigLock lock(file);
    auto registry=read_registry(file);
    if(std::erase_if(registry.entries,[&](const auto& p){return p.id==id;})!=1)
        throw std::runtime_error("Profile no longer exists");
    write_registry(registry,file);
}
std::vector<HumanProfile> NewGameScreen::profiles() const {
    return directory_.empty()?profiles_:load_profiles(directory_/"profiles.cfg");
}
NewGameScreen::NewGameScreen(std::filesystem::path directory):directory_(std::move(directory)) {}
void NewGameScreen::refresh_presets() {
    presets_.clear();
    if(directory_.empty()) return;
    const auto folder=directory_/"presets";
    if(!std::filesystem::exists(folder)) return;
    for(const auto& item:std::filesystem::directory_iterator(folder)) if(item.is_regular_file()&&item.path().extension()==".rules") {
        try {
            auto config=load_rule_configuration(item.path());
            if(preset_path(directory_,config.name)==item.path()) presets_.push_back(std::move(config));
        } catch(const std::exception&) {status_="Some saved presets were invalid and ignored";}
    }
    std::sort(presets_.begin(),presets_.end(),[](const auto& a,const auto& b){return a.name<b.name;});
}
void NewGameScreen::open() {
    page_=Page::main;status_.clear();preset_index_=0;pending_game_.reset();profile_manager_=profile_editing_=profile_deleting_=false;
    if(!directory_.empty()) {
        try {
            if(std::filesystem::exists(directory_/"local-default.rules"))
                local_defaults_=load_rule_configuration(directory_/"local-default.rules").rules;
        } catch(const std::exception&) {local_defaults_={};status_="Invalid local defaults; using factory rules";}
        try {
            if(std::filesystem::exists(directory_/"lineup.cfg")) remembered_=load_lineup(directory_/"lineup.cfg");
        } catch(const std::exception&) {remembered_=factory_lineup();status_="Invalid saved lineup; using factory lineup";}
        try {refresh_presets();}catch(const std::exception& e){status_=e.what();}
    }
    draft_={remembered_,local_defaults_};reset_loaded_custom();
    try {profiles_=profiles();}catch(const std::exception& e){profiles_.clear();status_=e.what();}
    refresh_profile_links();
    for(std::size_t i=0;i<draft_.lineup.seats.size();++i) {
        auto& s=draft_.lineup.seats[i];
        if(s.control==1&&(s.automatic_name||s.name=="Computer "+std::to_string(i))) {s.name=random_ai_name(draft_.lineup,i);s.automatic_name=true;}
    }
}
void NewGameScreen::refresh_profile_links() {
    for(auto* lineup:{&draft_.lineup,&remembered_}) for(auto& seat:lineup->seats) if(seat.profile_id) {
        const auto it=std::find_if(profiles_.begin(),profiles_.end(),[&](const auto& p){return p.id==seat.profile_id;});
        if(it==profiles_.end()) seat.profile_id=0;
        else seat.name=it->name;
    }
}
void NewGameScreen::open_profiles() {
    profile_manager_=true;profile_editing_=profile_deleting_=false;
    page_=Page::choose_profile;profile_choice_=profile_offset_=0;status_.clear();
    try {profiles_=profiles();}catch(const std::exception& e){profiles_.clear();status_=e.what();}
}
void NewGameScreen::begin_profile_selection(std::size_t seat) {
    profile_manager_=profile_editing_=profile_deleting_=false;
    profile_seat_=seat;profile_choice_=profile_offset_=0;page_=Page::choose_profile;status_.clear();
    const auto id=draft_.lineup.seats[seat].profile_id;
    for(std::size_t i=0;i<profiles_.size();++i) if(profiles_[i].id==id) profile_choice_=i+1;
}
void NewGameScreen::reset_loaded_custom() {
    loaded_custom_={draft_.rules.chance_deck.custom_cards,draft_.rules.community_chest_deck.custom_cards};
}
void NewGameScreen::remember() {
    remembered_=draft_.lineup;
    if(!directory_.empty()) {
        std::filesystem::create_directories(directory_);
        save_lineup(remembered_,directory_/"lineup.cfg");
    }
}
GameState NewGameScreen::create_game() {
    if(!pending_game_) throw std::logic_error("No validated new game");
    auto game=std::move(*pending_game_);pending_game_.reset();return game;
}
void NewGameScreen::save_defaults(const SetupRules& rules) {
    validate_rule_configuration({"Local Default",rules});
    if(!directory_.empty()) {
        std::filesystem::create_directories(directory_);
        save_rule_configuration({"Local Default",rules},directory_/"local-default.rules");
    }
    local_defaults_=rules;
}
void NewGameScreen::select_category(C category) {
    category_=category;category_overrides_=draft_.initial_overrides;category_rules_=draft_.rules;category_custom_=loaded_custom_;category_fields_.clear();
    for(std::size_t i=0;i<rule_fields().size();++i) if(rule_fields()[i].category==category) category_fields_.push_back(i);
    field_index_=field_offset_=0;refresh_value();page_=Page::category;status_.clear();
}
void NewGameScreen::refresh_value() {
    value_=rule_fields().at(category_fields_.at(field_index_)).get(category_rules_);
}
bool NewGameScreen::apply_field() {
    try {
        const auto& field=rule_fields().at(category_fields_.at(field_index_));
        if(field.deck_edition&&value_=="Custom") {
            const auto& definitions=category_custom_[static_cast<std::size_t>(*field.deck_edition)];
            if(definitions.empty()) throw std::invalid_argument("Load a named preset containing custom cards first");
            auto& deck=*field.deck_edition==DeckKind::chance?category_rules_.chance_deck:category_rules_.community_chest_deck;
            deck.custom_cards=definitions;
        }
        field.set(category_rules_,value_);
        status_.clear();return true;
    } catch(const std::exception& e) {status_=e.what();return false;}
}
std::vector<std::string> rent_evasion_help(std::uint64_t attempts) {
    return {
        "Optional rent evasion is off by default. At most one human player is allowed. Each seat has up to "+
            std::to_string(attempts)+" attempts for the entire game.",
        "",
        "WHEN YOU OWE RENT",
        "When you owe rent to an AI, a five-second choice displays the actual rent. Space or Pay Rent pays normally; C or Attempt to Cheat spends one attempt.",
        "",
        "If the AI detects you, the full rent is due. Otherwise, you keep the money.",
        "",
        "WHEN AN AI OWES YOU RENT",
        "An AI may attempt to avoid paying your rent without an announcement. Watch for missing payment sounds, missing dollar bill graphics and unchanged cash balances.",
        "",
        "Press Space within ten seconds of the missing payment to challenge. You may challenge immediately. Only the owner can challenge.",
        "",
        "A successful challenge collects full rent or begins debt resolution. If no challenge is made within ten seconds, the rent is evaded.",
        "",
        "ADDITIONAL RULES",
        "AI-to-AI evasion resolves immediately. Pause waits for unresolved actions to complete. Attempts cannot be replenished by changing controllers."
    };
}
std::vector<std::string> current_rule_overview(const SetupRules& rules) {
    std::vector<std::string> lines;
    for(std::size_t i=0;i<categories.size();++i) {
        if(i!=0) lines.emplace_back();
        lines.emplace_back(categories[i]);
        lines.emplace_back();
        for(const auto& field:rule_fields())
            if(static_cast<std::size_t>(field.category)==i)
                lines.push_back(field.label+": "+field.get(rules));
    }
    if(rules.cheating_enabled) {
        lines.emplace_back();
        lines.emplace_back("Rent evasion and detection");
        lines.emplace_back();
        const auto explanation=rent_evasion_help(rules.max_cheat_attempts);
        lines.insert(lines.end(),explanation.begin(),explanation.end());
    }
    return lines;
}

NewGameScreen::Result NewGameScreen::disclose_cheating(Ui& ui,SDL_FRect r) {
    ui.dialog(r,"RENT EVASION - RULES");
    const float x=r.x+12,w=r.w-24;
    const SDL_FRect body{x,r.y+32,w,r.h-78};
    ui.scroll_panel("cheat-disclosure",body,wrap_lines(rent_evasion_help(draft_.rules.max_cheat_attempts),body.w),cheat_help_offset_);
    if(ui.button("cheat-back",{x,r.y+r.h-34,(w-8)/2,26},"Back")) {
        page_=Page::main;pending_game_.reset();ui.reset_focus();
    }
    if(ui.button("cheat-confirm",{x+(w+8)/2,r.y+r.h-34,(w-8)/2,26},"Understand - start game")) return Result::start;
    return Result::none;
}

bool NewGameScreen::cancel_page(Ui& ui) {
    if(page_==Page::main) return false;
    if(page_==Page::initial_controls) {page_=Page::category;status_.clear();ui.reset_focus();return true;}
    if(page_==Page::choose_profile) {
        if(profile_editing_||profile_deleting_) {
            profile_editing_=profile_deleting_=false;status_.clear();ui.reset_focus();return true;
        }
        if(profile_manager_) {page_=Page::main;profile_manager_=false;return false;}
    }
    if(page_==Page::cheat_disclosure) pending_game_.reset();
    page_=Page::main;status_.clear();ui.reset_focus();return true;
}
NewGameScreen::Result NewGameScreen::draw(Ui& ui,Canvas canvas) {
    const auto l=board_layout(canvas);
    const float w=std::min(static_cast<float>(canvas.width)-18,std::max(620.0F,l.interior.w-8));
    const float h=std::min(static_cast<float>(canvas.height)-24,std::max(432.0F,l.interior.h-8));
    const SDL_FRect area{(static_cast<float>(canvas.width)-w)/2,(static_cast<float>(canvas.height)-h)/2,w,h};
    ui.set_palette(PaletteMode::light_center);
    ui.fill(l.interior,ui.colors().surface);
    auto result=Result::none;
    if(page_==Page::main) result=main(ui,area);
    else if(page_==Page::category) category(ui,area);
    else if(page_==Page::initial_controls) initial_controls(ui,area);
    else if(page_==Page::custom_ai) custom_ai(ui,area);
    else if(page_==Page::cheat_disclosure) result=disclose_cheating(ui,area);
    else if(page_==Page::choose_preset) pick_preset(ui,area);
    else if(page_==Page::choose_profile) result=pick_profile(ui,area);
    else preset_dialog(ui,area);
    ui.set_palette(PaletteMode::dark);
    return result;
}
NewGameScreen::Result NewGameScreen::pick_profile(Ui& ui,SDL_FRect r) {
    ui.dialog(r,profile_manager_?"HUMAN PROFILES":"PLAYER PROFILE");
    auto* seat=profile_manager_?nullptr:&draft_.lineup.seats[profile_seat_];
    const float x=r.x+12,w=r.w-24,y=r.y+36,bottom=r.y+r.h-34;
    const float half=(w-8)/2,third=(w-16)/3;
    const auto finish=[&]() {
        page_=Page::main;status_.clear();ui.reset_focus();
        return profile_manager_?Result::cancel:Result::none;
    };
    const auto apply=[&](const HumanProfile& p) {
        if(!seat) return;
        for(std::size_t i=0;i<draft_.lineup.seats.size();++i) {
            if(i==profile_seat_||draft_.lineup.seats[i].profile_id!=p.id) continue;
            if(i<draft_.lineup.count) throw std::runtime_error("Profile already assigned to another player");
            draft_.lineup.seats[i].profile_id=0;
        }
        seat->profile_id=p.id;seat->name=p.name;seat->automatic_name=false;
        const auto c=seat->color,t=seat->shape;seat->color=p.color;seat->shape=p.shape;
        swap_appearance(draft_.lineup,profile_seat_,&SeatSetup::color,c);
        swap_appearance(draft_.lineup,profile_seat_,&SeatSetup::shape,t);
    };
    if(profile_editing_||profile_deleting_) {
        if(profile_deleting_) {
            ui.text(x,y,"Delete saved profile: "+profile_edit_.name,ui.colors().accent);
            ui.text(x,y+32,"This removes the local profile permanently.");
            ui.text(x,y+52,"Existing game records keep their original identity.");
            ui.text(x,y+72,"Assigned seats become guests. This cannot be undone.");
        } else {
            ui.text(x,y,profile_edit_.id?"Edit saved profile":"Create saved profile",ui.colors().accent);
            ui.text(x,y+34,"Name:");
            (void)ui.entry("profile-edit-name",{x+88,y+26,w-88,28},profile_edit_.name,24);
            ui.text(x,y+72,"Color:");
            (void)ui.cycle("profile-edit-color",{x+88,y+64,w-88,28},colors,profile_edit_.color);
            ui.text(x,y+110,"Token:");
            (void)ui.cycle("profile-edit-shape",{x+88,y+102,w-88,28},shapes,profile_edit_.shape);
            if(seat&&profile_edit_.id&&seat->profile_id==profile_edit_.id&&
                ui.button("profile-copy-appearance",{x,y+144,w,28},"Use current seat color and token")) {
                profile_edit_.color=seat->color;profile_edit_.shape=seat->shape;
            }
        }
        if(ui.button("profile-edit-confirm",{x,bottom,half,26},profile_deleting_?"Delete permanently":"Save profile",!directory_.empty())) {
            try {
                const auto file=directory_/"profiles.cfg";
                if(profile_deleting_) {
                    delete_profile(file,profile_edit_.id);profiles_=profiles();refresh_profile_links();
                    profile_choice_=0;status_="Profile deleted";
                } else {
                    if(profile_edit_.id) update_profile(file,profile_edit_);
                    else profile_edit_=create_profile(file,profile_edit_);
                    profiles_=profiles();refresh_profile_links();
                    for(std::size_t i=0;i<profiles_.size();++i) if(profiles_[i].id==profile_edit_.id) profile_choice_=i+1;
                    status_="Profile saved";
                }
                profile_editing_=profile_deleting_=false;ui.reset_focus();return Result::none;
            }catch(const std::exception& e){status_=e.what();}
        }
        if(ui.button("profile-edit-cancel",{x+half+8,bottom,half,26},"Cancel")) {
            profile_editing_=profile_deleting_=false;status_.clear();ui.reset_focus();return Result::none;
        }
        retro::fit_text(ui,{x,bottom-30,w,22},status_,ui.colors().accent);
        return Result::none;
    }
    if(seat) ui.text(x,y,"Player "+std::to_string(profile_seat_+1)+" currently: "+seat->name+
        (seat->profile_id?" (saved profile)":" (guest)"),ui.colors().accent);
    else ui.text(x,y,"Select a profile to edit or delete.",ui.colors().accent);
    std::vector<std::string> names{seat?"Guest - no personal statistics":"No profile selected"};
    for(const auto& p:profiles_) {
        std::string label=p.name+" (#"+std::to_string(p.id)+") - "+colors[p.color]+", "+shapes[p.shape];
        if(seat&&p.id==seat->profile_id) label+=" [current]";
        names.push_back(std::move(label));
    }
    (void)ui.list("human-profile-choice",{x,y+22,w,std::max(70.0F,r.h-208)},names,profile_choice_,profile_offset_);
    const HumanProfile* selected=profile_choice_?&profiles_.at(profile_choice_-1):nullptr;
    const float actions=bottom-72;
    if(ui.button("human-profile-create",{x,actions,third,28},"Create",!directory_.empty())) {
        profile_edit_=seat?HumanProfile{0,seat->name,seat->color,seat->shape}:HumanProfile{};
        profile_editing_=true;status_.clear();ui.reset_focus();return Result::none;
    }
    if(ui.button("human-profile-update",{x+third+8,actions,third,28},"Edit / rename",selected&&!directory_.empty())) {
        profile_edit_=*selected;profile_editing_=true;status_.clear();ui.reset_focus();return Result::none;
    }
    if(ui.button("human-profile-delete",{x+2*(third+8),actions,third,28},"Delete",selected&&!directory_.empty())) {
        profile_edit_=*selected;profile_deleting_=true;status_.clear();ui.reset_focus();return Result::none;
    }
    retro::fit_text(ui,{x,bottom-34,w,22},status_,ui.colors().accent);
    if(seat&&ui.button("human-profile-select",{x,bottom,half,26},selected?"Use "+selected->name:"Use guest")) {
        try {
            if(selected) apply(*selected);
            else seat->profile_id=0;
            return finish();
        }catch(const std::exception& e){status_=e.what();}
    }
    if(ui.button("human-profile-back",{seat?x+half+8:x,bottom,seat?half:w,26},profile_manager_?"Close":"Back")) return finish();
    return Result::none;
}
NewGameScreen::Result NewGameScreen::main(Ui& ui,SDL_FRect r) {
    ui.fill(r,ui.colors().surface);ui.outline(r,ui.colors().accent);
    ui.fill({r.x+1,r.y+1,r.w-2,24},ui.colors().control);
    ui.text_scaled(r.x+(r.w-8*12.0F)/2,r.y+5,"NEW GAME",ui.colors().accent,1.5F);
    ui.fill({r.x+1,r.y+25,r.w-2,1},ui.colors().border);
    const float x=r.x+12,w=r.w-24,y=r.y+30;
    ui.text(x,y+7,"Board:");
    (void)ui.cycle("setup-board",{x+64,y,w*0.32F,24},{"USA - Classic","UK - Classic"},draft_.lineup.board);
    ui.text(x+w*0.58F,y+7,"Players:");
    auto count=draft_.lineup.count-2;
    if(ui.cycle("setup-count",{x+w*0.76F,y,w*0.24F,24},{"2","3","4","5","6"},count)) draft_.lineup.count=count+2;
    const float top=y+31,head=18, row=26;
    const float name=w*0.29F,control=w*0.15F,persona=w*0.33F,color=w*0.12F,shape=w-name-control-persona-color;
    const std::array<float,5> cols{x,x+name,x+name+control,x+name+control+persona,x+name+control+persona+color};
    const std::array<float,5> widths{name,control,persona,color,shape};
    const std::array<const char*,5> labels{"Player name","Control","AI Type","Color","Token"};
    for(std::size_t j=0;j<cols.size();++j) ui.text(cols[j]+3,top,labels[j],ui.colors().accent);
    for(std::size_t i=0;i<draft_.lineup.count;++i) {
        auto& s=draft_.lineup.seats[i];
        const float yy=top+head+static_cast<float>(i)*row;
        const auto id="seat-"+std::to_string(i);
        const auto rect=[&](std::size_t c){return SDL_FRect{cols[c]+1,yy,widths[c]-3,24};};
        auto nr=rect(0);const float badge=s.control==0?58.0F:24.0F;nr.w-=badge+2;
        if(s.control==0&&s.profile_id) {
            if(ui.button(id+"-name",nr,s.name,true,"Saved profile: "+s.name+"; click to choose or edit")) {
                begin_profile_selection(i);ui.reset_focus();return Result::none;
            }
        } else if(ui.entry(id+"-name",nr,s.name,24)) s.automatic_name=false;
        if(ui.button(id+"-profile",{nr.x+nr.w+2,nr.y,badge,nr.h},s.control==0?(s.profile_id?"Saved":"Guest"):"R",true,
            s.control==0?"Select, create, rename or delete a saved player profile":"Random unused AI name")) {
            if(s.control==0) {
                begin_profile_selection(i);ui.reset_focus();return Result::none;
            }
            s.name=random_ai_name(draft_.lineup,i);s.automatic_name=true;
        }
        if(ui.cycle(id+"-control",rect(1),controls,s.control)) {
            s.profile_id=0;
            if(s.control==1) {s.name=random_ai_name(draft_.lineup,i);s.automatic_name=true;}
            else s.automatic_name=false;
        }
        auto ai=rect(2);
        if(s.control==1) {
            // Reserve space for Edit only for the selected custom profile.
            if(s.personality==custom_type) ai.w-=68;
            (void)ui.dropdown(id+"-ai-type",ai,personalities,s.personality);
            if(s.personality==custom_type&&ai.w<rect(2).w&&
                ui.button(id+"-custom",{ai.x+ai.w+3,ai.y,65,ai.h},"Edit",true,"Configure the custom AI")) {
                begin_custom_ai(i);ui.reset_focus();return Result::none;
            }
        } else {
            ui.fill(ai,ui.colors().surface);ui.outline(ai);
            ui.text(ai.x+5,ai.y+8,"--",ui.colors().muted);
        }
        const auto old_color=s.color,old_shape=s.shape;
        if(ui.cycle(id+"-color",rect(3),colors,s.color)) swap_appearance(draft_.lineup,i,&SeatSetup::color,old_color);
        const auto tr=rect(4);
        if(ui.button(id+"-shape",tr,"",true,"Token: "+shapes[s.shape]+"; click to change")) {
            s.shape=(s.shape+1)%6;swap_appearance(draft_.lineup,i,&SeatSetup::shape,old_shape);
        }
        token(ui,{tr.x+(tr.w-14)/2,tr.y+2,14,20},i,false,draft_.appearance());
    }
    // Preset row stays at a fixed position as lineup grows or shrinks.
    const float preset_y=top+head+6*row+5;
    std::vector<std::string> names{"Local Default","Factory Default"};
    for(const auto& p:rule_presets()) names.emplace_back(p.name);
    for(const auto& p:presets_) names.push_back(p.name);
    const auto base_count=2+rule_presets().size();
    ui.text(x,preset_y+7,"Rule preset:");
    if(ui.button("setup-preset",{x+100,preset_y,w*0.36F,24},names.at(preset_index_)+"  >",true,"Choose a factory, local, built-in or named preset")) {
        preset_choice_=preset_index_;preset_offset_=0;page_=Page::choose_preset;ui.reset_focus();return Result::none;
    }
    const bool named=preset_index_>=base_count;
    const float buttons=x+100+w*0.36F+4,width=(x+w-buttons-8)/3;
    const auto open_preset=[&](Page page) {page_=page;status_.clear();preset_name_=named?presets_[preset_index_-base_count].name:"";ui.reset_focus();};
    if(ui.button("save-preset",{buttons,preset_y,width,24},"Save",!directory_.empty())) {open_preset(Page::save_preset);return Result::none;}
    if(ui.button("rename-preset",{buttons+width+4,preset_y,width,24},"Rename",named)) {open_preset(Page::rename_preset);return Result::none;}
    if(ui.button("delete-preset",{buttons+2*(width+4),preset_y,width,24},"Delete",named)) {open_preset(Page::delete_preset);return Result::none;}
    const float category_y=preset_y+33;
    const float bw=(w-12)/4;
    const std::array<const char*,8> short_labels{"General &","Property &","Jail &","Cards &","Game Length &","Special","Advanced Game","Restore Factory"};
    const std::array<const char*,8> second{"Economic","Construction","Trading","Decks","Victory","Rules","Controls","Defaults"};
    for(std::size_t i=0;i<8;++i) {
        const SDL_FRect b{x+static_cast<float>(i%4)*(bw+4),category_y+static_cast<float>(i/4)*33,bw,30};
        if(ui.button("category-"+std::to_string(i),b,"",true,i<7?categories[i]:"Restore every category to factory rules")) {
            if(i<7) {select_category(static_cast<C>(i));ui.reset_focus();return Result::none;}
            draft_.rules={};draft_.initial_overrides={};reset_loaded_custom();preset_index_=1;status_="Factory rules restored";
        }
        fit_text(ui,{b.x+2,b.y+2,b.w-4,12},short_labels[i],ui.colors().ink,true);
        fit_text(ui,{b.x+2,b.y+15,b.w-4,12},second[i],ui.colors().ink,true);
    }
    const float bottom=r.y+r.h-32;
    if(ui.button("save-all-default",{x,bottom,w*0.32F,24},"Save All as Default")) {
        try {save_defaults(draft_.rules);status_="Local defaults saved";}catch(const std::exception& e){status_=e.what();}
    }
    if(ui.button("import-preset",{x+w*0.33F,bottom,w*0.16F,24},"Import",!directory_.empty())) {
        page_=Page::import_preset;preset_name_.clear();status_.clear();ui.reset_focus();return Result::none;
    }
    if(ui.button("setup-cancel",{x+w*0.50F,bottom,w*0.20F,24},"Cancel")) return Result::cancel;
    const SDL_FRect start{x+w*0.72F,bottom,w*0.28F,24};
    const bool begin=ui.button("setup-start",start,"");
    ui.fill({start.x+2,start.y+2,start.w-4,start.h-4},{205,233,213,255});
    fit_text(ui,{start.x+4,start.y+2,start.w-8,start.h-4},"START GAME",ui.colors().ink,true);
    if(begin) {
        try {
            pending_game_=draft_.build();
            if(draft_.rules.cheating_enabled) {page_=Page::cheat_disclosure;cheat_help_offset_=0;ui.reset_focus();return Result::none;}
            return Result::start;
        }
        catch(const std::exception& e){status_=e.what();}
    }
    const auto summary=status_.empty()&&draft_.rules.cheating_enabled?
        "Rent evasion enabled: payment delays can be challenged by the owner. Up to "+std::to_string(draft_.rules.max_cheat_attempts)+" attempts per seat; at most one human.":status_;
    fit_text(ui,{x,category_y+67,w,std::max(13.0F,bottom-category_y-70)},summary,ui.colors().focus);
    return Result::none;
}
void NewGameScreen::begin_custom_ai(std::size_t seat) {
    custom_seat_=seat;custom_rank_=custom_offset_=0;
    custom_edit_=draft_.lineup.seats.at(seat).custom_profile;
    const auto& s=custom_edit_.settings;
    custom_values_={std::to_string(s.sell_willingness),std::to_string(s.observant),std::to_string(s.cheat_probability)};
    page_=Page::custom_ai;status_.clear();
}
void NewGameScreen::custom_ai(Ui& ui,SDL_FRect r) {
    ui.dialog(r,"CUSTOM AI - "+draft_.lineup.seats.at(custom_seat_).name);
    const float x=r.x+12,w=r.w-24,y=r.y+32,bottom=r.y+r.h-32;
    const float half=(w-12)/2,right=x+half+12;
    auto& p=custom_edit_.personality;
    auto& s=custom_edit_.settings;
    static const std::array<const char*,10> group_names{"Brown","Light blue","Pink","Orange","Red","Yellow","Green","Dark blue","Railroads","Utilities"};
    std::vector<std::string> labels;
    for(const auto group:p.preferences) labels.emplace_back(group_names.at(static_cast<std::size_t>(group)-1));
    ui.text(x,y,"Property preferences",ui.colors().accent);
    (void)ui.list("custom-ai-rank",{x,y+18,half,bottom-y-94},labels,custom_rank_,custom_offset_);
    const float rank_buttons=bottom-70,button_half=(half-4)/2;
    if(ui.button("custom-ai-rank-up",{x,rank_buttons,button_half,24},"Move up",custom_rank_>0)) {
        std::swap(p.preferences[custom_rank_],p.preferences[custom_rank_-1]);--custom_rank_;
    }
    if(ui.button("custom-ai-rank-down",{x+button_half+4,rank_buttons,button_half,24},"Move down",custom_rank_+1<p.preferences.size())) {
        std::swap(p.preferences[custom_rank_],p.preferences[custom_rank_+1]);++custom_rank_;
    }
    ui.text(x,rank_buttons+30,"Highest priority first",ui.colors().muted);
    ui.text(right,y,"Strategic level",ui.colors().accent);
    auto level=static_cast<std::size_t>(p.difficulty);
    if(ui.cycle("custom-ai-level",{right,y+18,half,24},difficulties,level,!s.stupid)) p.difficulty=static_cast<AiDifficulty>(level);
    (void)ui.checkbox("custom-ai-stupid",{right,y+49,half,20},"Stupid behavior",s.stupid);
    (void)ui.checkbox("custom-ai-never-sell",{right,y+75,half,20},"Never sell",s.never_sell);
    (void)ui.checkbox("custom-ai-unmortgage",{right,y+101,half,20},"Auto-unmortgage",s.unmortgage);
    static constexpr std::string_view sale_hint="Sale willingness: lower requires more compensation; 0 refuses cash-only sales.";
    static constexpr std::string_view sale_explanation="Lower values require greater compensation. At 100, normal strategic considerations apply. At 0, the AI refuses cash-only sales but may still exchange properties. Ignored in Stupid mode.";
    static const std::array<const char*,3> fields{"Sale willingness (0-100)","Observance (0-99)","Cheating chance (0-100)"};
    for(std::size_t i=0;i<fields.size();++i) {
        const float yy=y+130+static_cast<float>(i)*43;
        ui.text(right,yy,fields[i],ui.colors().accent);
        (void)ui.entry("custom-ai-value-"+std::to_string(i),{right,yy+15,half,23},custom_values_[i],3,
            i==0?sale_hint:std::string_view{});
    }
    const bool sale_help=ui.hovered({right,y+130,half,38})||ui.has_focus("custom-ai-value-0");
    const std::string_view explanation=sale_help?sale_explanation:
        "Cheating traits apply only when enabled. Luck is a separate game control.";
    fit_text(ui,{right,y+263,half,std::max(14.0F,bottom-y-267)},
        status_.empty()?explanation:std::string_view(status_),ui.colors().muted);
    const float third=(w-8)/3;
    if(ui.button("custom-ai-ok",{x,bottom,third,24},"OK")) {
        try {
            auto candidate=custom_edit_;
            candidate.settings.sell_willingness=number<std::uint32_t>(custom_values_[0]);
            candidate.settings.observant=number<std::uint32_t>(custom_values_[1]);
            candidate.settings.cheat_probability=number<std::uint32_t>(custom_values_[2]);
            validate_ai_profile(candidate);
            draft_.lineup.seats.at(custom_seat_).custom_profile=std::move(candidate);
            page_=Page::main;status_.clear();ui.reset_focus();
        } catch(const std::exception& e) {status_=e.what();}
    }
    if(ui.button("custom-ai-reset",{x+third+4,bottom,third,24},"Reset")) {
        custom_edit_=make_predefined_ai_profile("custom");
        custom_values_={"100","0","0"};custom_rank_=custom_offset_=0;status_.clear();ui.reset_focus();
    }
    if(ui.button("custom-ai-cancel",{x+2*(third+4),bottom,third,24},"Cancel")) {
        page_=Page::main;status_.clear();ui.reset_focus();
    }
}
void NewGameScreen::initial_controls(Ui& ui,SDL_FRect r) {
    ui.dialog(r,"INITIAL ADVANCED PLAYER SETTINGS");
    const float x=r.x+12,w=r.w-24,y=r.y+32,bottom=r.y+r.h-32;
    std::vector<std::string> names;
    for(std::size_t i=0;i<draft_.lineup.count;++i) names.push_back(draft_.lineup.seats[i].name);
    (void)ui.cycle("initial-seat",{x,y,w,26},names,initial_seat_);
    static const std::array<std::string,11> fields{"Starting cash (after deed deal)","Starting space (0-39)","First movement throw (e.g. 3+4)",
        "Luck (-100 to 100)","Never sell (0/1)","Sell willingness (0-100)","Observant (0-99)","Cheat probability (0-100)",
        "Remaining cheat attempts","Stupid policy (0/1)","Auto-unmortgage (0/1)"};
    auto& values=initial_edit_[initial_seat_];
    std::vector<std::string> labels;
    for(std::size_t i=0;i<fields.size();++i) labels.push_back(fields[i]+" : "+(values[i].empty()?"Default":values[i]));
    const float edit_y=bottom-100;
    (void)ui.list("initial-fields",{x,y+34,w,edit_y-y-42},labels,initial_field_,initial_offset_);
    ui.text(x,edit_y,fields[initial_field_],ui.colors().accent);
    if(initial_field_==1) {
        const auto board=draft_.lineup.board==0?make_us_board():make_uk_board();
        std::vector<std::string> spaces{"Default (GO)"};
        for(const auto& space:board.spaces()) spaces.push_back(space.name);
        std::size_t choice=values[1].empty()?0:number<std::size_t>(values[1])+1;
        if(ui.cycle("initial-location",{x,edit_y+18,w,26},spaces,choice))
            values[1]=choice?std::to_string(choice-1):"";
    } else (void)ui.entry("initial-value",{x,edit_y+18,w,26},values[initial_field_],24);
    fit_text(ui,{x,edit_y+48,w,42},status_.empty()?"Blank = default. Changes apply only to this new game and are audited.":status_,ui.colors().focus);
    const float third=(w-8)/3;
    if(ui.button("initial-ok",{x,bottom,third,24},"OK")) {
        try {
            auto candidate=draft_;copy_category(candidate.rules,category_rules_,C::advanced);
            candidate.initial_overrides=initial_edit_;
            (void)candidate.build();
            category_overrides_=initial_edit_;page_=Page::category;status_="Player settings staged";ui.reset_focus();
        } catch(const std::exception& e) {status_=e.what();}
    }
    if(ui.button("initial-clear",{x+third+4,bottom,third,24},"Reset player")) {values={};status_.clear();}
    if(ui.button("initial-cancel",{x+2*(third+4),bottom,third,24},"Cancel")) {page_=Page::category;status_.clear();ui.reset_focus();}
}
void NewGameScreen::category(Ui& ui,SDL_FRect r) {
    ui.dialog(r,categories[static_cast<std::size_t>(category_)]);
    const float x=r.x+12,y=r.y+31,w=r.w-24;
    const float edit_y=r.y+r.h-122,button_y=r.y+r.h-32;
    std::vector<std::string> rows;
    for(auto i:category_fields_) {
        const auto& f=rule_fields()[i];rows.push_back(f.label+" : "+f.get(category_rules_));
    }
    const auto old=field_index_;
    if(ui.list("rule-list",{x,y,w,category_==C::advanced?64.0F:edit_y-y-8},rows,field_index_,field_offset_)) {
        const auto next=field_index_;field_index_=old;
        if(apply_field()) {field_index_=next;refresh_value();}
    }
    if(category_==C::advanced && ui.button("configure-initial-seats",{x,y+76,w,28},"Configure individual players",category_rules_.advanced_controls_enabled)) {
        if(apply_field()) {initial_edit_=category_overrides_;initial_seat_=initial_field_=initial_offset_=0;page_=Page::initial_controls;status_.clear();ui.reset_focus();return;}
    }
    const auto& f=rule_fields()[category_fields_[field_index_]];
    fit_text(ui,{x,edit_y,w,15},f.label,ui.colors().accent);
    if(f.choices.empty()) {
        (void)ui.entry("rule-value",{x,edit_y+18,w*0.65F,26},value_,24);
        if(ui.button("apply-rule",{x+w*0.67F,edit_y+18,w*0.33F,26},"Apply Value")) (void)apply_field();
    } else {
        auto choices=f.choices;
        if(f.deck_edition&&category_custom_[static_cast<std::size_t>(*f.deck_edition)].empty())
            std::erase(choices,"Custom");
        const auto i=std::find(choices.begin(),choices.end(),value_);
        auto selected=i==choices.end()?0U:static_cast<std::size_t>(i-choices.begin());
        if(ui.cycle("rule-choice",{x,edit_y+18,w,26},choices,selected)) {
            const auto previous=value_;value_=choices[selected];
            if(!apply_field()) value_=previous;
        }
    }
    std::string help=status_;
    if(help.empty()&&category_==C::special&&category_rules_.cheating_enabled)
        help="Rent evasion enabled; delayed payment can be challenged by the owner. At most one human seat.";
    if(help.empty()&&category_==C::special) help="Luck is authorized via Advanced Game Controls; per-player luck editing is separate.";
    if(help.empty()&&category_==C::advanced)
        help="Advanced controls permit explicit game-state edits and audit logging.";
    fit_text(ui,{x,edit_y+47,w,34},help,ui.colors().focus);
    const float bw=(w-12)/4;
    if(ui.button("rule-ok",{x,button_y,bw,24},"OK")) {
        if(apply_field()) try {
            auto candidate=draft_.rules;copy_category(candidate,category_rules_,category_);validate_rule_values(candidate);
            draft_.rules=std::move(candidate);
            if(category_==C::cards) loaded_custom_=category_custom_;
            if(category_==C::advanced) draft_.initial_overrides=category_rules_.advanced_controls_enabled?category_overrides_:std::array<InitialOverrides,6>{};
            page_=Page::main;ui.reset_focus();status_="Rules updated";
        }catch(const std::exception& e){status_=e.what();}
    }
    if(ui.button("rule-cancel",{x+bw+4,button_y,bw,24},"Cancel")) {page_=Page::main;ui.reset_focus();status_.clear();}
    if(ui.button("rule-restore",{x+2*(bw+4),button_y,bw,24},"Restore Defaults")) {
        copy_category(category_rules_,SetupRules{},category_);
        if(category_==C::cards) category_custom_={};
        if(category_==C::advanced) category_overrides_={};
        refresh_value();status_="Factory defaults for this category restored";
    }
    if(ui.button("rule-save-default",{x+3*(bw+4),button_y,bw,24},"Save as Default")) {
        if(apply_field()) try {
            auto updated=local_defaults_;copy_category(updated,category_rules_,category_);save_defaults(updated);
            status_="Only this category saved as local default";
        }catch(const std::exception& e){status_=e.what();}
    }
}
void NewGameScreen::pick_preset(Ui& ui,SDL_FRect r) {
    ui.dialog(r,"Choose rule preset");
    const float x=r.x+12,y=r.y+31,w=r.w-24,button_y=r.y+r.h-32;
    std::vector<std::string> names{"Local Default","Factory Default"};
    for(const auto& p:rule_presets()) names.emplace_back(p.name);
    for(const auto& p:presets_) names.push_back(p.name);
    (void)ui.list("preset-list",{x,y,w,button_y-y-8},names,preset_choice_,preset_offset_);
    if(ui.button("preset-pick-cancel",{x,button_y,w*0.45F,24},"Cancel")) {page_=Page::main;ui.reset_focus();return;}
    if(ui.button("preset-pick-use",{x+w*0.52F,button_y,w*0.48F,24},"Use Preset")) {
        const auto base_count=2+rule_presets().size();preset_index_=preset_choice_;
        if(preset_index_==0) draft_.rules=local_defaults_;
        else if(preset_index_==1) draft_.rules={};
        else if(preset_index_<base_count) draft_.rules=make_rule_preset(rule_presets()[preset_index_-2].id).rules;
        else draft_.rules=presets_[preset_index_-base_count].rules;
        reset_loaded_custom();page_=Page::main;status_="Preset loaded";ui.reset_focus();
    }
}
void NewGameScreen::preset_dialog(Ui& ui,SDL_FRect r) {
    const auto base_count=2+rule_presets().size();
    const bool named=preset_index_>=base_count&&preset_index_-base_count<presets_.size();
    ui.dialog(r,page_==Page::save_preset?"Save named preset":page_==Page::rename_preset?"Rename preset":page_==Page::import_preset?"Import rule configuration":"Delete preset");
    const float x=r.x+16,y=r.y+50,w=r.w-32;
    if(page_==Page::delete_preset) fit_text(ui,{x,y,w,48},"Delete saved preset "+preset_name_+"? Active rules are unchanged.",ui.colors().ink);
    else {ui.text(x,y,page_==Page::import_preset?"Path to native rule configuration:":"Preset name:");(void)ui.entry("preset-name",{x,y+20,w,28},preset_name_,page_==Page::import_preset?1024U:48U);}
    fit_text(ui,{x,y+65,w,40},status_,ui.colors().focus);
    if(ui.button("preset-cancel",{x,r.y+r.h-36,w*0.45F,26},"Cancel")) {page_=Page::main;ui.reset_focus();status_.clear();return;}
    if(ui.button("preset-confirm",{x+w*0.52F,r.y+r.h-36,w*0.48F,26},page_==Page::delete_preset?"Delete":"Save")) {
        try {
            if(page_==Page::import_preset) {
                auto imported=load_rule_configuration(std::filesystem::path(preset_name_));
                const auto path=preset_path(directory_,imported.name);
                if(std::filesystem::exists(path)) throw std::runtime_error("That preset name already exists");
                std::filesystem::create_directories(path.parent_path());save_rule_configuration(imported,path);
                draft_.rules=imported.rules;reset_loaded_custom();preset_name_=imported.name;
            } else {
            const auto path=preset_path(directory_,preset_name_);
            if(page_==Page::delete_preset) {
                if(!named||!std::filesystem::remove(preset_path(directory_,presets_[preset_index_-base_count].name))) throw std::runtime_error("Preset not found");
            } else {
                const bool renaming=page_==Page::rename_preset;
                const auto old=renaming?preset_path(directory_,presets_.at(preset_index_-base_count).name):std::filesystem::path{};
                const bool updating=page_==Page::save_preset&&named&&path==preset_path(directory_,presets_[preset_index_-base_count].name);
                if(std::filesystem::exists(path)&&path!=old&&!updating) throw std::runtime_error("That preset name already exists");
                std::filesystem::create_directories(path.parent_path());
                save_rule_configuration({preset_name_,renaming?presets_.at(preset_index_-base_count).rules:draft_.rules},path);
                if(renaming&&old!=path) std::filesystem::remove(old);
            }
            }
            refresh_presets();preset_index_=0;
            if(page_!=Page::delete_preset) {
                const auto i=std::find_if(presets_.begin(),presets_.end(),[&](const auto& p){return p.name==preset_name_;});
                if(i!=presets_.end()) preset_index_=base_count+static_cast<std::size_t>(i-presets_.begin());
            }
            page_=Page::main;ui.reset_focus();status_="Preset updated";
        }catch(const std::exception& e){status_=e.what();}
    }
}
} // namespace retro
