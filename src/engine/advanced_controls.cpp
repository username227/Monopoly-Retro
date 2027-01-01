#include "property_game/game_state.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace property_game {
namespace {
std::string value(bool v) { return v ? "true" : "false"; }
std::string value(LuckDirection direction) {
    switch (direction) {
    case LuckDirection::normal: return "normal";
    case LuckDirection::lucky: return "lucky";
    case LuckDirection::unlucky: return "unlucky";
    }
    throw std::invalid_argument("Invalid luck direction");
}
std::string value(AiDifficulty difficulty) {
    switch(difficulty) {
    case AiDifficulty::easy: return "Easy";
    case AiDifficulty::normal: return "Normal";
    case AiDifficulty::hard: return "Hard";
    }
    throw std::invalid_argument("Invalid AI difficulty");
}
template<class T> std::string value(T v) {
    if constexpr (std::is_enum_v<T>) return std::to_string(static_cast<std::uint32_t>(v));
    else return std::to_string(v);
}
template<class T> std::string value(const std::optional<T>& v) {
    return v ? value(*v) : "none";
}
std::string roll_value(const std::optional<DiceRoll>& roll) {
    return roll ? std::to_string(roll->first) + "+" + std::to_string(roll->second) : "none";
}
std::string controller_value(const PlayerSetup& p) {
    switch (p.controller) {
    case ControllerKind::human: return "human";
    case ControllerKind::random_ai: return "random AI";
    case ControllerKind::predefined_ai: return "predefined AI: " + p.personality_id.value_or("");
    }
    throw std::invalid_argument("Invalid controller");
}
std::string_view intervention_name(StalemateKind kind) {
    switch (kind) {
    case StalemateKind::property_and_cash: return "property_and_cash";
    case StalemateKind::cash_and_buildings: return "cash_and_buildings";
    }
    throw std::invalid_argument("Invalid stalemate kind");
}
Money ninety_percent(Money amount) {
    return (amount / 100) * 90 + (amount % 100) * 90 / 100;
}
bool blank(const std::string& s) {
    return s.empty() || std::all_of(s.begin(), s.end(), [](char ch) {
        return std::isspace(static_cast<unsigned char>(ch)) != 0;
    });
}
}

void GameState::require_advanced_boundary(bool allow_finished, bool allow_initial) const {
    if (!rules_.advanced_controls_enabled)
        throw std::logic_error("Advanced Game Controls were not enabled at setup");
    if (phase_ != TurnPhase::awaiting_roll && !(allow_finished && phase_ == TurnPhase::finished) &&
        !(allow_initial && phase_ == TurnPhase::awaiting_start_order && order_rolls_.empty() && order_candidates_.size()==players_.size()))
        throw std::logic_error("Advanced controls require a safe pre-roll boundary");
}

