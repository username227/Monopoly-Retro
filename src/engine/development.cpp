#include "property_game/game_state.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace property_game {
namespace {

struct Pieces {
    std::uint64_t houses{};
    std::uint64_t hotels{};
};

void count_pieces(Pieces& pieces, std::size_t level, std::size_t threshold) {
    if (level > threshold + 1) {
        throw std::logic_error("Invalid development level");
    }
    if (level == threshold + 1) {
        ++pieces.hotels;
    } else {
        pieces.houses += level;
    }
}

bool fits(std::optional<std::uint32_t> available, std::uint64_t returned, std::uint64_t required) {
    return !available || required <= static_cast<std::uint64_t>(*available) + returned;
}

std::optional<std::uint32_t> inventory_after(std::optional<std::uint32_t> available,
                                             std::uint64_t returned, std::uint64_t required) {
    if (!available) {
        return std::nullopt;
    }
    if (!fits(available, returned, required)) {
        throw std::logic_error("Insufficient physical building inventory");
    }
    const auto result = static_cast<std::uint64_t>(*available) + returned - required;
    if (result > std::numeric_limits<std::uint32_t>::max()) {
        throw std::overflow_error("Building inventory overflow");
    }
    return static_cast<std::uint32_t>(result);
}

// Half of aggregate actual costs, rounded down once without overflowing the
// intermediate full sum. Used for both ordinary sales and redistribution loss.
Money half_cost(const std::vector<DevelopmentUnit>& removed) {
    Money refund = 0;
    Money remainder = 0;
    for (const auto& unit : removed) {
        refund = checked_add(refund, unit.cost / 2);
        remainder += unit.cost % 2;
        refund = checked_add(refund, remainder / 2);
        remainder %= 2;
    }
    return refund;
}

Money percentage(Money amount, std::uint32_t percent) {
    // Validated 0..100, nonnegative amount.
    const auto p = static_cast<Money>(percent);
    return checked_add((amount / 100) * p, (amount % 100) * p / 100);
}

} // namespace

PropertyState& GameState::mutable_property(SpaceId id) {
    return properties_[board_.position_of(id)].value();
}

bool GameState::liquidation_context(PlayerId id) const noexcept {
    return pending_debt_ && pending_debt_->payer == id &&
           (phase_ == TurnPhase::awaiting_debt || phase_ == TurnPhase::awaiting_jail_fine);
}

void GameState::require_asset_action(PlayerId id, bool allowed_in_jail, bool liquidation, bool construction) const {
    const auto& p = player(id);
    const bool emergency = liquidation && liquidation_context(id);
    const bool ordinary = timing_allows(construction ? rules_.construction_timing : TransactionTiming::before_roll, id, phase_);
    const bool finance = liquidation && financing_player() == id;
    if (!p.active || (!ordinary && !finance) ||
        (p.jailed && !allowed_in_jail && !emergency)) {
        throw std::logic_error("Asset action unavailable in current phase");
    }
}

std::vector<SpaceId> GameState::owned_group(PlayerId id, SpaceId space) const {
    const auto group = board_.by_id(space).deed.value().group;
    std::vector<SpaceId> result;
    for (const auto& entry : board_.spaces()) {
        if (entry.deed && entry.deed->group == group && property(entry.id).owner == id) {
            result.push_back(entry.id);
        }
    }
    return result;
}

bool GameState::complete_group(PlayerId id, SpaceId space) const {
    const auto group = board_.by_id(space).deed.value().group;
    for (const auto& entry : board_.spaces()) {
        if (entry.deed && entry.deed->group == group && property(entry.id).owner != id) {
            return false;
        }
    }
    return true;
}

bool GameState::even_levels(const std::vector<std::size_t>& levels) const {
    if (levels.empty()) {
        return true;
    }
    const auto [low, high] = std::minmax_element(levels.begin(), levels.end());
    return *high - *low <= 1;
}

