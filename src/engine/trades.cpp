#include "property_game/game_state.hpp"

#include <algorithm>
#include <compare>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <tuple>

namespace property_game {
namespace {

constexpr std::uint32_t negotiation_limit = 32;

// Cancel opposing flows before arithmetic. A bundle may fund its own
// transaction fees, but no account may end negative or exceed Money.
Money settle_balance(Money before, std::vector<Money> credits, std::vector<Money> debits) {
    for (auto& credit : credits) {
        for (auto& debit : debits) {
            const auto canceled = std::min(credit, debit);
            credit -= canceled;
            debit -= canceled;
        }
    }
    for (const auto debit : debits) {
        if (debit > before) {
            throw std::logic_error("Trade has insufficient final funding");
        }
        before -= debit;
    }
    for (const auto credit : credits) {
        before = checked_add(before, credit);
    }
    return before;
}

Money interest(Money amount, std::uint32_t percent) {
    const auto p = static_cast<Money>(percent);
    return checked_add((amount / 100) * p, (amount % 100) * p / 100);
}

Money refund(const std::vector<DevelopmentUnit>& removed) {
    Money result = 0;
    Money remainder = 0;
    for (const auto& unit : removed) {
        result = checked_add(result, unit.cost / 2);
        remainder += unit.cost % 2;
        result = checked_add(result, remainder / 2);
        remainder %= 2;
    }
    return result;
}

// Exact sum of at most 22 nonnegative signed-64-bit rent values; portable
// two-word comparison avoids overflow or platform-specific __int128.
struct RentTotal {
    std::uint64_t high{};
    std::uint64_t low{};
    auto operator<=>(const RentTotal&) const = default;
    void add(RentTotal other) {
        const auto prior = low;
        low += other.low;
        high += other.high + (low < prior ? 1U : 0U);
    }
};

struct Allocation {
    std::size_t units{};
    RentTotal rent;
    std::array<std::size_t, BoardDefinition::space_count> levels{};
};

bool better(const Allocation& a, const Allocation& b) {
    if (a.units != b.units) {
        return a.units > b.units;
    }
    if (a.rent != b.rent) {
        return a.rent > b.rent;
    }
    return a.levels > b.levels; // earlier board position wins remaining ties
}

struct GroupWork {
    PlayerId owner{};
    std::vector<SpaceId> streets;
    std::vector<DevelopmentUnit> units;
};

// Only groups implicated by the offer matter. The deterministic signature
// changes if ownership, mortgage obligations or development actually change.
bool trade_is_acquisition(const TradeTerms& terms) {
    return !terms.requested.deeds.empty() || !terms.requested.jail_cards.empty();
}

std::uint64_t trade_group_signature(const GameState& g,GroupId goal) {
    std::uint64_t h=UINT64_C(14695981039346656037);
    const auto mix=[&](std::uint64_t value) { h^=value;h*=UINT64_C(1099511628211); };
    for(const auto& space:g.board().spaces()) {
        if(!space.deed || space.deed->group!=goal) continue;
        const auto& p=g.property(space.id);
        mix(static_cast<std::uint64_t>(space.id));
        mix(static_cast<std::uint64_t>(p.owner.value_or(PlayerId{})));
        mix(static_cast<std::uint64_t>(p.mortgage_principal.value_or(0)));
        mix(static_cast<std::uint64_t>(p.mortgage_interest_due));
        mix(p.development_costs.size());
        for(const auto& unit:p.development_costs) mix(static_cast<std::uint64_t>(unit.cost));
    }
    return h;
}

bool same_trade_assets(const TradeTerms& a,const TradeTerms& b) {
    const auto same=[](const TradeBundle& x,const TradeBundle& y) {
        return std::is_permutation(x.deeds.begin(),x.deeds.end(),y.deeds.begin(),y.deeds.end()) &&
            std::is_permutation(x.jail_cards.begin(),x.jail_cards.end(),y.jail_cards.begin(),y.jail_cards.end());
    };
    return same(a.offered,b.offered) && same(a.requested,b.requested) &&
        std::is_permutation(a.mortgage_choices.begin(),a.mortgage_choices.end(),
                            b.mortgage_choices.begin(),b.mortgage_choices.end());
}

bool has_trade_assets(const TradeTerms& terms) {
    return !terms.offered.deeds.empty() || !terms.requested.deeds.empty() ||
        !terms.offered.jail_cards.empty() || !terms.requested.jail_cards.empty();
}

} // namespace

void GameState::redistribute_trade_groups(const std::vector<std::pair<PlayerId, SpaceId>>& groups,
                                          TradePreview& preview) {
    if (!rules_.require_even_building) {
        return;
    }
    const auto threshold = static_cast<std::size_t>(rules_.houses_before_hotel);
    std::vector<GroupWork> work;
    std::set<std::pair<PlayerId, GroupId>> seen;
    std::size_t released_houses = 0;
    std::size_t released_hotels = 0;
    for (const auto& [owner, acquired] : groups) {
        if (board_.by_id(acquired).kind != SpaceKind::street ||
            !seen.emplace(owner, board_.by_id(acquired).deed->group).second) {
            continue;
        }
        GroupWork group{owner, owned_group(owner, acquired), {}};
        for (const auto space : group.streets) {
            const auto& units = property(space).development_costs;
            group.units.insert(group.units.end(), units.begin(), units.end());
            if (units.size() == threshold + 1) {
                ++released_hotels;
            } else {
                released_houses += units.size();
            }
        }
        if (!group.units.empty()) {
            std::sort(group.units.begin(), group.units.end(),
                      [](const auto& a, const auto& b) { return a.serial < b.serial; });
            work.push_back(std::move(group));
        }
    }
    if (work.empty()) {
        return;
    }
    // Across all groups, each physical piece type has at most 22 streets'
    // worth of demand. DP keys are house/hotel counts of the final layouts.
    const auto house_cap = bank_.houses_available
        ? static_cast<std::uint64_t>(*bank_.houses_available) + released_houses
        : std::uint64_t{22} * threshold;
    const auto hotel_cap = bank_.hotels_available
        ? static_cast<std::uint64_t>(*bank_.hotels_available) + released_hotels
        : std::uint64_t{22};
    using Key = std::pair<std::size_t, std::size_t>;
    std::map<Key, Allocation> states;
    states.emplace(Key{0, 0}, Allocation{});
    for (const auto& group : work) {
        std::map<Key, Allocation> next;
        const std::vector<std::size_t> caps(group.streets.size(), threshold + 1);
        for (std::size_t total = 0; total <= group.units.size(); ++total) {
            const auto levels = balanced_levels_for_total(group.streets, caps, total);
            if (!levels) {
                continue;
            }
            Key pieces{0, 0};
            Allocation option;
            option.units = total;
            for (std::size_t i = 0; i < group.streets.size(); ++i) {
                const auto n = (*levels)[i];
                if (n == threshold + 1) {
                    ++pieces.second;
                } else {
                    pieces.first += n;
                }
                const auto pos = board_.position_of(group.streets[i]);
                option.levels[pos] = n;
                const auto amount = std::get<StreetRents>(board_.at_position(pos).deed->rents)
                    .by_level.at(rent_level(n));
                option.rent.add({0, static_cast<std::uint64_t>(amount)});
            }
            for (const auto& [used, previous] : states) {
                const Key combined{used.first + pieces.first, used.second + pieces.second};
                if (combined.first > house_cap || combined.second > hotel_cap) {
                    continue;
                }
                Allocation candidate = previous;
                candidate.units += option.units;
                candidate.rent.add(option.rent);
                for (const auto space : group.streets) {
                    const auto pos = board_.position_of(space);
                    candidate.levels[pos] = option.levels[pos];
                }
                const auto found = next.find(combined);
                if (found == next.end() || better(candidate, found->second)) {
                    next.insert_or_assign(combined, std::move(candidate));
                }
            }
        }
        states = std::move(next);
    }
    if (states.empty()) {
        throw std::logic_error("No feasible simultaneous redistribution");
    }
    const auto best = std::max_element(states.begin(), states.end(), [](const auto& a, const auto& b) {
        return better(b.second, a.second);
    });
    std::array<std::vector<DevelopmentUnit>, 2> removed;
    for (const auto& group : work) {
        std::size_t cursor = 0;
        for (const auto space : group.streets) {
            auto& record = mutable_property(space);
            std::vector<DevelopmentUnit> after;
            const auto level = best->second.levels[board_.position_of(space)];
            for (std::size_t i = 0; i < level; ++i) {
                after.push_back(group.units.at(cursor++));
            }
            if (record.development_costs != after) {
                preview.development.push_back({space, record.development_costs, after});
                record.development_costs = std::move(after);
            }
        }
        const std::size_t account = group.owner == preview.terms.proposer ? 0U : 1U;
        for (; cursor < group.units.size(); ++cursor) {
            removed[account].push_back(group.units[cursor]);
        }
    }
    for (std::size_t i = 0; i < removed.size(); ++i) {
        preview.accounts[i].development_refund = refund(removed[i]);
    }
    if (bank_.houses_available) {
        bank_.houses_available = static_cast<std::uint32_t>(house_cap - best->first.first);
    }
    if (bank_.hotels_available) {
        bank_.hotels_available = static_cast<std::uint32_t>(hotel_cap - best->first.second);
    }
    std::sort(preview.development.begin(), preview.development.end(), [this](const auto& a, const auto& b) {
        return board_.position_of(a.space) < board_.position_of(b.space);
    });
}

TradePreview GameState::stage_trade(const TradeTerms& terms) {
    const auto effective_phase = pending_trade_ ? pending_trade_->resume_phase : phase_;
    const bool debt = effective_phase == TurnPhase::awaiting_debt || effective_phase == TurnPhase::awaiting_jail_fine;
    const bool between = effective_phase == TurnPhase::between_turns &&
        timing_allows(rules_.trade_timing, terms.proposer, effective_phase);
    const bool own_window = effective_phase == TurnPhase::awaiting_turn_end &&
        current_player_ && timing_allows(rules_.trade_timing, *current_player_, effective_phase);
    const auto actor = own_window ? current_player_ : financing_player_for(effective_phase);
    if ((!actor && !between) ||
        terms.proposer == terms.recipient || !player(terms.proposer).active || !player(terms.recipient).active ||
        (!between && actor != terms.proposer && actor != terms.recipient) ||
        (auction_ && auction_->leader && (auction_->leader == terms.proposer || auction_->leader == terms.recipient))) {
        throw std::logic_error("Trade unavailable in current turn");
    }
    if (pending_trade_) {
        const auto& previous = pending_trade_->preview.terms;
        if (!((terms.proposer == previous.proposer && terms.recipient == previous.recipient) ||
              (terms.recipient == previous.proposer && terms.proposer == previous.recipient))) {
            throw std::logic_error("Trade participants cannot change during negotiation");
        }
    } else if (!between && actor != terms.proposer &&
               !(transaction_windows_enabled_ && transaction_boundary(effective_phase) &&
                 rules_.trade_timing != TransactionTiming::before_roll)) {
        throw std::logic_error("Only current player may initiate trade");
    }
    for (const auto id : {terms.proposer, terms.recipient}) {
        if (player(id).jailed && !rules_.jailed_can_trade && !(debt && actor == id)) {
            throw std::logic_error("Player cannot trade while jailed");
        }
    }
    const auto& a = terms.offered;
    const auto& b = terms.requested;
    if (a.cash < 0 || b.cash < 0 ||
        (a.cash == b.cash && a.deeds.empty() && b.deeds.empty() &&
         a.jail_cards.empty() && b.jail_cards.empty())) {
        throw std::logic_error("Empty or invalid trade bundle");
    }
    TradePreview preview{};
    preview.terms = terms;
    preview.accounts[0] = {terms.proposer, player(terms.proposer).cash, 0, 0, 0};
    preview.accounts[1] = {terms.recipient, player(terms.recipient).cash, 0, 0, 0};
    std::set<SpaceId> deeds;
    std::vector<JailReleaseCard> cards;
    const auto validate = [&](PlayerId giver, PlayerId receiver, const TradeBundle& bundle) {
        for (const auto space : bundle.deeds) {
            if (!deeds.insert(space).second || property(space).owner != giver ||
                !acquisition_eligible(receiver) || locked_inherited_mortgage(space)) {
                throw std::logic_error("Duplicate, unowned or ineligible trade deed");
            }
            if (board_.by_id(space).kind == SpaceKind::street) {
                for (const auto member : owned_group(giver, space)) {
                    if (!property(member).development_costs.empty()) {
                        throw std::logic_error("Seller must first sell all owned group improvements");
                    }
                }
            }
        }
        for (const auto& card : bundle.jail_cards) {
            const auto& held = player(giver).jail_cards;
            if (std::find(held.begin(), held.end(), card) == held.end() ||
                std::find(cards.begin(), cards.end(), card) != cards.end()) {
                throw std::logic_error("Duplicate or unheld jail-release card");
            }
            cards.push_back(card);
        }
    };
    validate(terms.proposer, terms.recipient, a);
    validate(terms.recipient, terms.proposer, b);
    std::set<SpaceId> choices;
    for (const auto& decision : terms.mortgage_choices) {
        if (rules_.mortgage_transfer_mode != MortgageTransferMode::historical_choice ||
            (decision.choice != MortgageTransferChoice::redeem && decision.choice != MortgageTransferChoice::retain) ||
            !deeds.contains(decision.space) || !property(decision.space).mortgage_principal ||
            !choices.insert(decision.space).second) {
            throw std::logic_error("Invalid mortgage transfer decision");
        }
    }
    std::vector<std::pair<PlayerId, SpaceId>> groups;
    const auto move_bundle = [&](PlayerId giver, PlayerId receiver, const TradeBundle& bundle, std::size_t account) {
        for (const auto space : bundle.deeds) {
            auto& record = mutable_property(space);
            if (record.mortgage_principal) {
                const auto principal = *record.mortgage_principal;
                const auto locked = record.mortgage_interest_due;
                bool redeem_now = rules_.mortgage_transfer_mode == MortgageTransferMode::immediate_redemption;
                if (rules_.mortgage_transfer_mode == MortgageTransferMode::historical_choice) {
                    const auto decision = std::find_if(terms.mortgage_choices.begin(), terms.mortgage_choices.end(),
                        [space](const auto& d) { return d.space == space; });
                    if (decision == terms.mortgage_choices.end()) {
                        throw std::logic_error("Mortgage recipient must select redemption or retention");
                    }
                    redeem_now = decision->choice == MortgageTransferChoice::redeem;
                }
                Money fee = 0;
                if (redeem_now) {
                    fee = checked_add(principal, locked);
                    record.mortgage_principal.reset();
                    record.mortgage_interest_due = 0;
                } else if (rules_.mortgage_transfer_mode == MortgageTransferMode::historical_choice) {
                    fee = interest(principal, rules_.mortgage_interest_percent);
                }
                preview.accounts[account].mortgage_fees = checked_add(preview.accounts[account].mortgage_fees, fee);
                preview.mortgages.push_back({space, receiver, principal, locked, fee, redeem_now});
            }
            record.owner = receiver;
            record_ownership(space, receiver);
            groups.emplace_back(receiver, space);
        }
        for (const auto& card : bundle.jail_cards) {
            auto& from = mutable_player(giver).jail_cards;
            from.erase(std::find(from.begin(), from.end(), card));
            mutable_player(receiver).jail_cards.push_back(card);
        }
    };
    move_bundle(terms.proposer, terms.recipient, a, 1U);
    move_bundle(terms.recipient, terms.proposer, b, 0U);
    redistribute_trade_groups(groups, preview);
    auto& first = preview.accounts[0];
    auto& second = preview.accounts[1];
    first.cash_after = settle_balance(first.cash_before,
        {b.cash, first.development_refund}, {a.cash, first.mortgage_fees});
    second.cash_after = settle_balance(second.cash_before,
        {a.cash, second.development_refund}, {b.cash, second.mortgage_fees});
    if (debt) {
        const auto& debtor = actor == terms.proposer ? first : second;
        if (debtor.cash_after <= debtor.cash_before) {
            throw std::logic_error("Debt trade must increase debtor's available cash");
        }
    }
    if (bank_.cash_reserve) {
        bank_.cash_reserve = settle_balance(*bank_.cash_reserve,
            {first.mortgage_fees, second.mortgage_fees},
            {first.development_refund, second.development_refund});
    }
    mutable_player(first.player).cash = first.cash_after;
    mutable_player(second.player).cash = second.cash_after;
    record_trade_statistics(terms, preview);
    preview.bank_after = bank_.cash_reserve;
    preview.houses_after = bank_.houses_available;
    preview.hotels_after = bank_.hotels_available;
    return preview;
}

TradePreview GameState::preview_trade(const TradeTerms& terms) const {
    auto next = *this;
    auto preview = next.stage_trade(terms);
    next.verify_auction_reservation(*this);
    return preview;
}

void GameState::propose_trade(const TradeTerms& terms, const TradePreview& confirmed) {
    if (pending_trade_ || phase_ == TurnPhase::awaiting_trade) {
        throw std::logic_error("Trade already pending");
    }
    const auto preview = preview_trade(terms);
    if (preview != confirmed || last_trade_id_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::logic_error("Stale trade preview or offer ID exhausted");
    }
    auto next = *this;
    next.pending_trade_ = TradeOffer{++next.last_trade_id_, 1, phase_, preview};
    next.phase_ = TurnPhase::awaiting_trade;
    *this = std::move(next);
}

bool GameState::can_ai_propose_trade(PlayerId actor, PlayerId peer) const {
    if (!transaction_boundary(phase_) && phase_ != TurnPhase::awaiting_debt &&
        phase_ != TurnPhase::awaiting_jail_fine) return false;
    const bool eligible = transaction_boundary(phase_) ?
        current_player_ == actor && timing_allows(rules_.trade_timing, actor, phase_) : financing_player() == actor;
    if (!eligible || actor == peer || !player(actor).active ||
        !player(peer).active || player(actor).setup.controller == ControllerKind::human ||
        last_trade_id_ == std::numeric_limits<std::uint64_t>::max()) return false;
    const auto debt = pending_debt_ ? pending_debt_->id : std::uint64_t{0};
    if (pending_debt_ && player(actor).cash >= pending_debt_->amount) return false;
    if (!ai_trade_window_ || ai_trade_window_->actor != actor ||
        ai_trade_window_->completed_moves != completed_moves_ || ai_trade_window_->debt_id.value_or(0) != debt)
        return true;
    const auto& peers = ai_trade_window_->approached;
    return std::find(peers.begin(), peers.end(), peer) == peers.end();
}

GroupId GameState::ai_trade_goal(const TradeTerms& terms) const {
    const auto& assets=trade_is_acquisition(terms)?terms.requested:terms.offered;
    GroupId goal{};
    std::tuple<bool,bool,std::size_t,std::size_t> best{};
    for(const auto id:assets.deeds) {
        const auto group=board_.by_id(id).deed.value().group;
        std::size_t total=0,owned=0,after=0;
        for(const auto& space:board_.spaces()) {
            if(!space.deed || space.deed->group!=group) continue;
            ++total;
            const bool held=property(space.id).owner==terms.proposer;
            if(held) ++owned;
            const auto includes=[&](const auto& ids) {
                return std::find(ids.begin(),ids.end(),space.id)!=ids.end();
            };
            if(includes(terms.requested.deeds) || (held && !includes(terms.offered.deeds))) ++after;
        }
        // A completed or already-progressed group is the actual strategic
        // objective, even when a bundle contains unrelated extra deeds.
        const auto rank=std::tuple{after==total && after>owned,after>owned && owned>0,
                                   owned,after};
        if(goal==GroupId{} || rank>best || (rank==best && group<goal)) {
            goal=group;best=rank;
        }
    }
    return goal;
}

bool GameState::repeats_rejected_ai_trade(const TradeTerms& terms) const {
    if(pending_debt_ || !has_trade_assets(terms)) return false;
    if(terms.offered.cash<0 || terms.requested.cash<0) return true;
    const auto goal=ai_trade_goal(terms);
    const auto previous=std::find_if(ai_trade_rebuffs_.begin(),ai_trade_rebuffs_.end(),[&](const auto& r) {
        return r.terms.proposer==terms.proposer && r.terms.recipient==terms.recipient &&
            r.goal==goal && trade_is_acquisition(r.terms)==trade_is_acquisition(terms);
    });
    if(previous==ai_trade_rebuffs_.end() ||
        trade_group_signature(*this,goal)!=previous->group_signature) return false;
    // A refused strategic objective is not reopened merely by cycling
    // compensation bundles. A substantially better actual price or a new
    // reciprocal group completion can justify returning to the negotiation.
    Money scale=1;
    for(const auto* bundle:{&terms.offered,&terms.requested}) {
        for(const auto id:bundle->deeds) scale=std::max(scale,board_.by_id(id).deed.value().price);
        if(!bundle->jail_cards.empty()) scale=std::max(scale,rules_.jail_fine);
    }
    const auto old_net=previous->terms.offered.cash-previous->terms.requested.cash;
    const auto new_net=terms.offered.cash-terms.requested.cash;
    // A recipient now short of cash may genuinely want a cash-generating
    // sale; a recipient who regained purchasing power may want to buy.
    const auto cash=player(terms.recipient).cash;
    if((new_net>0 && previous->peer_cash>=scale && cash<scale) ||
       (new_net<0 && previous->peer_cash<scale && cash>=scale)) return false;
    if(same_trade_assets(terms,previous->terms)) {
        const auto improvement=std::max(Money{1},scale/5);
        if(old_net<=std::numeric_limits<Money>::max()-improvement && new_net>=old_net+improvement)
            return false;
    }
    // A different bundle can bring a genuinely new reciprocal completion.
    const auto completes_for_peer=[&](GroupId group,const TradeTerms& offer) {
        bool found=false,missing=false;
        for(const auto& space:board_.spaces()) {
            if(!space.deed || space.deed->group!=group) continue;
            found=true;
            const auto owner=property(space.id).owner;
            const auto included=[](const auto& ids,SpaceId id) {
                return std::find(ids.begin(),ids.end(),id)!=ids.end();
            };
            if(owner!=terms.recipient) missing=true;
            if(included(offer.requested.deeds,space.id) ||
               (owner!=terms.recipient && !included(offer.offered.deeds,space.id))) return false;
        }
        return found && missing;
    };
    for(const auto id:terms.offered.deeds) {
        const auto group=board_.by_id(id).deed.value().group;
        if(completes_for_peer(group,terms) && !completes_for_peer(group,previous->terms)) return false;
    }
    return true;
}

void GameState::propose_ai_trade(const TradeTerms& terms, const TradePreview& confirmed) {
    if (!can_ai_propose_trade(terms.proposer, terms.recipient))
        throw std::logic_error("Automated trade attempt unavailable");
    auto next = *this;
    const auto debt = pending_debt_ ? pending_debt_->id : std::uint64_t{0};
    if (!next.ai_trade_window_ || next.ai_trade_window_->actor != terms.proposer ||
        next.ai_trade_window_->completed_moves != completed_moves_ || next.ai_trade_window_->debt_id.value_or(0) != debt)
        next.ai_trade_window_ = AiTradeWindow{terms.proposer, completed_moves_, {}, {}};
    if (debt != 0) next.ai_trade_window_->debt_id = debt;
    next.ai_trade_window_->approached.push_back(terms.recipient);
    next.propose_trade(terms, confirmed);
    *this = std::move(next);
}

void GameState::counter_trade(PlayerId id, std::uint64_t offer_id, const TradeTerms& terms,
                              const TradePreview& confirmed) {
    if (phase_ != TurnPhase::awaiting_trade || !pending_trade_ || pending_trade_->id != offer_id ||
        pending_trade_->preview.terms.recipient != id || terms.proposer != id ||
        terms.recipient != pending_trade_->preview.terms.proposer ||
        pending_trade_->round >= negotiation_limit || last_trade_id_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::logic_error("Invalid counteroffer or negotiation limit reached");
    }
    const auto preview = preview_trade(terms);
    if (preview != confirmed) {
        throw std::logic_error("Stale counteroffer preview");
    }
    auto next = *this;
    next.pending_trade_ = TradeOffer{++next.last_trade_id_, pending_trade_->round + 1,
                                    pending_trade_->resume_phase, preview};
    *this = std::move(next);
}

void GameState::end_trade() {
    phase_ = pending_trade_.value().resume_phase;
    pending_trade_.reset();
    if (transaction_boundary(phase_)) (void)check_alternative_victory();
}

void GameState::accept_trade(PlayerId id, std::uint64_t offer_id, const TradePreview& confirmed) {
    if (phase_ != TurnPhase::awaiting_trade || !pending_trade_ || pending_trade_->id != offer_id ||
        pending_trade_->preview.terms.recipient != id || pending_trade_->preview != confirmed) {
        throw std::logic_error("Invalid or stale acceptance");
    }
    auto next = *this;
    const auto result = next.stage_trade(pending_trade_->preview.terms);
    if (result != confirmed) {
        throw std::logic_error("Trade changed since preview");
    }
    next.verify_auction_reservation(*this);
    increment_stat_counter(next.mutable_player(confirmed.terms.proposer).activity.trades);
    increment_stat_counter(next.mutable_player(confirmed.terms.recipient).activity.trades);
    next.end_trade();
    *this = std::move(next);
}

void GameState::reject_trade(PlayerId id, std::uint64_t offer_id) {
    if (phase_ != TurnPhase::awaiting_trade || !pending_trade_ || pending_trade_->id != offer_id ||
        pending_trade_->preview.terms.recipient != id) {
        throw std::logic_error("Invalid or stale rejection");
    }
    auto next = *this;
    const auto& offer=*pending_trade_;
    const auto& terms=offer.preview.terms;
    if(offer.round==1U && transaction_boundary(offer.resume_phase) &&
        ai_trade_window_ && ai_trade_window_->actor==terms.proposer &&
        ai_trade_window_->completed_moves==completed_moves_ &&
        std::find(ai_trade_window_->approached.begin(),ai_trade_window_->approached.end(),id)!=ai_trade_window_->approached.end() &&
        player(terms.proposer).setup.controller!=ControllerKind::human && has_trade_assets(terms)) {
        auto& history=next.ai_trade_rebuffs_;
        const auto goal=ai_trade_goal(terms);
        auto previous=std::find_if(history.begin(),history.end(),[&](const auto& r) {
            return r.terms.proposer==terms.proposer && r.terms.recipient==terms.recipient &&
                r.goal==goal && trade_is_acquisition(r.terms)==trade_is_acquisition(terms);
        });
        const AiTradeRebuff record{terms,trade_group_signature(*this,goal),
            player(terms.proposer).cash,player(terms.recipient).cash,goal};
        if(previous==history.end()) history.push_back(record);
        else *previous=record;
    }
    next.end_trade();
    *this = std::move(next);
}

void GameState::withdraw_trade(PlayerId id, std::uint64_t offer_id) {
    if (phase_ != TurnPhase::awaiting_trade || !pending_trade_ || pending_trade_->id != offer_id ||
        pending_trade_->preview.terms.proposer != id) {
        throw std::logic_error("Invalid or stale withdrawal");
    }
    auto next = *this;
    next.end_trade();
    *this = std::move(next);
}

} // namespace property_game