void GameState::audit(AuditKind kind, std::optional<PlayerId> id, std::string field,
                      std::string before, std::string after) {
    if (audit_history_.size() == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Audit sequence exhausted");
    diagnose((id ? "player=" + value(*id) + " " : "") + field + ": " + before + " -> " + after);
    audit_history_.push_back({static_cast<std::uint64_t>(audit_history_.size()) + 1,
        completed_moves_, kind, current_player_, id, std::move(field), std::move(before), std::move(after)});
}
void GameState::diagnose(std::string message) {
    if (!rules_.diagnostic_log_enabled) return;
    // Keep a bounded, append-only capture so export cursors stay valid and
    // optional diagnostics cannot consume the entire native save budget.
    if(diagnostic_events_.size()>=diagnostic_capture_limit) return;
    if(diagnostic_events_.size()==diagnostic_capture_limit-1)
        message=diagnostic_limit_notice;
    else if(message.size()>diagnostic_message_limit) {
        message.resize(diagnostic_message_limit-3);
        message+="...";
    }
    diagnostic_events_.push_back({completed_moves_, std::move(message)});
}
DiagnosticWriteResult GameState::append_diagnostics(const std::filesystem::path& file, std::size_t cursor) const {
    if (cursor > diagnostic_events_.size()) return {cursor, "Invalid diagnostic cursor"};
    if (cursor == diagnostic_events_.size()) return {cursor, {}};
    std::ofstream out(file, std::ios::app);
    if (!out) return {cursor, "Could not open diagnostic log"};
    for (; cursor < diagnostic_events_.size(); ++cursor) {
        const auto& event = diagnostic_events_[cursor];
        const auto timestamp = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        out << timestamp << " game=" << initial_seed_ << " event=" << cursor + 1
            << " move=" << event.completed_moves << ' ' << event.message << '\n';
        out.flush();
        if (!out) return {cursor, "Could not append diagnostic log"};
    }
    return {cursor, {}};
}

void GameState::advanced_set_cash(PlayerId id, Money cash) {
    require_advanced_boundary(false,true);
    if (cash < 0 || !player(id).active) throw std::invalid_argument("Invalid cash adjustment");
    auto next = *this;
    auto& p = next.mutable_player(id);
    if (p.cash == cash) return;
    if (next.phase_==TurnPhase::awaiting_start_order && next.bank_.cash_reserve) {
        // Initial cash overrides redistribute the configured finite supply.
        const auto reserve=checked_subtract(*next.bank_.cash_reserve,checked_subtract(cash,p.cash));
        if(reserve<0) throw std::logic_error("Insufficient bank supply for starting cash");
        next.bank_.cash_reserve=reserve;
    } else if (next.rules_.bank_budget) {
        // An explicit cash edit is a budget adjustment, not an ordinary bank payout.
        const auto old = *next.rules_.bank_budget;
        const auto budget = checked_add(old, checked_subtract(cash, p.cash));
        next.rules_.bank_budget = budget;
        next.audit(AuditKind::advanced_edit, {}, "bank_budget", value(old), value(budget));
    }
    next.audit(AuditKind::advanced_edit, id, "cash", value(p.cash), value(cash));
    p.cash = cash;
    *this = std::move(next);
}
void GameState::advanced_relocate(PlayerId id, SpaceId space) {
    require_advanced_boundary(false,true);
    (void)board_.by_id(space);
    auto next = *this;
    auto& p = next.mutable_player(id);
    if (!p.active) throw std::invalid_argument("Inactive player");
    if (p.location != space)
        next.audit(AuditKind::advanced_edit, id, "location", value(p.location), value(space));
    if (p.jailed)
        next.audit(AuditKind::advanced_edit, id, "jailed", "true", "false");
    if (p.failed_jail_rolls)
        next.audit(AuditKind::advanced_edit, id, "failed_jail_rolls", value(p.failed_jail_rolls), "0");
    p.location = space;
    p.jailed = false; // relocation to jail means Just Visiting
    p.failed_jail_rolls = 0;
    *this = std::move(next);
}
void GameState::substitute_controller(PlayerId id, ControllerKind kind, AiDifficulty difficulty) {
    if (phase_ != TurnPhase::awaiting_roll) throw std::logic_error("Controller substitution requires a safe pre-roll boundary");
    const auto& seat=player(id);
    if (!seat.active || (kind!=ControllerKind::human && kind!=ControllerKind::random_ai) ||
        (seat.setup.controller==ControllerKind::human)==(kind==ControllerKind::human) ||
        static_cast<unsigned>(difficulty)>static_cast<unsigned>(AiDifficulty::hard))
        throw std::invalid_argument("Invalid controller substitution");
    auto next=*this;
    auto& p=next.mutable_player(id);
    const auto before=controller_value(p.setup);
    const auto old=p.advanced;
    p.setup.controller=kind;p.setup.personality_id.reset();p.setup.profile.reset();
    p.setup.random_difficulty=difficulty;
    next.initialize_personality(p);
    if (kind==ControllerKind::human) p.advanced={};
    p.advanced.cheats_left=old.cheats_left;
    if (rules_.advanced_controls_enabled) {
        p.advanced.luck_direction=old.luck_direction;
        p.advanced.luck_probability=old.luck_probability;
        p.advanced.luck_candidates=old.luck_candidates;
        p.advanced.luck_activations_remaining=old.luck_activations_remaining;
    }
    if (rules_.cheating_enabled && std::count_if(next.players_.begin(),next.players_.end(),
        [](const auto& s){return s.active && s.setup.controller==ControllerKind::human;})>1)
        throw std::logic_error("Cheating requires at most one human seat");
    if (victory_.kind==VictoryKind::none) p.controller_type_changed=true;
    next.audit(AuditKind::controller_substitution,id,"controller",before,controller_value(p.setup));
    *this=std::move(next);
}
void GameState::advanced_set_controller(PlayerId id, ControllerKind kind, std::optional<std::string> personality) {
    require_advanced_boundary();
    if (!player(id).active ||
        (kind != ControllerKind::human && kind != ControllerKind::random_ai && kind != ControllerKind::predefined_ai) ||
        (kind == ControllerKind::predefined_ai ? (!personality || blank(*personality)) : personality.has_value()))
        throw std::invalid_argument("Invalid controller selection");
    auto next = *this;
    auto& p = next.mutable_player(id);
    auto& setup = p.setup;
    const auto before = controller_value(setup);
    setup.controller = kind;
    setup.personality_id = std::move(personality);
    const auto after = controller_value(setup);
    if (before == after) return;
    if ((before=="human")!=(after=="human") && victory_.kind==VictoryKind::none) p.controller_type_changed=true;
    const auto old_settings=p.advanced;
    next.initialize_personality(p);
    auto desired=kind==ControllerKind::human ? AdvancedPlayerSettings{} : p.advanced;
    if (rules_.cheating_enabled) {
        if (std::count_if(next.players_.begin(), next.players_.end(),
            [](const auto& seat){ return seat.active && seat.setup.controller == ControllerKind::human; }) > 1)
            throw std::logic_error("Cheating requires at most one human seat");
        desired.cheats_left=old_settings.cheats_left; // never replenish on controller switches
    }
    p.advanced=old_settings;
    next.audit(AuditKind::advanced_edit, id, "controller", before, after);
    // Policy changes from switching profiles receive the same field-by-field
    // audit as explicit advanced settings changes.
    next.advanced_set_player_settings(id,desired);
    *this = std::move(next);
}
void GameState::advanced_set_ai_difficulty(PlayerId id,AiDifficulty difficulty) {
    require_advanced_boundary();
    const auto& seat=player(id);
    if(!seat.active || seat.setup.controller==ControllerKind::human || !seat.personality)
        throw std::invalid_argument("AI difficulty requires an active computer player");
    const auto desired=value(difficulty);
    if(seat.personality->difficulty==difficulty) return;
    auto next=*this;
    auto& p=next.mutable_player(id);
    next.audit(AuditKind::advanced_edit,id,"ai_difficulty",value(p.personality->difficulty),desired);
    p.personality->difficulty=difficulty;
    *this=std::move(next);
}
void GameState::advanced_set_next_throw(PlayerId id, std::optional<DiceRoll> roll) {
    require_advanced_boundary(false,true);
    if (!player(id).active) throw std::invalid_argument("Inactive player");
    if (roll) validate_roll(*roll, rules_.dice_sides);
    auto next = *this;
    auto& p = next.mutable_player(id);
    if (p.next_throw != roll)
        next.audit(AuditKind::advanced_edit, id, "next_throw", roll_value(p.next_throw), roll_value(roll));
    p.next_throw = roll;
    *this = std::move(next);
}
void GameState::advanced_set_luck(PlayerId id, int luck) {
    require_advanced_boundary(false,true);
    if (luck < -100 || luck > 100 || !player(id).active)
        throw std::invalid_argument("Luck must be between -100 and 100 for an active player");
    auto next = *this;
    auto& settings = next.mutable_player(id).advanced;
    const auto before = signed_luck(settings);
    if (before == luck) return;
    settings.luck_direction = luck > 0 ? LuckDirection::lucky : luck < 0 ? LuckDirection::unlucky : LuckDirection::normal;
    settings.luck_probability = static_cast<std::uint32_t>(luck < 0 ? -luck : luck);
    next.audit(AuditKind::advanced_edit, id, "luck", value(before), value(luck));
    *this = std::move(next);
}
void GameState::advanced_set_player_settings(PlayerId id, const AdvancedPlayerSettings& settings) {
    require_advanced_boundary(false,true);
    if (!player(id).active || settings.sell_willingness > 100 || settings.luck_probability > 100 ||
        settings.observant > 99 ||
        (rules_.cheating_enabled && settings.cheats_left > player(id).advanced.cheats_left) || settings.cheat_probability > 100 || settings.colour > 0xffffffU ||
        settings.luck_candidates == 0 || settings.luck_candidates > 20 ||
        (settings.luck_direction != LuckDirection::normal && settings.luck_direction != LuckDirection::lucky &&
         settings.luck_direction != LuckDirection::unlucky))
        throw std::invalid_argument("Invalid player settings");
    auto next = *this;
    auto& old = next.mutable_player(id).advanced;
    const auto log = [&](const char* label, const auto& a, const auto& b) {
        if (a != b) next.audit(AuditKind::advanced_edit, id, label, value(a), value(b));
    };
#define LOG_SETTING(field) log(#field, old.field, settings.field)
    LOG_SETTING(never_sell); LOG_SETTING(sell_willingness); LOG_SETTING(luck_direction);
    LOG_SETTING(luck_probability); LOG_SETTING(luck_activations_remaining); LOG_SETTING(luck_candidates);
    LOG_SETTING(observant); LOG_SETTING(cheat_probability); LOG_SETTING(cheats_left);
    LOG_SETTING(colour); LOG_SETTING(stupid); LOG_SETTING(unmortgage);
#undef LOG_SETTING
    old = settings;
    *this = std::move(next);
}
void GameState::advanced_set_keep_going(bool enabled) {
    require_advanced_boundary(true);
    if (enabled && rules_.victory_mode != VictoryMode::last_survivor)
        throw std::logic_error("Solo continuation is only available in last-survivor games");
    if (rules_.continue_with_sole_survivor == enabled) return;
    auto next = *this;
    next.audit(AuditKind::advanced_edit, {}, "keep_going", value(rules_.continue_with_sole_survivor), value(enabled));
    next.rules_.continue_with_sole_survivor = enabled;
    if (victory_.kind == VictoryKind::winner) {
        if (enabled && phase_ == TurnPhase::finished) {
            next.current_player_ = victory_.winner;
            next.phase_ = TurnPhase::awaiting_roll;
        } else if (!enabled && phase_ == TurnPhase::awaiting_roll) {
            next.current_player_.reset();
            next.consecutive_doubles_ = 0;
            next.phase_ = TurnPhase::finished;
        }
    }
    *this = std::move(next);
}
void GameState::advanced_set_diagnostic_log(bool enabled) {
    require_advanced_boundary();
    if (rules_.diagnostic_log_enabled == enabled) return;
    auto next = *this;
    next.rules_.diagnostic_log_enabled = enabled;
    next.audit(AuditKind::advanced_edit, {}, "diagnostic_log", value(rules_.diagnostic_log_enabled), value(enabled));
    *this = std::move(next);
}

void GameState::return_deed_to_bank(SpaceId space) {
    auto& record = mutable_property(space);
    if (!record.development_costs.empty()) throw std::logic_error("Cannot return developed deed");
    if (record.mortgage_principal)
        record_property_amount(space, &PropertyLedger::mortgage_principal_written_off, *record.mortgage_principal);
    record_ownership(space, {}, 0, false);
    record = {};
}
void GameState::strip_development(PlayerId id, const std::vector<SpaceId>& spaces, bool refund) {
    std::vector<DevelopmentChange> changes;
    Money due = 0, odd = 0;
    for (const auto space : spaces) {
        const auto& units = property(space).development_costs;
        if (units.empty()) continue;
        changes.push_back({space, units, {}});
        if (refund) for (const auto& unit : units) {
            due = checked_add(due, unit.cost / 2);
            odd += unit.cost % 2;
            due = checked_add(due, odd / 2);
            odd %= 2;
        }
    }
    apply_development(make_development_plan(id, std::move(changes), 0, due, true), true);
}
void GameState::advanced_eliminate(PlayerId id, bool confirmed) {
    require_advanced_boundary();
    if (!confirmed || !player(id).active) throw std::logic_error("Elimination requires confirmation and active player");
    eliminate_at_boundary(id, true);
}

void GameState::resign(PlayerId id, bool confirmed) {
    require_current(id, TurnPhase::awaiting_roll);
    if (!confirmed) throw std::logic_error("Resignation requires confirmation");
    eliminate_at_boundary(id, false);
}

void GameState::eliminate_at_boundary(PlayerId id, bool advanced) {
    auto next = *this;
    auto& p = next.mutable_player(id);
    const auto log_edit = [&](std::string field, std::string before, std::string after) {
        if (advanced)
            next.audit(AuditKind::advanced_edit,id,std::move(field),std::move(before),std::move(after));
    };
    log_edit("active", "true", "false");
    if (!advanced) next.diagnose("Player resigned: " + value(id));
    const auto liquidation = next.plan_full_liquidation(id);
    for (const auto& change : liquidation.changes)
        log_edit("development:" + value(change.space),
                   value(change.before.size()), "0");
    next.apply_development(liquidation, true);
    next.transfer_cash(id, {}, p.cash);
    log_edit("cash", value(player(id).cash), "0");
    next.bankruptcy_.emplace();
    next.bankruptcy_->advanced_elimination = advanced;
    next.bankruptcy_->voluntary_resignation = !advanced;
    for (const auto& space : next.board_.spaces()) {
        if (!space.deed || next.property(space.id).owner != id) continue;
        log_edit("deed:" + value(space.id), "owned", "returned to bank");
        if (next.property(space.id).mortgage_principal)
            log_edit("mortgage:" + value(space.id),
                       value(*next.property(space.id).mortgage_principal), "canceled");
        next.return_deed_to_bank(space.id);
        if (next.rules_.bankruptcy_auctions_enabled) next.bankruptcy_->auction_queue.push_back(space.id);
    }
    for (const auto& card : p.jail_cards) {
        next.return_card(card, false);
        next.returned_jail_cards_.push_back(card);
    }
    if (!p.jail_cards.empty())
        log_edit("held_jail_cards", value(p.jail_cards.size()), "0");
    if (p.jailed) log_edit("jailed", "true", "false");
    if (p.failed_jail_rolls)
        log_edit("failed_jail_rolls", value(p.failed_jail_rolls), "0");
    if (p.next_throw)
        next.audit(AuditKind::advanced_edit, id, "next_throw", roll_value(p.next_throw), "canceled");
    p.jail_cards.clear();
    p.active = false;
    p.jailed = false;
    p.failed_jail_rolls = 0;
    p.next_throw.reset();
    next.continue_bankruptcy();
    *this = std::move(next);
}
void GameState::finish_boundary_elimination() {
    if (check_alternative_victory()) return;
    if (current_player_ && player(*current_player_).active) {
        const auto active = std::count_if(players_.begin(), players_.end(), [](const auto& p) { return p.active; });
        if (active == 1) {
            victory_ = {VictoryKind::winner, current_player_};
            capture_competitive_result();
            if (!rules_.continue_with_sole_survivor) {
                timer_.paused = false;
                current_player_.reset(); consecutive_doubles_ = 0; phase_ = TurnPhase::finished; return;
            }
        }
        phase_ = TurnPhase::awaiting_roll;
    } else advance_after_move(false);
}

void GameState::advanced_set_stalemate(StalemateKind kind, bool enabled) {
    require_advanced_boundary();
    const auto name = std::string(intervention_name(kind));
    auto next = *this;
    auto& setting = kind == StalemateKind::property_and_cash ?
        next.rules_.first_stalemate_enabled : next.rules_.second_stalemate_enabled;
    if (setting == enabled) return;
    next.audit(AuditKind::advanced_edit, {}, name + "_enabled", value(setting), value(enabled));
    setting = enabled;
    if (kind == StalemateKind::property_and_cash) {
        next.stalemate_counters_.first_moves = 0;
        next.stalemate_counters_.first_initial_check_done = false;
    } else {
        next.stalemate_counters_.second_moves = 0;
        next.stalemate_counters_.second_due = false;
    }
    *this = std::move(next);
}
bool GameState::qualifying_group_exists() const {
    for (const auto& space : board_.spaces()) {
        if (space.kind != SpaceKind::street || space.deed->group == GroupId::brown) continue;
        const auto owner = property(space.id).owner;
        if (owner && player(*owner).active && complete_group(*owner, space.id)) return true;
    }
    return false;
}
void GameState::request_stalemate(StalemateKind kind, bool manual) {
    if (phase_ != TurnPhase::awaiting_roll || pending_stalemate_)
        throw std::logic_error("Intervention requires safe boundary");
    increment_stat_counter(last_stalemate_id_);
    pending_stalemate_ = StalemateNotice{last_stalemate_id_, kind, manual, 10};
    phase_ = TurnPhase::awaiting_stalemate_confirmation;
    audit(manual ? AuditKind::manual_intervention : AuditKind::automatic_intervention,
          {}, std::string(intervention_name(kind)), "not pending", "confirmation requested");
}
void GameState::check_stalemates() {
    if (phase_ != TurnPhase::awaiting_roll) return;
    auto& counters = stalemate_counters_;
    if (rules_.second_stalemate_enabled && ++counters.second_moves == 10000) {
        counters.second_moves = 0;
        counters.second_due = true;
    }
    if (rules_.first_stalemate_enabled &&
        ++counters.first_moves == (counters.first_initial_check_done ? 75U : 150U)) {
        counters.first_moves = 0;
        counters.first_initial_check_done = true;
        if (!qualifying_group_exists()) {
            request_stalemate(StalemateKind::property_and_cash, false);
            return;
        }
    }
    check_second_stalemate();
}
void GameState::check_second_stalemate() {
    if (!stalemate_counters_.second_due) return;
    stalemate_counters_.second_due = false;
    // Division avoids overflowing 50 * salary, including custom huge values.
    const auto qualified = std::all_of(players_.begin(), players_.end(), [&](const auto& p) {
        return !p.active || p.cash / 50 >= rules_.go_salary;
    });
    if (qualified) request_stalemate(StalemateKind::cash_and_buildings, false);
}
void GameState::advanced_request_first_stalemate() {
    require_advanced_boundary();
    auto next = *this;
    next.request_stalemate(StalemateKind::property_and_cash, true);
    *this = std::move(next);
}
void GameState::decide_stalemate(std::uint64_t notice_id, bool accept) {
    if (phase_ != TurnPhase::awaiting_stalemate_confirmation || !pending_stalemate_ ||
        pending_stalemate_->id != notice_id) throw std::logic_error("Stale intervention decision");
    auto next = *this;
    const auto notice = *next.pending_stalemate_;
    next.audit(notice.manual ? AuditKind::manual_intervention : AuditKind::automatic_intervention,
               {}, std::string(intervention_name(notice.kind)), "confirmation requested", accept ? "accepted" : "canceled");
    if (accept) {
        if (notice.kind == StalemateKind::property_and_cash) next.apply_first_stalemate();
        else next.apply_second_stalemate();
    }
    next.pending_stalemate_.reset();
    next.phase_ = TurnPhase::awaiting_roll;
    if (!next.check_alternative_victory()) next.check_second_stalemate();
    *this = std::move(next);
}
void GameState::apply_first_stalemate() {
    const auto kind = pending_stalemate_->manual ? AuditKind::manual_intervention : AuditKind::automatic_intervention;
    // Debit all original balances before paying any forced building refunds.
    for (auto& p : players_) if (p.active) {
        const auto old = p.cash;
        transfer_cash(p.id, {}, ninety_percent(old));
        audit(kind, p.id, "cash", value(old), value(p.cash));
    }
    for (auto& p : players_) if (p.active) {
        std::vector<SpaceId> owned;
        for (const auto& space : board_.spaces())
            if (space.deed && property(space.id).owner == p.id) owned.push_back(space.id);
        if (owned.empty()) continue;
        const auto lost = owned.at(static_cast<std::size_t>(intervention_rng_.uniform_below(owned.size())));
        std::vector<SpaceId> clear{lost};
        if (rules_.require_complete_group && board_.by_id(lost).kind == SpaceKind::street)
            clear = owned_group(p.id, lost);
        // Subsets of an even owned group remain even; if complete-group is
        // required removal invalidates all improvements in that street group.
        const auto before = p.cash;
        for (const auto space : clear) {
            const auto units = property(space).development_costs.size();
            if (units) audit(kind, p.id, "development:" + value(space), value(units), "0");
        }
        strip_development(p.id, clear, true);
        audit(kind, p.id, "deed:" + value(lost), "owned", "returned to bank");
        if (p.cash != before) audit(kind, p.id, "building_refund_cash", value(before), value(p.cash));
        if (property(lost).mortgage_principal)
            audit(kind, p.id, "mortgage:" + value(lost), value(*property(lost).mortgage_principal), "canceled");
        return_deed_to_bank(lost);
    }
}
void GameState::apply_second_stalemate() {
    for (auto& p : players_) if (p.active) {
        const auto before = p.cash;
        transfer_cash(p.id, {}, checked_subtract(before, rules_.go_salary));
        audit(AuditKind::automatic_intervention, p.id, "cash", value(before), value(p.cash));
        std::vector<SpaceId> owned;
        for (const auto& space : board_.spaces())
            if (space.deed && property(space.id).owner == p.id) owned.push_back(space.id);
        for (const auto space : owned) {
            const auto units = property(space).development_costs.size();
            if (units) audit(AuditKind::automatic_intervention, p.id, "development:" + value(space), value(units), "0");
        }
        strip_development(p.id, owned, false);
    }
}

} // namespace property_game
