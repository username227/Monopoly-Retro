#include "property_game/game_state.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace property_game {
namespace {

Money multiply_nonnegative(Money amount, std::uint32_t factor) {
    if (amount < 0) {
        throw std::logic_error("Negative amount in nonnegative calculation");
    }
    if (factor != 0 && amount > std::numeric_limits<Money>::max() / factor) {
        throw std::overflow_error("Currency multiplication overflow");
    }
    return amount * factor;
}

} // namespace

bool GameState::acquisition_eligible(PlayerId id) const {
    const auto& p = player(id);
    return p.active && (!rules_.first_circuit_required || p.completed_circuits > 0);
}

const SpaceDefinition& GameState::landed_deed(PlayerId id) const {
    require_current(id, TurnPhase::awaiting_landing);
    if (!pending_landing_ || pending_landing_->player != id) {
        throw std::logic_error("Missing pending landing");
    }
    const auto& space = board_.by_id(pending_landing_->space);
    if (!space.deed) {
        throw std::logic_error("Landing is not a deed");
    }
    return space;
}

bool GameState::can_purchase_landing(PlayerId id) const {
    if (phase_ != TurnPhase::awaiting_landing || current_player_ != id || !pending_landing_) {
        return false;
    }
    const auto& space = board_.by_id(pending_landing_->space);
    if (!space.deed || property(space.id).owner || !acquisition_eligible(id) ||
        player(id).cash < space.deed->price) {
        return false;
    }
    try {
        (void)plan_acquisition(id, space.id, space.deed->price);
        return true;
    } catch (const std::logic_error&) {
        return false;
    } catch (const std::overflow_error&) {
        return false;
    }
}

void GameState::transfer_cash(PlayerId payer, std::optional<PlayerId> recipient, Money amount) {
    auto& from = mutable_player(payer);
    if (amount < 0 || from.cash < amount || recipient == payer) {
        throw std::logic_error("Invalid or unfunded cash transfer");
    }
    if (recipient) {
        auto& to = mutable_player(*recipient);
        to.cash = checked_add(to.cash, amount);
    } else if (bank_.cash_reserve) {
        bank_.cash_reserve = checked_add(*bank_.cash_reserve, amount);
    }
    from.cash = checked_subtract(from.cash, amount);
}

void GameState::acquire_deed(PlayerId id, SpaceId space, Money price) {
    auto& deed = properties_[board_.position_of(space)].value();
    if (deed.owner || !acquisition_eligible(id)) {
        throw std::logic_error("Deed cannot be acquired");
    }
    transfer_cash(id, std::nullopt, price);
    deed.owner = id;
    record_ownership(space, id, price);
    const auto plan = plan_redistribution(id, space, false);
    apply_development(plan, true);
}

AcquisitionPreview GameState::plan_acquisition(PlayerId id, SpaceId space, Money price) const {
    // Plan on a copy after debiting purchase price, because it increases finite bank reserve.
    auto next = *this;
    next.transfer_cash(id, std::nullopt, price);
    next.mutable_property(space).owner = id;
    next.record_ownership(space, id, price);
    const auto development = next.plan_redistribution(id, space, false);
    next.apply_development(development, true);
    return {id, space, price, development, next.player(id).cash, next.bank_.cash_reserve};
}

AcquisitionPreview GameState::preview_purchase(PlayerId id) const {
    const auto& space = landed_deed(id);
    if (!space.deed || property(space.id).owner || !acquisition_eligible(id) ||
        player(id).cash < space.deed->price) {
        throw std::logic_error("Purchase not available or not funded");
    }
    return plan_acquisition(id, space.id, space.deed->price);
}

void GameState::purchase_landing(PlayerId id, std::optional<AcquisitionPreview> confirmed) {
    const auto& space = landed_deed(id);
    if (!can_purchase_landing(id)) {
        throw std::logic_error("Purchase not available or not funded");
    }
    const auto preview = preview_purchase(id);
    if ((!preview.development.changes.empty() && !confirmed) || (confirmed && *confirmed != preview)) {
        throw std::logic_error("Current acquisition preview must be confirmed");
    }
    auto next = *this;
    next.acquire_deed(id, space.id, space.deed->price);
    next.finish_move(next.pending_landing_->extra_roll);
    *this = std::move(next);
}