std::size_t GameState::rent_level(std::size_t units) const noexcept {
    return units == static_cast<std::size_t>(rules_.houses_before_hotel) + 1 ? 5 : units;
}

DevelopmentPlan GameState::make_development_plan(PlayerId id, std::vector<DevelopmentChange> changes,
                                                  Money charge, Money refund_due, bool forced) const {
    Pieces before;
    Pieces after;
    for (const auto& change : changes) {
        count_pieces(before, change.before.size(), rules_.houses_before_hotel);
        count_pieces(after, change.after.size(), rules_.houses_before_hotel);
    }
    if (player(id).cash < charge) {
        throw std::logic_error("Insufficient cash for development");
    }
    Money paid = refund_due;
    if (bank_.cash_reserve) {
        const auto available = checked_add(*bank_.cash_reserve, charge);
        if (refund_due > available && !forced) {
            throw std::logic_error("Finite bank cannot fund voluntary refund");
        }
        paid = std::min(refund_due, available);
    }
    (void)checked_add(checked_subtract(player(id).cash, charge), paid);
    return {id, std::move(changes), charge, refund_due, paid,
            inventory_after(bank_.houses_available, before.houses, after.houses),
            inventory_after(bank_.hotels_available, before.hotels, after.hotels)};
}

void GameState::apply_development(const DevelopmentPlan& plan, bool forced) {
    // Only called on a staged state using a freshly computed plan.
    transfer_cash(plan.player, std::nullopt, plan.charge);
    auto& p = mutable_player(plan.player);
    p.cash = checked_add(p.cash, plan.refund_paid);
    if (bank_.cash_reserve) {
        bank_.cash_reserve = checked_subtract(*bank_.cash_reserve, plan.refund_paid);
    }
    for (const auto& change : plan.changes) {
        auto& record = mutable_property(change.space);
        if (record.owner != plan.player || record.development_costs != change.before) {
            throw std::logic_error("Stale development plan");
        }
        record.development_costs = change.after;
        for (const auto& unit : change.after) {
            last_development_serial_ = std::max(last_development_serial_, unit.serial);
        }
    }
    record_development(plan.player, plan.changes, plan.refund_paid, forced);
    bank_.houses_available = plan.houses_after;
    bank_.hotels_available = plan.hotels_after;
}

// For each retained unit count, all even allocations consist of a common
// floor and exactly total%n extras. Physical requirements are independent of
// which streets receive those extras, including at the hotel boundary.
// Selecting by marginal configured rent is therefore exhaustive with a
// polynomial cost, even for custom groups larger than three streets.
std::optional<std::vector<std::size_t>> GameState::balanced_levels_for_total(
    const std::vector<SpaceId>& group, const std::vector<std::size_t>& caps,
    std::size_t total) const {
    if (group.empty() || caps.size() != group.size()) {
        throw std::logic_error("Invalid balanced development group");
    }
    const auto n = group.size();
    const auto base = total / n;
    const auto extras = total % n;
    const auto threshold = static_cast<std::size_t>(rules_.houses_before_hotel);
    if (base > threshold + 1 ||
        !std::all_of(caps.begin(), caps.end(), [base](auto cap) { return cap >= base; })) {
        return std::nullopt;
    }
    std::vector<std::size_t> eligible;
    if (extras != 0 && base < threshold + 1) {
        for (std::size_t i = 0; i < n; ++i) {
            if (caps[i] > base) {
                eligible.push_back(i);
            }
        }
        const auto potential = [&](std::size_t i, std::size_t level) {
            return std::get<StreetRents>(board_.by_id(group[i]).deed->rents)
                .by_level.at(rent_level(level));
        };
        std::stable_sort(eligible.begin(), eligible.end(), [&](auto a, auto b) {
            const auto delta_a = potential(a, base + 1) - potential(a, base);
            const auto delta_b = potential(b, base + 1) - potential(b, base);
            if (delta_a != delta_b) {
                return delta_a > delta_b;
            }
            return potential(a, base + 1) > potential(b, base + 1);
        });
    }
    if (eligible.size() < extras) {
        return std::nullopt;
    }
    std::vector<std::size_t> levels(n, base);
    for (std::size_t i = 0; i < extras; ++i) {
        ++levels[eligible[i]];
    }
    return levels;
}

