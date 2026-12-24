#include "property_game/game_state.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace property_game {
namespace {
Money product(Money value, Money factor) {
    if (factor != 0 && value > std::numeric_limits<Money>::max() / factor)
        throw std::overflow_error("Card amount overflow");
    return value * factor;
}
Money percent(Money value, Money rate) {
    return checked_add(product(value / 100, rate), (value % 100) * rate / 100);
}
const CardDefinition& definition(const DeckState& deck, std::uint64_t id) {
    const auto it = std::find_if(deck.definitions.begin(), deck.definitions.end(),
                                 [id](const auto& card) { return card.id == id; });
    if (it == deck.definitions.end()) throw std::logic_error("Unknown card ID");
    return *it;
}
}

const DeckState& GameState::deck(DeckKind kind) const {
    switch (kind) {
    case DeckKind::chance: return chance_;
    case DeckKind::community_chest: return chest_;
    }
    throw std::invalid_argument("Unknown deck");
}

DeckState& GameState::mutable_deck(DeckKind kind) {
    (void)deck(kind);
    return kind == DeckKind::chance ? chance_ : chest_;
}

void GameState::return_card(JailReleaseCard card, bool after_draw) {
    auto& d = mutable_deck(card.deck);
    (void)definition(d, card.card_id);
    if (std::find(d.order.begin(), d.order.end(), card.card_id) != d.order.end())
        throw std::logic_error("Card already available");
    d.order.push_back(card.card_id);
    if (after_draw && d.shuffle == ShuffleMode::reshuffle_after_draw) shuffle_deck(d);
}

void GameState::release_pending_card() {
    const auto identity = pending_card_.value().identity;
    return_card(identity, true);
    pending_card_.reset();
}

void GameState::continue_card_payments() {
    auto& context = pending_card_.value();
    while (player(context.drawer).active && !context.remaining.empty()) {
        const auto instruction = context.remaining.front();
        context.remaining.erase(context.remaining.begin());
        if (!player(instruction.payer).active ||
            (instruction.recipient && !player(*instruction.recipient).active)) continue;
        const auto debt = new_obligation(instruction.payer, instruction.recipient,
                                         instruction.amount, PaymentCause::card);
        if (player(debt.payer).cash < debt.amount) {
            pending_debt_ = debt;
            phase_ = TurnPhase::awaiting_debt;
            return;
        }
        transfer_cash(debt.payer, debt.recipient, debt.amount);
        record_settlement(debt, debt.amount);
    }
    const auto extra = context.extra_roll && player(context.drawer).active;
    release_pending_card();
    finish_move(extra);
}

void GameState::card_move(PlayerId id, std::size_t destination, bool forward, bool salary,
                          std::uint32_t multiplier) {
    auto& p = mutable_player(id);
    const auto from = board_.position_of(p.location);
    const auto& target = board_.at_position(destination);
    const auto landing = pending_landing_.value();
    release_pending_card();
    record_arrival(id, target.id);
    if (target.kind == SpaceKind::go_to_jail) {
        send_to_jail(p);
        return;
    }
    if (forward && destination <= from) {
        if (p.completed_circuits == std::numeric_limits<std::uint64_t>::max())
            throw std::overflow_error("Circuit counter overflow");
        ++p.completed_circuits;
        if (salary) {
            const auto paid = bank_.cash_reserve ? std::min(*bank_.cash_reserve, rules_.go_salary) : rules_.go_salary;
            p.cash = checked_add(p.cash, paid);
            if (bank_.cash_reserve) *bank_.cash_reserve -= paid;
            last_card_draw_->bank_paid = paid;
            last_card_draw_->bank_shortfall = rules_.go_salary - paid;
            auto& stats = mutable_player_statistics(id);
            stats.salary_received = checked_add(stats.salary_received, paid);
            stats.bank_shortfall = checked_add(stats.bank_shortfall, rules_.go_salary - paid);
            if (rules_.go_landing_bonus && target.kind == SpaceKind::go)
                last_card_draw_->go_bonus = pay_bank_reward(id, rules_.go_salary, &PlayerFinanceStatistics::go_bonus_received);
        }
    }
    p.location = target.id;
    pending_landing_ = PendingLanding{id, target.id, landing.dice, landing.extra_roll, multiplier};
    phase_ = TurnPhase::awaiting_landing;
}

