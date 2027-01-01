#pragma once
#include "board_view.hpp"
#include "property_game/rule_configuration.hpp"
#include <filesystem>
#include <cstdint>
#include <functional>
#include <array>

namespace retro {
enum class RuleCategory { economics, property, jail_trade, cards, length, special, advanced, count };
struct RuleField {
    property_game::RuleId id;
    RuleCategory category;
    std::string label;
    std::vector<std::string> choices;
    std::function<std::string(const property_game::SetupRules&)> get;
    std::function<void(property_game::SetupRules&,std::string_view)> set;
    std::function<void(property_game::SetupRules&,const property_game::SetupRules&)> copy;
    std::optional<property_game::DeckKind> deck_edition{};
};
const std::vector<RuleField>& rule_fields();
std::vector<std::string> rent_evasion_help(std::uint64_t attempts);
std::vector<std::string> current_rule_overview(const property_game::SetupRules& rules);
void copy_category(property_game::SetupRules& to,const property_game::SetupRules& from,RuleCategory category);
struct SeatSetup {
    std::string name;
    std::size_t control{},personality{},color{},shape{};
    std::uint64_t profile_id{};
    bool automatic_name{};
    property_game::AiProfile custom_profile{property_game::make_predefined_ai_profile("custom")};
    bool operator==(const SeatSetup&) const=default;
};
struct Lineup {
    std::size_t board{},count{2};
    std::array<SeatSetup,6> seats;
    bool operator==(const Lineup&) const=default;
};
Lineup factory_lineup();
struct HumanProfile {
    std::uint64_t id{};
    std::string name;
    std::size_t color{},shape{};
    bool operator==(const HumanProfile&) const=default;
};
std::vector<HumanProfile> load_profiles(const std::filesystem::path& file);
void save_profiles(const std::vector<HumanProfile>& profiles,const std::filesystem::path& file);
HumanProfile create_profile(const std::filesystem::path& file,HumanProfile profile);
void update_profile(const std::filesystem::path& file,const HumanProfile& profile);
void delete_profile(const std::filesystem::path& file,std::uint64_t id);
std::string random_ai_name(const Lineup& lineup,std::size_t seat);
// Empty entries inherit the selected rules/personality. Overrides are per game,
// never saved into the ordinary lineup or rule presets.
using InitialOverrides = std::array<std::string,11>;
struct NewGameDraft {
    Lineup lineup{factory_lineup()};
    property_game::SetupRules rules;
    std::array<InitialOverrides,6> initial_overrides{};
    [[nodiscard]] property_game::GameState build(std::uint64_t seed=property_game::new_game_seed()) const;
    [[nodiscard]] Appearance appearance() const;
};
Lineup load_lineup(const std::filesystem::path& file);
void save_lineup(const Lineup& lineup,const std::filesystem::path& file);

class NewGameScreen {
public:
    enum class Result { none,start,cancel };
    explicit NewGameScreen(std::filesystem::path directory={});
    void open();
    void open_profiles();
    Result draw(Ui& ui,Canvas canvas);
    bool cancel_page(Ui& ui);
    [[nodiscard]] const NewGameDraft& draft() const {return draft_;}
    [[nodiscard]] std::vector<HumanProfile> profiles() const;
    [[nodiscard]] const std::string& status() const {return status_;}
    [[nodiscard]] property_game::GameState create_game();
    void remember();
private:
    void refresh_presets();
    void reset_loaded_custom();
    void save_defaults(const property_game::SetupRules& rules);
    void select_category(RuleCategory category);
    bool apply_field();
    void refresh_value();
    Result main(Ui& ui,SDL_FRect area);
    Result disclose_cheating(Ui& ui,SDL_FRect area);
    void category(Ui& ui,SDL_FRect area);
    void initial_controls(Ui& ui,SDL_FRect area);
    void custom_ai(Ui& ui,SDL_FRect area);
    void begin_custom_ai(std::size_t seat);
    void preset_dialog(Ui& ui,SDL_FRect area);
    void pick_preset(Ui& ui,SDL_FRect area);
    Result pick_profile(Ui& ui,SDL_FRect area);
    void begin_profile_selection(std::size_t seat);
    void refresh_profile_links();
    std::size_t profile_seat_{},profile_choice_{},profile_offset_{};
    bool profile_manager_{},profile_editing_{},profile_deleting_{};
    HumanProfile profile_edit_;
    std::vector<HumanProfile> profiles_;
    enum class Page { main, category, save_preset, rename_preset, delete_preset, import_preset, choose_preset, cheat_disclosure, choose_profile, initial_controls, custom_ai };
    std::filesystem::path directory_;
    NewGameDraft draft_;
    property_game::SetupRules local_defaults_, category_rules_;
    // Dormant custom definitions belong to the setup editor, not to built-in
    // engine DeckSetup values, which must never contain custom rows.
    std::array<std::vector<property_game::CardDefinition>,2> loaded_custom_,category_custom_;
    std::size_t custom_seat_{},custom_rank_{},custom_offset_{};
    property_game::AiProfile custom_edit_;
    std::array<std::string,3> custom_values_;
    Lineup remembered_{factory_lineup()};
    std::vector<property_game::RuleConfiguration> presets_;
    std::vector<std::size_t> category_fields_;
    std::array<InitialOverrides,6> category_overrides_,initial_edit_;
    std::size_t initial_seat_{},initial_field_{},initial_offset_{};
    RuleCategory category_{};
    Page page_{Page::main};
    std::size_t preset_index_{},preset_choice_{},preset_offset_{},field_index_{},field_offset_{},cheat_help_offset_{};
    std::string value_,status_,preset_name_;
    std::optional<property_game::GameState> pending_game_;
};
} // namespace retro