std::vector<std::size_t> GameState::best_balanced_levels(
    const std::vector<SpaceId>& group, const std::vector<std::size_t>& caps,
    std::size_t maximum_total) const {
    const auto threshold = static_cast<std::size_t>(rules_.houses_before_hotel);
    Pieces released;
    for (const auto space : group) {
        count_pieces(released, property(space).development_costs.size(), threshold);
    }
    for (auto total = maximum_total;; --total) {
        if (const auto levels = balanced_levels_for_total(group, caps, total)) {
            Pieces needed;
            for (const auto level : *levels) {
                count_pieces(needed, level, threshold);
            }
            if (fits(bank_.houses_available, released.houses, needed.houses) &&
                fits(bank_.hotels_available, released.hotels, needed.hotels)) {
                return *levels;
            }
        }
        if (total == 0) {
            break;
        }
    }
    throw std::logic_error("No feasible development allocation");
}

DevelopmentPlan GameState::plan_redistribution(PlayerId id, SpaceId acquired, bool forced) const {
    if (!rules_.require_even_building || board_.by_id(acquired).kind != SpaceKind::street) {
        return make_development_plan(id, {}, 0, 0, forced);
    }
    const auto group = owned_group(id, acquired);
    std::vector<DevelopmentUnit> units;
    for (const auto space : group) {
        const auto& cost = property(space).development_costs;
        units.insert(units.end(), cost.begin(), cost.end());
    }
    if (units.empty()) {
        return make_development_plan(id, {}, 0, 0, forced);
    }
    std::sort(units.begin(), units.end(), [](const auto& a, const auto& b) { return a.serial < b.serial; });
    const auto levels = best_balanced_levels(group,
        std::vector<std::size_t>(group.size(), static_cast<std::size_t>(rules_.houses_before_hotel) + 1),
        units.size());
    std::vector<DevelopmentChange> changes;
    std::size_t cursor = 0;
    for (std::size_t i = 0; i < group.size(); ++i) {
        const auto& old = property(group[i]).development_costs;
        std::vector<DevelopmentUnit> moved;
        for (std::size_t j = 0; j < levels[i]; ++j) {
            moved.push_back(units.at(cursor++));
        }
        if (old != moved) {
            changes.push_back({group[i], old, std::move(moved)});
        }
    }
    // Preserve the oldest acquired units; remove newest units first if loss is
    // unavoidable. This policy is deterministic even with differing premiums.
    std::vector<DevelopmentUnit> removed;
    for (; cursor < units.size(); ++cursor) {
        removed.push_back(units[cursor]);
    }
    return make_development_plan(id, std::move(changes), 0, half_cost(removed), forced);
}

Money GameState::building_price(SpaceId space) const {
    const auto& schedule = std::get<StreetRents>(board_.by_id(space).deed.value().rents);
    const auto level = property(space).development_costs.size();
    if (level > rules_.houses_before_hotel) {
        throw std::logic_error("Street already has a hotel");
    }
    return level == rules_.houses_before_hotel ? schedule.hotel_cost : schedule.house_cost;
}

