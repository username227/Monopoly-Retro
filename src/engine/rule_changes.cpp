#include "property_game/game_state.hpp"
#include "save_codec.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace property_game {

RuleChangePreview GameState::stage_rule_changes(const SetupRules& desired) {
    if (phase_ != TurnPhase::awaiting_roll || !current_player_)
        throw std::logic_error("Rule changes require a safe pre-roll boundary");
    validate_rule_values(desired);
    const auto changes = describe_rule_changes(rules_,desired);
    RuleChangePreview preview{changes,bank_,completed_moves_,current_player_,consecutive_doubles_,false};
    if (changes.empty()) return preview;
    const auto catalog = rule_catalog();
    for (const auto& change : changes) {
        const auto& descriptor = catalog[static_cast<std::size_t>(change.id)];
        if (descriptor.policy == RuleChangePolicy::setup_only)
            throw std::logic_error("Setup-only rule: " + std::string(descriptor.key));
        if (descriptor.policy == RuleChangePolicy::advanced_only && !rules_.advanced_controls_enabled)
            throw std::logic_error("Advanced Game Controls required: " + std::string(descriptor.key));
    }
    if (desired.dice_sides != rules_.dice_sides) {
        if (consecutive_doubles_ != 0)
            throw std::logic_error("Dice changes require a completed turn, not an extra roll");
        for (const auto& p : players_) if (p.next_throw) validate_roll(*p.next_throw,desired.dice_sides);
    }
    if (!desired.free_parking_tax_jackpot && bank_.parking_escrow != 0)
        throw std::logic_error("Collect the funded parking jackpot before disabling it");
    if (desired.bank_budget != rules_.bank_budget) {
        if (desired.bank_budget) {
            Money circulating = bank_.parking_escrow;
            for (const auto& p : players_) circulating = checked_add(circulating,p.cash);
            if (circulating > *desired.bank_budget)
                throw std::invalid_argument("Bank budget is below circulating cash and parking escrow");
            bank_.cash_reserve = checked_subtract(*desired.bank_budget,circulating);
        } else bank_.cash_reserve.reset();
    }

    // A hotel occupies one hotel and no houses, regardless of its cost basis.
    std::uint32_t houses=0, hotels=0;
    for (const auto& s : board_.spaces()) if (s.deed) {
        const auto& d = property(s.id);
        const auto units = d.development_costs.size();
        if (units == rules_.houses_before_hotel+1U) ++hotels;
        else houses += static_cast<std::uint32_t>(units);
        if (units && d.owner) {
            if (desired.require_complete_group && !complete_group(*d.owner,s.id))
                throw std::logic_error("Existing development is on an incomplete group");
            if (desired.require_even_building) {
                std::vector<std::size_t> levels;
                for (const auto member : owned_group(*d.owner,s.id))
                    levels.push_back(property(member).development_costs.size());
                if (!even_levels(levels)) throw std::logic_error("Existing development is uneven");
            }
        }
    }
    const auto available = [](std::uint32_t limit,std::uint32_t used) -> std::optional<std::uint32_t> {
        if (limit == 0) return std::nullopt;
        if (limit < used) throw std::invalid_argument("Building limit is below physical pieces in use");
        return limit-used;
    };
    bank_.houses_available=available(desired.house_limit,houses);
    bank_.hotels_available=available(desired.hotel_limit,hotels);
    if (desired.first_stalemate_enabled != rules_.first_stalemate_enabled) {
        stalemate_counters_.first_moves=0;
        stalemate_counters_.first_initial_check_done=false;
    }
    if (desired.second_stalemate_enabled != rules_.second_stalemate_enabled) {
        stalemate_counters_.second_moves=0;
        stalemate_counters_.second_due=false;
    }

    // All transfers/fees already due retain their amounts. Existing mortgage
    // interest is stored on the deed; the new percentage applies prospectively.
    rules_=desired;
    for (const auto& change : changes)
        audit(AuditKind::rule_change,{},std::string(catalog[static_cast<std::size_t>(change.id)].key),
              change.before,change.after);
    if (victory_.kind == VictoryKind::winner && !rules_.continue_with_sole_survivor) {
        current_player_.reset();
        consecutive_doubles_=0;
        phase_=TurnPhase::finished;
        timer_.paused=false;
        preview.ends_game=true;
    }
    preview.bank_after=bank_;
    SaveCodec::validate(*this);
    return preview;
}

RuleChangePreview GameState::preview_rule_changes(const SetupRules& desired) const {
    auto next=*this;
    return next.stage_rule_changes(desired);
}
void GameState::apply_rule_changes(const SetupRules& desired, const RuleChangePreview& confirmed) {
    auto next=*this;
    const auto current=next.stage_rule_changes(desired);
    if (current != confirmed) throw std::logic_error("Rule-change preview is stale; review the current changes");
    *this=std::move(next);
}
} // namespace property_game
