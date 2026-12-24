#include "property_game/game_state.hpp"

#include <algorithm>
#include <compare>
#include <functional>
#include <limits>
#include <stdexcept>

namespace property_game {
namespace {
void add_money(Money& sum, Money value) { sum = checked_add(sum, value); }

// Two-word unsigned integer used only for proportional allocation. The
// denominator is at most 28 signed-64-bit face values; no compiler extensions.
struct Wide {
    std::uint64_t high{};
    std::uint64_t low{};
    auto operator<=>(const Wide&) const = default;
    void add(Wide other) {
        const auto old = low;
        low += other.low;
        high += other.high + (low < old ? 1U : 0U);
    }
    void subtract(Wide other) {
        const auto borrow = low < other.low;
        low -= other.low;
        high -= other.high + (borrow ? 1U : 0U);
    }
};

Money proportional(Money cash, Money weight, Wide total) {
    Wide rem;
    std::uint64_t result = 0;
    for (unsigned bit = 63; bit > 0; --bit) {
        rem.add(rem);
        if ((static_cast<std::uint64_t>(cash) >> (bit - 1U)) & 1U)
            rem.add({0, static_cast<std::uint64_t>(weight)});
        result *= 2;
        while (rem >= total) {
            rem.subtract(total);
            ++result;
        }
    }
    return static_cast<Money>(result);
}

std::vector<std::pair<SpaceId, Money>> allocate(const BoardDefinition& board,
                                                std::vector<SpaceId> deeds, Money cash) {
    std::vector<std::pair<SpaceId, Money>> result;
    if (deeds.empty()) return result;
    std::sort(deeds.begin(), deeds.end(), [&](auto a, auto b) {
        return board.position_of(a) < board.position_of(b);
    });
    Wide total;
    for (auto id : deeds) total.add({0, static_cast<std::uint64_t>(board.by_id(id).deed->price)});
    Money assigned = 0;
    for (auto id : deeds) {
        const auto part = total == Wide{} ? cash / static_cast<Money>(deeds.size()) :
            proportional(cash, board.by_id(id).deed->price, total);
        result.emplace_back(id, part);
        assigned = checked_add(assigned, part);
    }
    auto remainder = cash - assigned;
    for (auto& entry : result) {
        if (remainder == 0) break;
        ++entry.second;
        --remainder;
    }
    return result;
}

Money interest_for(Money principal, std::uint32_t rate) {
    const auto r = static_cast<Money>(rate);
    return checked_add((principal / 100) * r, (principal % 100) * r / 100);
}
} // namespace

void increment_stat_counter(std::uint64_t& count) {
    if (count == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Statistics counter exhausted");
    ++count;
}

Money PropertyLedger::operating_return() const {
    // Cancel the expense first to avoid overflow if the final result fits.
    return checked_add(checked_subtract(rent_received, construction_cost), building_resale);
}
Money PropertyLedger::acquisition_adjusted_return() const {
    // Cancel proceeds against each expense before summing the remainder.
    Money rent = rent_received, resale = building_resale;
    Money construction = construction_cost, acquisition = acquisition_cash;
    for (auto* income : {&rent, &resale}) {
        for (auto* cost : {&construction, &acquisition}) {
            const auto offset = std::min(*income, *cost);
            *income -= offset; *cost -= offset;
        }
    }
    return checked_subtract(checked_subtract(checked_add(rent, resale), construction), acquisition);
}

const SquareStatistics& GameState::square_statistics(SpaceId id) const {
    return square_stats_.at(board_.position_of(id));
}
const PlayerFinanceStatistics& GameState::player_statistics(PlayerId id) const {
    (void)player(id);
    return player_stats_.at(static_cast<std::size_t>(id) - 1U);
}
PlayerFinanceStatistics& GameState::mutable_player_statistics(PlayerId id) {
    (void)player(id);
    return player_stats_.at(static_cast<std::size_t>(id) - 1U);
}

void GameState::record_arrival(PlayerId id, SpaceId space) {
    auto& stats = square_stats_.at(board_.position_of(space));
    increment_stat_counter(stats.arrivals);
    increment_stat_counter(stats.player_arrivals.at(static_cast<std::size_t>(id) - 1U));
    if (!stats.ownership_periods.empty() && !stats.ownership_periods.back().ended_at_move)
        increment_stat_counter(stats.ownership_periods.back().arrivals);
}

void GameState::record_property_amount(SpaceId space, Money PropertyLedger::*field, Money amount,
                                       std::optional<std::size_t> period) {
    if (amount == 0) return;
    if (amount < 0 || !board_.by_id(space).deed) throw std::logic_error("Invalid property statistic");
    auto& stats = square_stats_.at(board_.position_of(space));
    if (!period && (stats.ownership_periods.empty() || stats.ownership_periods.back().ended_at_move))
        throw std::logic_error("Property statistic requires ownership period");
    auto& account = period ? stats.ownership_periods.at(*period) : stats.ownership_periods.back();
    add_money(stats.lifetime.*field, amount);
    add_money(account.ledger.*field, amount);
}

void GameState::record_ownership(SpaceId space, std::optional<PlayerId> owner, Money cash, bool noncash) {
    auto& stats = square_stats_.at(board_.position_of(space));
    if (!stats.ownership_periods.empty() && !stats.ownership_periods.back().ended_at_move)
        stats.ownership_periods.back().ended_at_move = completed_moves_;
    if (owner) {
        stats.ownership_periods.push_back({*owner, completed_moves_, std::nullopt, 0, {}});
        record_property_amount(space, &PropertyLedger::acquisition_cash, cash);
        if (noncash) record_property_amount(space, &PropertyLedger::noncash_acquired_face_value,
                                           board_.by_id(space).deed->price);
    }
}

void GameState::record_development(PlayerId id, const std::vector<DevelopmentChange>& changes,
                                   Money refund_paid, bool forced) {
    // Compare serial identities across ALL affected streets, not merely levels.
    // Relocated units are neither new investment nor a sale.
    std::vector<std::uint64_t> before, after;
    std::vector<const DevelopmentChange*> ordered;
    for (const auto& change : changes) {
        if (property(change.space).owner != id) continue;
        ordered.push_back(&change);
        for (const auto& unit : change.before) before.push_back(unit.serial);
        for (const auto& unit : change.after) after.push_back(unit.serial);
    }
    std::sort(before.begin(), before.end());
    std::sort(after.begin(), after.end());
    std::sort(ordered.begin(), ordered.end(), [&](const auto* a, const auto* b) {
        return board_.position_of(a->space) < board_.position_of(b->space);
    });
    Money odd = 0;
    for (const auto* change : ordered) {
        Money cost = 0, nominal = 0, removed_basis = 0;
        for (const auto& unit : change->after)
            if (!std::binary_search(before.begin(), before.end(), unit.serial))
                add_money(cost, unit.cost);
        for (const auto& unit : change->before) {
            if (!std::binary_search(after.begin(), after.end(), unit.serial)) {
                add_money(removed_basis, unit.cost);
                add_money(nominal, unit.cost / 2);
                odd += unit.cost % 2;
                add_money(nominal, odd / 2);
                odd %= 2;
            }
        }
        const auto actual = std::min(refund_paid, nominal);
        refund_paid -= actual;
        record_property_amount(change->space, &PropertyLedger::construction_cost, cost);
        record_property_amount(change->space, &PropertyLedger::building_resale, actual);
        record_property_amount(change->space, &PropertyLedger::building_basis_removed, removed_basis);
        if (forced) {
            record_property_amount(change->space, &PropertyLedger::forced_building_resale, actual);
            record_property_amount(change->space, &PropertyLedger::forced_basis_removed, removed_basis);
        }
    }
    if (refund_paid != 0) throw std::logic_error("Unallocated development refund");
}

void GameState::record_trade_statistics(const TradeTerms& terms, const TradePreview& preview) {
    // record_ownership has already opened each receiving player's period.
    const auto direction = [&](const TradeBundle& outgoing, const TradeBundle& incoming) {
        const auto cash_paid = std::max(Money{0}, outgoing.cash - incoming.cash);
        const auto cash_received = std::max(Money{0}, incoming.cash - outgoing.cash);
        for (const auto& [space, amount] : allocate(board_, incoming.deeds, cash_paid))
            record_property_amount(space, &PropertyLedger::acquisition_cash, amount);
        for (const auto& [space, amount] : allocate(board_, outgoing.deeds, cash_received)) {
            const auto& periods = square_statistics(space).ownership_periods;
            record_property_amount(space, &PropertyLedger::disposition_cash, amount, periods.size() - 2);
        }
        for (const auto space : incoming.deeds)
            if (!outgoing.deeds.empty() || !outgoing.jail_cards.empty())
                record_property_amount(space, &PropertyLedger::noncash_acquired_face_value,
                                       board_.by_id(space).deed->price);
    };
    direction(terms.offered, terms.requested);
    direction(terms.requested, terms.offered);
    for (const auto& mortgage : preview.mortgages) {
        if (mortgage.redeemed) {
            record_property_amount(mortgage.space, &PropertyLedger::mortgage_principal_repaid, mortgage.principal);
            record_property_amount(mortgage.space, &PropertyLedger::mortgage_interest_paid, mortgage.locked_interest);
        } else record_property_amount(mortgage.space, &PropertyLedger::mortgage_transfer_fees, mortgage.payable_now);
    }
    for (const auto& account : preview.accounts)
        record_development(account.player, preview.development, account.development_refund, true);
}

void GameState::record_mortgage_transfer_payment(const CashObligation& debt, Money paid) {
    const auto& context = bankruptcy_.value();
    auto remaining = paid;
    for (const auto space : context.inherited_mortgages) {
        const auto& record = property(space);
        const bool redeem_now = std::find(context.redeem_after_payment.begin(), context.redeem_after_payment.end(),
                                          space) != context.redeem_after_payment.end();
        const auto due = redeem_now ? redemption_cost(space) :
            interest_for(record.mortgage_principal.value(), rules_.mortgage_interest_percent);
        const auto actual = std::min(remaining, due);
        remaining -= actual;
        if (redeem_now && paid == debt.amount) {
            record_property_amount(space, &PropertyLedger::mortgage_principal_repaid, *record.mortgage_principal);
            record_property_amount(space, &PropertyLedger::mortgage_interest_paid, record.mortgage_interest_due);
        } else record_property_amount(space, &PropertyLedger::mortgage_transfer_fees, actual);
    }
    if (remaining != 0) throw std::logic_error("Unallocated mortgage transfer payment");
}

LiquidationEstimate GameState::liquidation_estimate(PlayerId id) const {
    const auto& p = player(id);
    // Full sale returns every piece without needing houses for hotel downgrades.
    const auto plan = plan_full_liquidation(id);
    Money capacity = std::numeric_limits<Money>::max() - p.cash - plan.refund_paid;
    if (bank_.cash_reserve) capacity = std::min(capacity, *bank_.cash_reserve - plan.refund_paid);
    std::vector<Money> candidates;
    for (const auto& space : board_.spaces()) {
        if (!space.deed || property(space.id).owner != id || property(space.id).mortgage_principal) continue;
        const auto principal = space.deed->mortgage_value;
        if (interest_for(principal, rules_.mortgage_interest_percent) <=
            std::numeric_limits<Money>::max() - principal) candidates.push_back(principal);
    }
    std::sort(candidates.begin(), candidates.end(), std::greater<Money>{});
    Money advances = 0;
    bool skipped = false;
    for (const auto principal : candidates) {
        if (principal <= capacity) { capacity -= principal; add_money(advances, principal); }
        else skipped = true;
    }
    return {plan.refund_paid, advances, checked_add(checked_add(p.cash, plan.refund_paid), advances),
            !skipped && plan.refund_due == plan.refund_paid};
}

WealthSnapshot GameState::wealth(PlayerId id) const {
    const auto& p = player(id);
    WealthSnapshot w{};
    w.player = id; w.active = p.active; w.cash = p.cash;
    w.book_net_worth = p.cash;
    for (const auto& space : board_.spaces()) {
        if (!space.deed || property(space.id).owner != id) continue;
        const auto& record = property(space.id);
        ++w.deeds;
        add_money(w.deed_face_value, space.deed->price);
        const auto principal = record.mortgage_principal.value_or(0);
        add_money(w.mortgage_principal, principal);
        add_money(w.redemption_interest, record.mortgage_interest_due);
        add_money(w.book_net_worth, space.deed->price - principal);
        const auto level = record.development_costs.size();
        if (level == rules_.houses_before_hotel + 1U) ++w.hotels;
        else w.houses += static_cast<std::uint32_t>(level);
        for (const auto& unit : record.development_costs) {
            add_money(w.building_basis, unit.cost);
            add_money(w.book_net_worth, unit.cost);
        }
    }
    w.gross_tax_worth = checked_add(checked_add(w.cash, w.deed_face_value), w.building_basis);
    if (pending_debt_ && pending_debt_->payer == id) w.outstanding_debt = pending_debt_->amount;
    w.liquidation = liquidation_estimate(id);
    return w;
}

Money GameState::book_net_worth(PlayerId id) const {
    Money total = player(id).cash;
    for (const auto& space : board_.spaces()) {
        if (!space.deed || property(space.id).owner != id) continue;
        const auto& record = property(space.id);
        add_money(total,space.deed->price-record.mortgage_principal.value_or(0));
        for (const auto& unit : record.development_costs) add_money(total,unit.cost);
    }
    return total;
}

std::vector<RankedWealth> GameState::wealth_ranking() const {
    std::vector<RankedWealth> result;
    for (const auto& p : players_)
        if (p.active) result.push_back({p.id, book_net_worth(p.id), 0});
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.book_net_worth > b.book_net_worth;
    });
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i].rank = i > 0 && result[i].book_net_worth == result[i-1].book_net_worth ? result[i-1].rank : i + 1;
    return result;
}

std::vector<RankedLanding> GameState::top_properties(std::size_t limit) const {
    std::vector<RankedLanding> result;
    for (const auto& s : board_.spaces())
        if (s.deed) result.push_back({s.id, square_statistics(s.id).arrivals});
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.arrivals > b.arrivals; });
    if (result.size() > limit) result.resize(limit);
    return result;
}

} // namespace property_game