DevelopmentPlan GameState::plan_build(PlayerId id, SpaceId space, Money price) const {
    const auto& record = property(space);
    if (board_.by_id(space).kind != SpaceKind::street || record.owner != id ||
        (rules_.require_complete_group && !complete_group(id, space))) {
        throw std::logic_error("Street or complete group not owned");
    }
    const auto minimum = building_price(space);
    if (price < minimum || record.mortgage_principal) {
        throw std::logic_error("Invalid construction on mortgaged street or below cost");
    }
    const auto group = owned_group(id, space);
    std::vector<std::size_t> levels;
    for (const auto member : group) {
        const auto& state = property(member);
        if (state.mortgage_principal) {
            throw std::logic_error("Owned group contains a mortgage");
        }
        levels.push_back(state.development_costs.size() + (member == space ? 1U : 0U));
    }
    if (rules_.require_even_building && !even_levels(levels)) {
        throw std::logic_error("Construction must remain even");
    }
    if (last_development_serial_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("Development serial exhausted");
    }
    auto after = record.development_costs;
    after.push_back({price, last_development_serial_ + 1});
    return make_development_plan(id, {{space, record.development_costs, std::move(after)}}, price, 0, false);
}

DevelopmentPlan GameState::preview_build(PlayerId id, SpaceId space) const {
    require_asset_action(id, rules_.jailed_can_build_sell, false, true);
    if (board_.by_id(space).kind != SpaceKind::street) {
        throw std::logic_error("Only streets can be developed");
    }
    return plan_build(id, space, building_price(space));
}

void GameState::build(PlayerId id, SpaceId space, const DevelopmentPlan& confirmed) {
    const auto plan = preview_build(id, space);
    if (confirmed != plan) {
        throw std::logic_error("Stale construction preview");
    }
    auto next = *this;
    next.apply_development(plan);
    *this = std::move(next);
}

DevelopmentPlan GameState::preview_sell(PlayerId id, SpaceId space) const {
    require_asset_action(id, rules_.jailed_can_build_sell, true, true);
    const auto& record = property(space);
    if (board_.by_id(space).kind != SpaceKind::street || record.owner != id ||
        record.development_costs.empty()) {
        throw std::logic_error("No owned improvements to sell");
    }
    const auto group = owned_group(id, space);
    std::vector<std::size_t> caps;
    for (const auto member : group) {
        caps.push_back(property(member).development_costs.size() - (member == space ? 1U : 0U));
    }
    const bool shortage = record.development_costs.size() == rules_.houses_before_hotel + 1U &&
        bank_.houses_available && *bank_.houses_available < rules_.houses_before_hotel;
    auto levels = caps;
    if (shortage) {
        if (rules_.require_even_building) {
            levels = best_balanced_levels(group, caps, std::accumulate(caps.begin(), caps.end(), std::size_t{0}));
        } else {
            // Other voluntary sales cannot retain more total units than
            // directly downgrading to the available number of houses.
            const auto at = std::find(group.begin(), group.end(), space);
            levels[static_cast<std::size_t>(at - group.begin())] = *bank_.houses_available;
        }
    } else if (rules_.require_even_building && !even_levels(levels)) {
        throw std::logic_error("Sale must leave even development");
    }
    std::vector<DevelopmentChange> changes;
    std::vector<DevelopmentUnit> removed;
    for (std::size_t i = 0; i < group.size(); ++i) {
        const auto& old = property(group[i]).development_costs;
        if (levels[i] != old.size()) {
            auto after = old;
            while (after.size() > levels[i]) {
                removed.push_back(after.back());
                after.pop_back();
            }
            changes.push_back({group[i], old, std::move(after)});
        }
    }
    return make_development_plan(id, std::move(changes), 0, half_cost(removed), liquidation_context(id));
}

void GameState::sell(PlayerId id, SpaceId space, const DevelopmentPlan& confirmed) {
    const auto plan = preview_sell(id, space);
    if (confirmed != plan) {
        throw std::logic_error("Stale sale preview");
    }
    auto next = *this;
    next.apply_development(plan, liquidation_context(id));
    next.verify_auction_reservation(*this);
    *this = std::move(next);
}