void GameState::execute_card(PlayerId id, const CardDefinition& card) {
    using A = CardAction;
    auto& p = mutable_player(id);
    const auto finish = [&]() {
        const auto extra = pending_card_->extra_roll;
        release_pending_card();
        finish_move(extra);
    };
    const auto bank_credit = [&](Money amount) {
        const auto paid = bank_.cash_reserve ? std::min(*bank_.cash_reserve, amount) : amount;
        p.cash = checked_add(p.cash, paid);
        if (bank_.cash_reserve) *bank_.cash_reserve -= paid;
        last_card_draw_->bank_paid = paid;
        last_card_draw_->bank_shortfall = amount - paid;
        auto& stats = mutable_player_statistics(id);
        stats.card_receipts = checked_add(stats.card_receipts, paid);
        stats.bank_shortfall = checked_add(stats.bank_shortfall, amount - paid);
        finish();
    };
    const auto enqueue = [&](PlayerId payer, std::optional<PlayerId> recipient, Money amount) {
        pending_card_->remaining.push_back({payer, recipient, amount});
    };
    switch (card.action) {
    case A::forward:
        card_move(id, board_.position_of(card.target.value()), true, card.collect_salary, 0);
        break;
    case A::backward: {
        const auto count = board_.spaces().size();
        card_move(id, (board_.position_of(p.location) + count - static_cast<std::size_t>(card.amount)) % count,
                  false, false, 0);
        break;
    }
    case A::next_railroad: case A::next_utility: {
        const auto kind = card.action == A::next_railroad ? SpaceKind::railroad : SpaceKind::utility;
        const auto count = board_.spaces().size();
        const auto from = board_.position_of(p.location);
        for (std::size_t step = 1; step <= count; ++step) {
            const auto pos = (from + step) % count;
            if (board_.at_position(pos).kind == kind) {
                card_move(id, pos, true, card.collect_salary, static_cast<std::uint32_t>(card.amount));
                return;
            }
        }
        throw std::logic_error("No matching card destination");
    }
    case A::jail:
        release_pending_card();
        send_to_jail(p);
        break;
    case A::release_card: {
        p.jail_cards.push_back(pending_card_->identity);
        const auto extra = pending_card_->extra_roll;
        pending_card_.reset();
        finish_move(extra);
        break;
    }
    case A::collect_bank: bank_credit(card.amount); break;
    case A::collect_percent_cash: bank_credit(percent(p.cash, card.amount)); break;
    case A::pay_bank:
        enqueue(id, std::nullopt, card.amount);
        continue_card_payments();
        break;
    case A::repairs: {
        Money amount = 0;
        for (const auto& space : board_.spaces()) {
            if (!space.deed || property(space.id).owner != id) continue;
            const auto units = property(space.id).development_costs.size();
            const auto cost = units > rules_.houses_before_hotel ? card.hotel_amount :
                              product(card.amount, static_cast<Money>(units));
            amount = checked_add(amount, cost);
        }
        enqueue(id, std::nullopt, amount);
        continue_card_payments();
        break;
    }
    case A::collect_each: case A::pay_each: case A::collect_percent_each:
        for (const auto& other : players_) {
            if (!other.active || other.id == id) continue;
            if (card.action == A::pay_each) enqueue(id, other.id, card.amount);
            else enqueue(other.id, id, card.action == A::collect_percent_each ?
                         percent(other.cash, card.amount) : card.amount);
        }
        continue_card_payments();
        break;
    case A::pay_or_chance:
        phase_ = TurnPhase::awaiting_card_choice;
        break;
    }
}

void GameState::draw_from(PlayerId id, DeckKind kind) {
    auto& d = mutable_deck(kind);
    if (card_chain_count_ >= 64 || d.order.empty()) {
        last_card_draw_ = CardDrawResult{kind, std::nullopt,
            card_chain_count_ >= 64 ? CardDrawStatus::chain_limit : CardDrawStatus::empty};
        finish_move(pending_landing_.value().extra_roll);
        return;
    }
    ++card_chain_count_;
    const auto card = definition(d, d.order.front());
    d.order.erase(d.order.begin());
    last_card_draw_ = CardDrawResult{kind, card};
    pending_card_ = PendingCard{id, {kind, card.id}, pending_landing_.value().extra_roll, {}};
    execute_card(id, card);
}

CardDrawResult GameState::draw_card(PlayerId id) {
    require_current(id, TurnPhase::awaiting_landing);
    const auto kind = board_.by_id(pending_landing_.value().space).kind;
    if (kind != SpaceKind::chance && kind != SpaceKind::community_chest)
        throw std::logic_error("Landing is not a card square");
    auto next = *this;
    next.draw_from(id, kind == SpaceKind::chance ? DeckKind::chance : DeckKind::community_chest);
    const auto result = next.last_card_draw_.value();
    *this = std::move(next);
    return result;
}

void GameState::choose_card_action(PlayerId id, CardChoice choice) {
    require_current(id, TurnPhase::awaiting_card_choice);
    auto next = *this;
    const auto identity = next.pending_card_.value().identity;
    const auto card = definition(next.deck(identity.deck), identity.card_id);
    if (choice == CardChoice::pay) {
        next.pending_card_->remaining.push_back({id, std::nullopt, card.amount});
        next.continue_card_payments();
    } else if (choice == CardChoice::draw_chance) {
        next.release_pending_card();
        next.draw_from(id, DeckKind::chance);
    } else throw std::invalid_argument("Unknown card choice");
    *this = std::move(next);
}

void GameState::use_jail_card(PlayerId id, JailReleaseCard card) {
    require_current(id, TurnPhase::awaiting_roll);
    auto next = *this;
    auto& p = next.mutable_player(id);
    const auto it = std::find(p.jail_cards.begin(), p.jail_cards.end(), card);
    if (!p.jailed || it == p.jail_cards.end()) throw std::logic_error("No owned jail pass usable");
    p.jail_cards.erase(it);
    next.return_card(card, false);
    p.jailed = false;
    p.failed_jail_rolls = 0;
    *this = std::move(next);
}

} // namespace property_game