void GameState::decline_landing(PlayerId id) {
    const auto& space = landed_deed(id);
    if (property(space.id).owner) {
        throw std::logic_error("Owned property cannot be declined");
    }
    auto next = *this;
    if (rules_.auctions_enabled) {
        AuctionState state;
        state.space = space.id;
        // Setup order starting with the lander; all eligible players may bid.
        const auto it = std::find_if(players_.begin(), players_.end(),
                                     [id](const auto& p) { return p.id == id; });
        const auto start = static_cast<std::size_t>(it - players_.begin());
        for (std::size_t i = 0; i < players_.size(); ++i) {
            const auto& p = players_[(start + i) % players_.size()];
            if (acquisition_eligible(p.id) && (!p.jailed || rules_.jailed_can_auction)) {
                state.remaining.push_back(p.id);
            }
        }
        if (!state.remaining.empty()) {
            state.next_bidder = state.remaining.front();
            next.auction_ = std::move(state);
            next.phase_ = TurnPhase::awaiting_auction;
        }
    }
    if (!next.auction_) {
        next.finish_move(next.pending_landing_->extra_roll);
    }
    *this = std::move(next);
}

std::optional<Money> GameState::minimum_bid() const {
    if (!auction_) {
        return std::nullopt;
    }
    if (!auction_->leader) {
        return rules_.auction_opening;
    }
    if (auction_->high_bid > std::numeric_limits<Money>::max() - rules_.auction_increment) {
        return std::nullopt; // no representable higher bid; remaining bidders can pass
    }
    return auction_->high_bid + rules_.auction_increment;
}

void GameState::advance_auction(PlayerId after) {
    auto& a = auction_.value();
    const auto start = std::find_if(players_.begin(), players_.end(),
                                    [after](const auto& p) { return p.id == after; });
    const auto position = static_cast<std::size_t>(start - players_.begin());
    for (std::size_t offset = 1; offset <= players_.size(); ++offset) {
        const auto id = players_[(position + offset) % players_.size()].id;
        if (a.leader != id &&
            std::find(a.remaining.begin(), a.remaining.end(), id) != a.remaining.end()) {
            a.next_bidder = id;
            return;
        }
    }
    if (a.leader) {
        acquire_deed(*a.leader, a.space, a.high_bid);
        increment_stat_counter(mutable_player(*a.leader).activity.auctions_won);
    }
    auction_.reset();
    if (bankruptcy_) {
        continue_bankruptcy();
    } else {
        finish_move(pending_landing_->extra_roll);
    }
}

AcquisitionPreview GameState::preview_bid(PlayerId id, Money amount) const {
    const auto minimum = minimum_bid();
    if (phase_ != TurnPhase::awaiting_auction || !auction_ || auction_->next_bidder != id ||
        !minimum || amount < *minimum || amount > player(id).cash) {
        throw std::logic_error("Invalid, out-of-turn or unfunded auction bid");
    }
    return plan_acquisition(id, auction_->space, amount);
}

void GameState::bid(PlayerId id, Money amount, std::optional<AcquisitionPreview> confirmed) {
    const auto preview = preview_bid(id, amount);
    if ((!preview.development.changes.empty() && !confirmed) || (confirmed && *confirmed != preview)) {
        throw std::logic_error("Current acquisition preview must be confirmed");
    }
    auto next = *this;
    increment_stat_counter(next.mutable_player(id).activity.auction_bids);
    next.auction_->leader = id;
    next.auction_->high_bid = amount;
    next.advance_auction(id);
    *this = std::move(next);
}

void GameState::pass_auction(PlayerId id) {
    if (phase_ != TurnPhase::awaiting_auction || !auction_ || auction_->next_bidder != id) {
        throw std::logic_error("Not this player's auction decision");
    }
    auto next = *this;
    std::erase(next.auction_->remaining, id);
    next.advance_auction(id);
    *this = std::move(next);
}

