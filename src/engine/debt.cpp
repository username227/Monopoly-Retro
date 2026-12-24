#include "property_game/game_state.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace property_game {
namespace {

Money half_cost(const std::vector<DevelopmentUnit>& units) {
    Money value = 0;
    Money remainder = 0;
    for (const auto& unit : units) {
        value = checked_add(value, unit.cost / 2);
        remainder += unit.cost % 2;
        value = checked_add(value, remainder / 2);
        remainder %= 2;
    }
    return value;
}

Money interest(Money amount, std::uint32_t percent) {
    const auto p = static_cast<Money>(percent);
    return checked_add((amount / 100) * p, (amount % 100) * p / 100);
}

// Exact subset feasibility for up to 28 mortgage advances with a finite
// reserve, via two bounded half-lists. Unlimited bank uses a capped sum.
bool mortgage_subset_can_cover(const std::vector<Money>& amounts, Money need,
                               std::optional<Money> reserve) {
    if (need <= 0) {
        return true;
    }
    if (!reserve) {
        for (const auto amount : amounts) {
            if (amount >= need) {
                return true;
            }
            need -= amount;
        }
        return false;
    }
    if (*reserve < need) {
        return false;
    }
    const auto sums = [&](std::size_t begin, std::size_t end) {
        std::vector<Money> result{0};
        for (auto i = begin; i < end; ++i) {
            const auto size = result.size();
            for (std::size_t j = 0; j < size; ++j) {
                if (amounts[i] <= *reserve - result[j]) {
                    result.push_back(result[j] + amounts[i]);
                }
            }
        }
        return result;
    };
    const auto middle = amounts.size() / 2;
    const auto left = sums(0, middle);
    auto right = sums(middle, amounts.size());
    std::sort(right.begin(), right.end());
    for (const auto amount : left) {
        const auto required = amount >= need ? 0 : need - amount;
        const auto candidate = std::lower_bound(right.begin(), right.end(), required);
        if (candidate != right.end() && *candidate <= *reserve - amount) {
            return true;
        }
    }
    return false;
}

} // namespace

CashObligation GameState::new_obligation(PlayerId payer, std::optional<PlayerId> recipient,
                                         Money amount, PaymentCause cause) {
    if (amount < 0 || recipient == payer || !player(payer).active ||
        (recipient && !player(*recipient).active)) {
        throw std::logic_error("Invalid cash obligation");
    }
    if (last_obligation_id_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("Obligation ID overflow");
    }
    std::optional<RentOrigin> origin;
    if (cause == PaymentCause::rent) {
        const auto space = pending_landing_.value().space;
        const auto& periods = square_statistics(space).ownership_periods;
        if (periods.empty() || periods.back().owner != recipient || periods.back().ended_at_move)
            throw std::logic_error("Rent has no originating ownership period");
        origin = RentOrigin{space, periods.size() - 1};
    }
    return {++last_obligation_id_, payer, recipient, amount, cause, origin};
}

void GameState::record_settlement(const CashObligation& debt, Money paid) {
    if (paid < 0 || paid > debt.amount) {
        throw std::logic_error("Invalid obligation settlement");
    }
    last_debt_settlement_ = DebtSettlement{debt, paid, debt.amount - paid};
    diagnose("Settlement obligation=" + std::to_string(debt.id) +
             " payer=" + std::to_string(static_cast<unsigned>(debt.payer)) +
             " cause=" + std::to_string(static_cast<unsigned>(debt.cause)) +
             " paid=" + std::to_string(paid) + " due=" + std::to_string(debt.amount));
    auto& payer = mutable_player_statistics(debt.payer);
    switch (debt.cause) {
    case PaymentCause::rent: {
        const auto origin = debt.rent_origin.value();
        record_property_amount(origin.space, &PropertyLedger::rent_received, paid, origin.period);
        record_property_amount(origin.space, &PropertyLedger::rent_written_off, debt.amount - paid, origin.period);
        payer.rent_paid = checked_add(payer.rent_paid, paid);
        auto& receiver = mutable_player_statistics(debt.recipient.value());
        receiver.rent_received = checked_add(receiver.rent_received, paid);
        break;
    }
    case PaymentCause::income_tax: case PaymentCause::luxury_tax:
        payer.taxes_paid = checked_add(payer.taxes_paid, paid);
        if (rules_.free_parking_tax_jackpot) {
            bank_.parking_escrow = checked_add(bank_.parking_escrow, paid);
            if (bank_.cash_reserve) *bank_.cash_reserve = checked_subtract(*bank_.cash_reserve, paid);
        }
        break;
    case PaymentCause::jail_fine:
        payer.jail_fines_paid = checked_add(payer.jail_fines_paid, paid);
        break;
    case PaymentCause::card:
        payer.card_payments = checked_add(payer.card_payments, paid);
        if (debt.recipient) {
            auto& receiver = mutable_player_statistics(*debt.recipient);
            receiver.card_receipts = checked_add(receiver.card_receipts, paid);
        }
        break;
    case PaymentCause::mortgage_transfer:
        record_mortgage_transfer_payment(debt, paid);
        break;
    }
}