void GameState::start_building_auction(PlayerId id, std::vector<BuildingDemand> demand) {
    require_asset_action(id, rules_.jailed_can_build_sell, false, true);
    if (!rules_.auctions_enabled || demand.size() < 2 || demand.size() > players_.size()) {
        throw std::logic_error("No competing building demand");
    }
    const auto own = std::find_if(demand.begin(), demand.end(), [id](const auto& d) { return d.player == id; });
    if (own == demand.end()) {
        throw std::logic_error("Current player must request a building");
    }
    const bool hotel = property(own->space).development_costs.size() == rules_.houses_before_hotel;
    const auto available = hotel ? bank_.hotels_available : bank_.houses_available;
    if (!available || *available == 0 || static_cast<std::size_t>(*available) >= demand.size()) {
        throw std::logic_error("No available scarce piece to auction");
    }
    for (const auto& request : demand) {
        const auto& p = player(request.player);
        if (!p.active || (p.jailed && !rules_.jailed_can_build_sell) ||
            board_.by_id(request.space).kind != SpaceKind::street ||
            (property(request.space).development_costs.size() == rules_.houses_before_hotel) != hotel ||
            std::count_if(demand.begin(), demand.end(), [&](const auto& d) { return d.player == request.player; }) != 1) {
            throw std::logic_error("Invalid competing building demand");
        }
        const auto price = std::max(rules_.auction_opening, building_price(request.space));
        (void)plan_build(request.player, request.space, price);
    }
    // Stable cyclic player order, starting with the current player.
    std::sort(demand.begin(), demand.end(), [](const auto& a, const auto& b) { return a.player < b.player; });
    const auto first = std::find_if(demand.begin(), demand.end(), [id](const auto& d) { return d.player == id; });
    std::rotate(demand.begin(), first, demand.end());
    auto next = *this;
    next.building_auction_ = BuildingAuction{std::move(demand), id, std::nullopt, 0};
    next.building_auction_resume_ = phase_;
    next.phase_ = TurnPhase::awaiting_building_auction;
    *this = std::move(next);
}

std::optional<Money> GameState::minimum_building_bid() const {
    if (!building_auction_) {
        return std::nullopt;
    }
    const auto& auction = *building_auction_;
    const auto request = std::find_if(auction.remaining.begin(), auction.remaining.end(),
        [&](const auto& d) { return d.player == auction.next_bidder; });
    Money minimum = rules_.auction_opening;
    if (auction.leader) {
        if (auction.high_bid > std::numeric_limits<Money>::max() - rules_.auction_increment) {
            return std::nullopt;
        }
        minimum = checked_add(auction.high_bid, rules_.auction_increment);
    }
    return std::max(minimum, building_price(request->space));
}

DevelopmentPlan GameState::preview_building_bid(PlayerId id, Money amount) const {
    const auto minimum = minimum_building_bid();
    if (phase_ != TurnPhase::awaiting_building_auction || !building_auction_ ||
        building_auction_->next_bidder != id || !minimum || amount < *minimum) {
        throw std::logic_error("Invalid or out-of-turn building bid");
    }
    const auto& requests = building_auction_->remaining;
    const auto request = std::find_if(requests.begin(), requests.end(), [id](const auto& d) { return d.player == id; });
    return plan_build(id, request->space, amount);
}

void GameState::advance_building_auction(PlayerId after) {
    auto& auction = building_auction_.value();
    const auto from = std::find_if(players_.begin(), players_.end(), [after](const auto& p) { return p.id == after; });
    const auto position = static_cast<std::size_t>(from - players_.begin());
    for (std::size_t i = 1; i <= players_.size(); ++i) {
        const auto id = players_[(position + i) % players_.size()].id;
        if (auction.leader && auction.leader->player == id) {
            continue;
        }
        if (std::any_of(auction.remaining.begin(), auction.remaining.end(), [id](const auto& d) { return d.player == id; })) {
            auction.next_bidder = id;
            return;
        }
    }
    if (auction.leader) {
        const auto plan = plan_build(auction.leader->player, auction.leader->space, auction.high_bid);
        apply_development(plan);
        increment_stat_counter(mutable_player(auction.leader->player).activity.auctions_won);
    }
    building_auction_.reset();
    phase_ = building_auction_resume_;
    building_auction_resume_ = TurnPhase::awaiting_roll;
    (void)check_alternative_victory();
}