Money GameState::quote_ordinary_rent(SpaceId space, std::uint32_t dice_total) const {
    return calculate_rent(space,dice_total);
}

Money GameState::calculate_rent(SpaceId space, std::uint32_t dice_total) const {
    const auto& definition = board_.by_id(space).deed.value();
    const auto& state = property(space);
    if (!state.owner || state.mortgage_principal ||
        (!rules_.jailed_receive_rent && player(*state.owner).jailed)) {
        return 0;
    }
    std::size_t group_size = 0;
    std::size_t owned_count = 0;
    for (const auto& entry : board_.spaces()) {
        if (entry.deed && entry.deed->group == definition.group) {
            ++group_size;
            const auto& member = property(entry.id);
            if (member.owner == state.owner &&
                (rules_.group_bonus_includes_mortgages || !member.mortgage_principal)) {
                ++owned_count;
            }
        }
    }
    if (const auto* street = std::get_if<StreetRents>(&definition.rents)) {
        const auto level = state.development_costs.size();
        const auto base = street->by_level.at(rent_level(level));
        return level == 0 && group_size == owned_count ? multiply_nonnegative(base, 2) : base;
    }
    if (const auto* rail = std::get_if<RailroadRents>(&definition.rents)) {
        return rail->by_count.at(owned_count - 1);
    }
    const auto& utility = std::get<UtilityRents>(definition.rents);
    return multiply_nonnegative(static_cast<Money>(dice_total), utility.dice_multiplier.at(owned_count - 1));
}

Money GameState::owned_landing_rent(PlayerId id,std::optional<DiceRoll> forced_utility) {
    const auto& space=landed_deed(id);
    const auto& deed=property(space.id);
    if(!deed.owner) throw std::logic_error("Unowned deed requires purchase or decline");
    const bool eligible=deed.owner!=id&&!deed.mortgage_principal&&
        (rules_.jailed_receive_rent||!player(*deed.owner).jailed);
    const bool fresh=eligible&&space.kind==SpaceKind::utility&&
        (rules_.utility_roll_mode==UtilityRollMode::fresh||pending_landing_->card_rent_multiplier!=0);
    if(forced_utility&&!fresh) throw std::logic_error("No supplementary utility roll required");
    if(!eligible) return 0;
    const auto multiplier=pending_landing_->card_rent_multiplier;
    auto total=pending_landing_->dice.total()+speed_rent_bonus();
    if(fresh) {
        auto roll=take_roll(forced_utility);
        if(!forced_utility) roll=select_lucky_utility(id,space.id,multiplier,roll);
        total=roll.total();
    }
    auto amount=calculate_rent(space.id,total);
    if(multiplier!=0)
        amount=space.kind==SpaceKind::utility?multiply_nonnegative(static_cast<Money>(total),multiplier):
            multiply_nonnegative(amount,multiplier);
    return amount;
}

void GameState::begin_rent_decision(PlayerId id) {
    if(pending_rent_decision_||!can_attempt_rent_cheat(id))
        throw std::logic_error("Human rent decision unavailable");
    auto next=*this;
    const auto amount=next.owned_landing_rent(id,std::nullopt);
    if(amount>0) {
        const auto owner=next.property(next.pending_landing_->space).owner;
        next.pending_rent_decision_=PendingRentChallenge{next.new_obligation(id,owner,amount,PaymentCause::rent),0};
    } else next.finish_move(next.pending_landing_->extra_roll);
    *this=std::move(next);
}