std::optional<PlayerId> GameState::financing_player_for(TurnPhase phase) const {
    if ((phase == TurnPhase::awaiting_debt || phase == TurnPhase::awaiting_jail_fine) && pending_debt_) {
        return pending_debt_->payer;
    }
    if (phase == TurnPhase::awaiting_auction && auction_) {
        return auction_->next_bidder;
    }
    if (phase == TurnPhase::awaiting_landing && pending_landing_ && current_player_) {
        const auto& space = board_.by_id(pending_landing_->space);
        if (space.deed && !property(space.id).owner && acquisition_eligible(*current_player_)) {
            return current_player_;
        }
    }
    if (phase == TurnPhase::awaiting_roll) {
        return current_player_;
    }
    return std::nullopt;
}

std::optional<PlayerId> GameState::financing_player() const {
    return financing_player_for(phase_);
}

void GameState::verify_auction_reservation(const GameState& before) const {
    if (!before.auction_ || !before.auction_->leader) {
        return;
    }
    const auto& a = *before.auction_;
    const auto old = before.plan_acquisition(*a.leader, a.space, a.high_bid);
    const auto updated = plan_acquisition(*a.leader, a.space, a.high_bid);
    // Bank reserve and spare inventory may change; the winner's price,
    // projected balance, redistributed units and refunds must not.
    if (old.cash_after != updated.cash_after ||
        old.development.changes != updated.development.changes ||
        old.development.refund_due != updated.development.refund_due ||
        old.development.refund_paid != updated.development.refund_paid) {
        throw std::logic_error("Financing would invalidate an accepted auction bid");
    }
}

DevelopmentPlan GameState::plan_full_liquidation(PlayerId id) const {
    std::vector<DevelopmentChange> changes;
    std::vector<DevelopmentUnit> units;
    for (const auto& space : board_.spaces()) {
        if (space.deed && property(space.id).owner == id) {
            const auto& current = property(space.id).development_costs;
            if (!current.empty()) {
                changes.push_back({space.id, current, {}});
                units.insert(units.end(), current.begin(), current.end());
            }
        }
    }
    return make_development_plan(id, std::move(changes), 0, half_cost(units), true);
}

DevelopmentPlan GameState::preview_liquidate_all(PlayerId id) const {
    if (!liquidation_context(id)) {
        throw std::logic_error("Full emergency liquidation requires a pending debt");
    }
    return plan_full_liquidation(id);
}

void GameState::liquidate_all(PlayerId id, const DevelopmentPlan& confirmed) {
    const auto plan = preview_liquidate_all(id);
    if (plan != confirmed || plan.changes.empty()) {
        throw std::logic_error("Invalid or stale full liquidation preview");
    }
    auto next = *this;
    next.apply_development(plan, true);
    *this = std::move(next);
}

bool GameState::locked_inherited_mortgage(SpaceId space) const {
    return bankruptcy_ &&
        std::find(bankruptcy_->inherited_mortgages.begin(), bankruptcy_->inherited_mortgages.end(), space) !=
        bankruptcy_->inherited_mortgages.end();
}