void GameState::bid_building(PlayerId id, Money amount, const DevelopmentPlan& confirmed) {
    const auto plan = preview_building_bid(id, amount);
    if (plan != confirmed) {
        throw std::logic_error("Stale building bid preview");
    }
    auto next = *this;
    auto& auction = *next.building_auction_;
    increment_stat_counter(next.mutable_player(id).activity.auction_bids);
    auction.leader = *std::find_if(auction.remaining.begin(), auction.remaining.end(),
                                  [id](const auto& d) { return d.player == id; });
    auction.high_bid = amount;
    next.advance_building_auction(id);
    *this = std::move(next);
}

void GameState::pass_building(PlayerId id) {
    if (phase_ != TurnPhase::awaiting_building_auction || !building_auction_ ||
        building_auction_->next_bidder != id) {
        throw std::logic_error("Not this player's building auction decision");
    }
    auto next = *this;
    std::erase_if(next.building_auction_->remaining, [id](const auto& d) { return d.player == id; });
    next.advance_building_auction(id);
    *this = std::move(next);
}

Money GameState::redemption_cost(SpaceId space) const {
    const auto& record = property(space);
    if (!record.mortgage_principal) {
        throw std::logic_error("Property has no mortgage");
    }
    return checked_add(*record.mortgage_principal, record.mortgage_interest_due);
}

void GameState::mortgage(PlayerId id, SpaceId space) {
    require_asset_action(id, rules_.jailed_can_mortgage_redeem, true);
    const auto& record = property(space);
    if (record.owner != id || record.mortgage_principal || locked_inherited_mortgage(space)) {
        throw std::logic_error("Property is not an unmortgaged holding");
    }
    for (const auto member : owned_group(id, space)) {
        if (!property(member).development_costs.empty()) {
            throw std::logic_error("Sell owned group improvements before mortgaging");
        }
    }
    const auto principal = board_.by_id(space).deed->mortgage_value;
    const auto interest = percentage(principal, rules_.mortgage_interest_percent);
    (void)checked_add(principal, interest); // reject unrepresentable redemption obligation
    if (bank_.cash_reserve && *bank_.cash_reserve < principal) {
        throw std::logic_error("Finite bank cannot fund mortgage advance");
    }
    auto next = *this;
    auto& deed = next.mutable_property(space);
    deed.mortgage_principal = principal;
    next.record_property_amount(space, &PropertyLedger::mortgage_advances, principal);
    deed.mortgage_interest_due = interest;
    auto& p = next.mutable_player(id);
    p.cash = checked_add(p.cash, principal);
    if (next.bank_.cash_reserve) {
        next.bank_.cash_reserve = checked_subtract(*next.bank_.cash_reserve, principal);
    }
    next.verify_auction_reservation(*this);
    *this = std::move(next);
}

void GameState::redeem(PlayerId id, SpaceId space) {
    require_asset_action(id, rules_.jailed_can_mortgage_redeem, false);
    if (property(space).owner != id) {
        throw std::logic_error("Cannot redeem another player's property");
    }
    const auto cost = redemption_cost(space);
    auto next = *this;
    next.transfer_cash(id, std::nullopt, cost);
    auto& deed = next.mutable_property(space);
    next.record_property_amount(space, &PropertyLedger::mortgage_principal_repaid, *deed.mortgage_principal);
    next.record_property_amount(space, &PropertyLedger::mortgage_interest_paid, deed.mortgage_interest_due);
    deed.mortgage_principal.reset();
    deed.mortgage_interest_due = 0;
    *this = std::move(next);
}

} // namespace property_game