std::optional<CashObligation> GameState::resolve_owned_landing(PlayerId id,
                                                                std::optional<DiceRoll> forced_utility, bool deliberate_human_cheat) {
    if(deliberate_human_cheat&&!can_attempt_rent_cheat(id))
        throw std::logic_error("Human rent evasion is not available");
    const auto& space=landed_deed(id);
    const auto& deed=property(space.id);
    if(!deed.owner) throw std::logic_error("Unowned deed requires purchase or decline");
    auto next=*this;
    std::optional<CashObligation> prepared;
    if(next.pending_rent_decision_) {
        if(forced_utility) throw std::logic_error("Rent already calculated");
        prepared=next.pending_rent_decision_->obligation;
        next.pending_rent_decision_.reset();
    }
    const auto amount=prepared?prepared->amount:next.owned_landing_rent(id,forced_utility);
    std::optional<CashObligation> result;
    if(amount>0) {
        if(auto attempted=next.try_rent_cheat(id,*deed.owner,amount,deliberate_human_cheat,prepared))
            result=attempted;
        else if(prepared) {
            next.settle_landing_obligation(*prepared);
            result=prepared;
        } else result=next.charge_landing(id,deed.owner,amount,PaymentCause::rent);
    }
    if(deliberate_human_cheat&&!result) throw std::logic_error("No positive rent to evade");
    if(!result) next.finish_move(next.pending_landing_->extra_roll);
    *this=std::move(next);
    return result;
}

// Compute floor(sum(components) * percent / 100) without needing to
// represent the gross sum or an overflowing intermediate product.
Money GameState::gross_tax(PlayerId id, std::uint32_t percent) const {
    Money whole = 0;
    Money remainder = 0;
    const auto add = [&](Money value) {
        whole = checked_add(whole, multiply_nonnegative(value / 100, percent));
        remainder += (value % 100) * percent;
        whole = checked_add(whole, remainder / 100);
        remainder %= 100;
    };
    add(player(id).cash);
    for (const auto& space : board_.spaces()) {
        if (space.deed && property(space.id).owner == id) {
            add(space.deed->price);
            for (const auto& unit : property(space.id).development_costs) {
                add(unit.cost);
            }
        }
    }
    return whole;
}

CashObligation GameState::charge_landing(PlayerId id, std::optional<PlayerId> recipient,
                                        Money amount, PaymentCause cause) {
    const auto obligation = new_obligation(id, recipient, amount, cause);
    settle_landing_obligation(obligation);
    return obligation;
}

void GameState::settle_landing_obligation(const CashObligation& obligation) {
    if (player(obligation.payer).cash < obligation.amount) {
        pending_debt_ = obligation;
        phase_ = TurnPhase::awaiting_debt;
    } else {
        transfer_cash(obligation.payer, obligation.recipient, obligation.amount);
        record_settlement(obligation, obligation.amount);
        finish_move(pending_landing_->extra_roll);
    }
}

CashObligation GameState::resolve_tax_landing(PlayerId id, std::optional<TaxChoice> choice) {
    require_current(id, TurnPhase::awaiting_landing);
    const auto kind = board_.by_id(pending_landing_.value().space).kind;
    const auto taxes = effective_tax_rules(rules_, board_.taxes());
    Money amount = 0;
    PaymentCause cause;
    if (kind == SpaceKind::luxury_tax) {
        if (choice) {
            throw std::logic_error("Luxury tax has no choice");
        }
        amount = taxes.luxury_tax;
        cause = PaymentCause::luxury_tax;
    } else if (kind == SpaceKind::income_tax) {
        const auto flat = taxes.income_flat;
        const auto percent = taxes.income_percent;
        auto mode = rules_.income_tax_mode;
        if (mode == IncomeTaxMode::choice) {
            if (!choice || (*choice != TaxChoice::flat && *choice != TaxChoice::percentage)) {
                throw std::logic_error("Choose the tax basis before calculating the tax");
            }
            mode = *choice == TaxChoice::flat ? IncomeTaxMode::flat : IncomeTaxMode::percentage;
        } else if (choice) {
            throw std::logic_error("Selected tax rule does not offer a choice");
        }
        if (mode == IncomeTaxMode::flat) {
            amount = flat;
        } else if (mode == IncomeTaxMode::lower) {
            try {
                amount = std::min(flat, gross_tax(id, percent));
            } catch (const std::overflow_error&) {
                amount = flat; // a positive unrepresentable tax exceeds any valid flat amount
            }
        } else {
            amount = gross_tax(id, percent);
        }
        cause = PaymentCause::income_tax;
    } else {
        throw std::logic_error("Landing is not a tax");
    }
    auto next = *this;
    const auto result = next.charge_landing(id, std::nullopt, amount, cause);
    *this = std::move(next);
    return result;
}

} // namespace property_game