void GameState::pay_pending_debt(PlayerId id) {
    if (!liquidation_context(id) || !pending_debt_) {
        throw std::logic_error("No pending debt for this player");
    }
    if (pending_debt_->cause == PaymentCause::jail_fine) {
        (void)pay_jail_fine(id);
        return;
    }
    auto next = *this;
    const auto debt = *next.pending_debt_;
    next.transfer_cash(id, debt.recipient, debt.amount);
    next.record_settlement(debt, debt.amount);
    next.pending_debt_.reset();
    if (debt.cause == PaymentCause::mortgage_transfer) {
        next.finish_bankruptcy_mortgages();
    } else if (debt.cause == PaymentCause::card) {
        next.continue_card_payments();
    } else {
        next.finish_move(next.pending_landing_.value().extra_roll);
    }
    *this = std::move(next);
}

BankruptcyPreview GameState::stage_bankruptcy(PlayerId id) {
    if (!liquidation_context(id) || !pending_debt_ || player(id).cash >= pending_debt_->amount) {
        throw std::logic_error("Bankruptcy requires an unpaid and unfunded mandatory obligation");
    }
    const auto debt = *pending_debt_;
    // Refuse bankruptcy when a legal mortgage-only solution or complete
    // building liquidation followed by mortgages can cover the balance.
    const auto can_mortgage = [&]() {
        std::vector<Money> amounts;
        for (const auto& space : board_.spaces()) {
            if (!space.deed || property(space.id).owner != id ||
                property(space.id).mortgage_principal || locked_inherited_mortgage(space.id)) {
                continue;
            }
            const auto group = owned_group(id, space.id);
            if (std::any_of(group.begin(), group.end(), [&](auto member) {
                return !property(member).development_costs.empty();
            })) {
                continue;
            }
            const auto principal = space.deed->mortgage_value;
            const auto due = interest(principal, rules_.mortgage_interest_percent);
            if (principal > 0 && due <= std::numeric_limits<Money>::max() - principal) {
                amounts.push_back(principal);
            }
        }
        return mortgage_subset_can_cover(amounts, debt.amount - player(id).cash, bank_.cash_reserve);
    };
    if (can_mortgage()) {
        throw std::logic_error("Available mortgage funding can cover the debt");
    }
    BankruptcyPreview result{};
    result.debt = debt;
    result.liquidation = plan_full_liquidation(id);
    // In a finite bank, clearing all improvements first can consume reserve
    // that a mixed sale/mortgage sequence would need for an indivisible loan.
    // Do not declare insolvency on that failed trial alone. If the aggregate
    // upper bound could cover the shortfall, require the player to resolve
    // the remaining buildings explicitly before declaring bankruptcy.
    bool mixed_financing_possible = false;
    const auto need = debt.amount - player(id).cash;
    if (bank_.cash_reserve && *bank_.cash_reserve >= need && !result.liquidation.changes.empty()) {
        auto remaining = need - std::min(need, result.liquidation.refund_due);
        for (const auto& space : board_.spaces()) {
            if (space.deed && property(space.id).owner == id &&
                !property(space.id).mortgage_principal && !locked_inherited_mortgage(space.id)) {
                const auto principal = space.deed->mortgage_value;
                const auto due = interest(principal, rules_.mortgage_interest_percent);
                if (principal <= *bank_.cash_reserve && due <= std::numeric_limits<Money>::max() - principal) {
                    remaining -= std::min(remaining, principal);
                }
            }
        }
        mixed_financing_possible = remaining == 0;
    }
    apply_development(result.liquidation, true);
    if (player(id).cash >= debt.amount || can_mortgage()) {
        throw std::logic_error("Liquidation and available mortgages can cover the debt");
    }
    if (mixed_financing_possible) {
        throw std::logic_error("Mixed financing may cover the debt; resolve remaining improvements first");
    }

    result.cash_to_creditor = player(id).cash;
    result.written_off = debt.amount - result.cash_to_creditor;
    transfer_cash(id, debt.recipient, result.cash_to_creditor);
    record_settlement(debt, result.cash_to_creditor);
    pending_debt_.reset();
    pending_jail_fine_.reset();
    if (!pending_card_) pending_landing_.reset();
    auto& debtor = mutable_player(id);
    result.jail_cards = debtor.jail_cards;
    debtor.jail_cards.clear();
    debtor.active = false;
    debtor.jailed = false;
    debtor.failed_jail_rolls = 0;
    if (debtor.next_throw) {
        audit(AuditKind::advanced_edit, id, "next_throw",
              std::to_string(debtor.next_throw->first) + "+" + std::to_string(debtor.next_throw->second),
              "canceled by bankruptcy");
        debtor.next_throw.reset();
    }
    if (!bankruptcy_) {
        bankruptcy_.emplace();
    }
    auto& context = *bankruptcy_;
    context.mortgage_recipient.reset();
    context.inherited_mortgages.clear();
    context.redeem_after_payment.clear();
    std::vector<std::pair<PlayerId, SpaceId>> received;
    for (const auto& space : board_.spaces()) {
        if (!space.deed || property(space.id).owner != id) {
            continue;
        }
        result.deeds.push_back(space.id);
        auto& record = mutable_property(space.id);
        if (!debt.recipient && record.mortgage_principal)
            record_property_amount(space.id, &PropertyLedger::mortgage_principal_written_off, *record.mortgage_principal);
        record.owner = debt.recipient;
        record_ownership(space.id, debt.recipient, 0, debt.recipient.has_value());
        if (debt.recipient) {
            received.emplace_back(*debt.recipient, space.id);
            if (record.mortgage_principal) {
                context.inherited_mortgages.push_back(space.id);
            }
        } else {
            record.mortgage_principal.reset();
            record.mortgage_interest_due = 0;
            if (rules_.bankruptcy_auctions_enabled) {
                context.auction_queue.push_back(space.id);
            }
        }
    }

    if (debt.recipient) {
        const auto creditor = *debt.recipient;
        auto& recipient = mutable_player(creditor);
        recipient.jail_cards.insert(recipient.jail_cards.end(), result.jail_cards.begin(), result.jail_cards.end());
        // Reuse the simultaneous allocation planner; this is involuntary,
        // so its refund is capped rather than rejecting a finite shortfall.
        TradePreview allocation{};
        allocation.terms.proposer = creditor;
        allocation.terms.recipient = id;
        redistribute_trade_groups(received, allocation);
        result.redistribution = std::move(allocation.development);
        result.redistribution_refund_due = allocation.accounts[0].development_refund;
        result.redistribution_refund_paid = bank_.cash_reserve
            ? std::min(*bank_.cash_reserve, result.redistribution_refund_due)
            : result.redistribution_refund_due;
        record_development(creditor, result.redistribution, result.redistribution_refund_paid, true);
        recipient.cash = checked_add(recipient.cash, result.redistribution_refund_paid);
        if (bank_.cash_reserve) {
            bank_.cash_reserve = checked_subtract(*bank_.cash_reserve, result.redistribution_refund_paid);
        }
        if (!context.inherited_mortgages.empty()) {
            context.mortgage_recipient = creditor;
            if (rules_.mortgage_transfer_mode == MortgageTransferMode::historical_choice) {
                phase_ = TurnPhase::awaiting_bankruptcy_mortgages;
            } else {
                settle_bankruptcy_mortgages(creditor, {});
            }
        } else {
            continue_bankruptcy();
        }
    } else {
        // Return each held card to its originating deck; keep an audit record.
        for (const auto& card : result.jail_cards) return_card(card, false);
        returned_jail_cards_.insert(returned_jail_cards_.end(), result.jail_cards.begin(), result.jail_cards.end());
        continue_bankruptcy();
    }
    return result;
}

BankruptcyPreview GameState::preview_bankruptcy(PlayerId id) const {
    auto next = *this;
    return next.stage_bankruptcy(id);
}

void GameState::declare_bankruptcy(PlayerId id, const BankruptcyPreview& confirmed) {
    auto next = *this;
    const auto result = next.stage_bankruptcy(id);
    if (result != confirmed) {
        throw std::logic_error("Stale bankruptcy preview");
    }
    next.last_bankruptcy_ = result;
    *this = std::move(next);
}

void GameState::settle_bankruptcy_mortgages(PlayerId id, const std::vector<MortgageDecision>& choices) {
    auto& context = bankruptcy_.value();
    if (context.mortgage_recipient != id) {
        throw std::logic_error("Wrong heir for mortgage transfer");
    }
    const auto mode = rules_.mortgage_transfer_mode;
    if ((mode == MortgageTransferMode::historical_choice && choices.size() != context.inherited_mortgages.size()) ||
        (mode != MortgageTransferMode::historical_choice && !choices.empty())) {
        throw std::logic_error("Invalid mortgage transfer choices");
    }
    Money fees = 0;
    std::set<SpaceId> decided;
    for (const auto space : context.inherited_mortgages) {
        const auto& record = property(space);
        bool redeem_now = mode == MortgageTransferMode::immediate_redemption;
        if (mode == MortgageTransferMode::historical_choice) {
            const auto choice = std::find_if(choices.begin(), choices.end(),
                [space](const auto& d) { return d.space == space; });
            if (choice == choices.end() || !decided.insert(space).second ||
                (choice->choice != MortgageTransferChoice::redeem && choice->choice != MortgageTransferChoice::retain)) {
                throw std::logic_error("Missing or invalid inherited mortgage decision");
            }
            redeem_now = choice->choice == MortgageTransferChoice::redeem;
        }
        if (redeem_now) {
            fees = checked_add(fees, redemption_cost(space));
            context.redeem_after_payment.push_back(space);
        } else if (mode == MortgageTransferMode::historical_choice) {
            fees = checked_add(fees, interest(*record.mortgage_principal, rules_.mortgage_interest_percent));
        }
    }
    if (fees == 0) {
        finish_bankruptcy_mortgages();
        return;
    }
    const auto obligation = new_obligation(id, std::nullopt, fees, PaymentCause::mortgage_transfer);
    if (player(id).cash < fees) {
        pending_debt_ = obligation;
        phase_ = TurnPhase::awaiting_debt;
    } else {
        transfer_cash(id, std::nullopt, fees);
        record_settlement(obligation, fees);
        finish_bankruptcy_mortgages();
    }
}

void GameState::choose_bankruptcy_mortgages(PlayerId id, const std::vector<MortgageDecision>& choices) {
    if (phase_ != TurnPhase::awaiting_bankruptcy_mortgages || !bankruptcy_ ||
        bankruptcy_->mortgage_recipient != id) {
        throw std::logic_error("No inherited mortgage decision for this player");
    }
    auto next = *this;
    next.settle_bankruptcy_mortgages(id, choices);
    *this = std::move(next);
}

void GameState::finish_bankruptcy_mortgages() {
    auto& context = bankruptcy_.value();
    for (const auto space : context.redeem_after_payment) {
        auto& record = mutable_property(space);
        record.mortgage_principal.reset();
        record.mortgage_interest_due = 0;
    }
    context.redeem_after_payment.clear();
    context.inherited_mortgages.clear();
    context.mortgage_recipient.reset();
    continue_bankruptcy();
}

void GameState::continue_bankruptcy() {
    auto& context = bankruptcy_.value();
    while (!context.auction_queue.empty()) {
        const auto space = context.auction_queue.front();
        context.auction_queue.erase(context.auction_queue.begin());
        AuctionState state{};
        state.space = space;
        const auto anchor = std::find_if(players_.begin(), players_.end(),
            [this](const auto& p) { return p.id == current_player_; });
        const auto start = static_cast<std::size_t>(anchor - players_.begin());
        for (std::size_t offset = 1; offset <= players_.size(); ++offset) {
            const auto& p = players_[(start + offset) % players_.size()];
            if (acquisition_eligible(p.id) && (!p.jailed || rules_.jailed_can_auction)) {
                state.remaining.push_back(p.id);
            }
        }
        if (!state.remaining.empty()) {
            state.next_bidder = state.remaining.front();
            auction_ = std::move(state);
            phase_ = TurnPhase::awaiting_auction;
            return;
        }
    }
    const bool boundary_elimination = context.advanced_elimination || context.voluntary_resignation;
    bankruptcy_.reset();
    if (boundary_elimination) finish_boundary_elimination();
    else if (pending_card_) continue_card_payments();
    else finish_move(false);
}

} // namespace property_game
