#include "save_codec.hpp"
#include "property_game/session_save.hpp"
#include "property_game/rule_configuration.hpp"

#include <algorithm>
#include <bit>
#include <fstream>
#include <limits>
#include <type_traits>
#include <utility>

namespace property_game {
namespace {

constexpr std::array<std::uint8_t, 8> magic{{'P','T','G','S','A','V','E',0}};
constexpr std::array<std::uint8_t, 8> configuration_magic{{'P','T','R','C','O','N','F',0}};
constexpr std::size_t header_size = 32;
constexpr std::uint64_t collection_limit = 1000000;
constexpr std::uint64_t string_limit = 1024U * 1024U;

[[noreturn]] void invalid(const char* message) { throw SaveError(message); }

std::uint64_t checksum(std::span<const std::uint8_t> bytes) {
    // FNV-1a, explicit unsigned modulo-2^64 arithmetic.
    std::uint64_t h = UINT64_C(14695981039346656037);
    for (const auto byte : bytes) { h ^= byte; h *= UINT64_C(1099511628211); }
    return h;
}

template<class T> struct IsOptional : std::false_type {};
template<class T> struct IsOptional<std::optional<T>> : std::true_type {};
template<class T> struct IsVector : std::false_type {};
template<class T> struct IsVector<std::vector<T>> : std::true_type {};
template<class T> struct IsArray : std::false_type {};
template<class T, std::size_t N> struct IsArray<std::array<T,N>> : std::true_type {};
template<class T> struct IsVariant : std::false_type {};
template<class... T> struct IsVariant<std::variant<T...>> : std::true_type {};

// Schema v1 field order is intentional. Never add/reorder fields within
// this version; introduce a new version and explicit migration instead.
template<class A> void visit(A& a, StreetRents& v) { a(v.house_cost, v.hotel_cost, v.by_level); }
template<class A> void visit(A& a, RailroadRents& v) { a(v.by_count); }
template<class A> void visit(A& a, UtilityRents& v) { a(v.dice_multiplier); }
template<class A> void visit(A& a, DeedDefinition& v) { a(v.group, v.price, v.mortgage_value, v.rents); }
template<class A> void visit(A& a, SpaceDefinition& v) { a(v.id, v.kind, v.name, v.deed); }
template<class A> void visit(A& a, TaxDefaults& v) { a(v.income_flat, v.historical_income_percent, v.historical_luxury, v.modern_luxury); }
template<class A> void visit(A& a, DiceRoll& v) { a(v.first, v.second); }
template<class A> void visit(A& a, CardDefinition& v) { a(v.id, v.description, v.action, v.amount, v.hotel_amount, v.target, v.collect_salary); }
template<class A> void visit(A& a, DeckSetup& v) { a(v.edition, v.shuffle, v.custom_cards); }
template<class A> void visit(A& a, DeckState& v) { a(v.kind, v.edition, v.shuffle, v.definitions, v.order, v.random); }
template<class A> void visit(A& a, JailReleaseCard& v) { a(v.deck, v.card_id); }
template<class A> void visit(A& a, CardDrawResult& v) { a(v.deck, v.card, v.status, v.bank_paid, v.bank_shortfall); }
template<class A> void visit(A& a, PropertyLedger& v) { a(v.rent_received, v.rent_written_off, v.acquisition_cash, v.disposition_cash, v.construction_cost, v.building_resale, v.forced_building_resale, v.building_basis_removed, v.forced_basis_removed, v.mortgage_advances, v.mortgage_principal_repaid, v.mortgage_interest_paid, v.mortgage_transfer_fees, v.mortgage_principal_written_off, v.noncash_acquired_face_value); }
template<class A> void visit(A& a, OwnershipPeriod& v) { a(v.owner, v.acquired_at_move, v.ended_at_move, v.arrivals, v.ledger); }
template<class A> void visit(A& a, SquareStatistics& v) { a(v.arrivals, v.player_arrivals, v.lifetime, v.ownership_periods); }
template<class A> void visit(A& a, PlayerFinanceStatistics& v) { a(v.rent_paid, v.rent_received, v.taxes_paid, v.jail_fines_paid, v.card_payments, v.card_receipts, v.salary_received, v.bank_shortfall, v.completed_moves); }
template<class A> void visit(A& a, PlayerActivityStatistics& v) { a(v.dice_totals,v.doubles,v.jail_entries,v.jail_rolls,v.turns,v.auction_bids,v.auctions_won,v.trades,v.complete); }
template<class A> void visit(A& a, RentOrigin& v) { a(v.space, v.period); }
template<class A> void visit(A& a, AdvancedPlayerSettings& v) { a(v.never_sell, v.sell_willingness, v.luck_direction, v.luck_probability, v.luck_activations_remaining, v.luck_candidates, v.observant, v.cheat_probability, v.cheats_left, v.colour, v.stupid, v.unmortgage); }
template<class A> void visit(A& a, AuditEntry& v) { a(v.sequence, v.completed_moves, v.kind, v.turn_player, v.affected_player, v.field, v.before, v.after); }
template<class A> void visit(A& a, StalemateNotice& v) { a(v.id, v.kind, v.manual, v.warning_seconds); }
template<class A> void visit(A& a, StalemateCounters& v) { a(v.first_moves, v.first_initial_check_done, v.second_moves, v.second_due); }
template<class A> void visit(A& a, DiagnosticEvent& v) { a(v.completed_moves, v.message); }
template<class A> void visit(A& a, OrderRoll& v) { a(v.player, v.dice); }
template<class A> void visit(A& a, PendingLanding& v) { a(v.player, v.space, v.dice, v.extra_roll, v.card_rent_multiplier); }
template<class A> void visit(A& a, PendingJailFine& v) { a(v.player, v.amount, v.movement_roll); }
template<class A> void visit(A& a, CashObligation& v) { a(v.id, v.payer, v.recipient, v.amount, v.cause, v.rent_origin); }
template<class A> void visit(A& a, PendingRentChallenge& v) { a(v.obligation,v.elapsed_ms); }
template<class A> void visit(A& a, CardPaymentInstruction& v) { a(v.payer, v.recipient, v.amount); }
template<class A> void visit(A& a, PendingCard& v) { a(v.drawer, v.identity, v.extra_roll, v.remaining); }
template<class A> void visit(A& a, AuctionState& v) { a(v.space, v.remaining, v.next_bidder, v.leader, v.high_bid); }
template<class A> void visit(A& a, AiPersonality& v) { a(v.name, v.difficulty, v.preferences); }
template<class A> void visit(A& a, PlayerSetup& v) { a(v.name, v.controller, v.personality_id); }
template<class A> void visit(A& a, SetupRules& v) { a(v.starting_cash, v.go_salary, v.jail_fine, v.jail_attempt_limit, v.dice_sides, v.house_limit, v.hotel_limit, v.bank_budget, v.auctions_enabled, v.auction_opening, v.auction_increment, v.first_circuit_required, v.jailed_can_auction, v.jailed_receive_rent, v.group_bonus_includes_mortgages, v.utility_roll_mode, v.income_tax_mode, v.income_flat, v.income_percent, v.modern_luxury_tax, v.luxury_tax, v.require_complete_group, v.require_even_building, v.houses_before_hotel, v.jailed_can_build_sell, v.jailed_can_mortgage_redeem, v.mortgage_interest_percent, v.mortgage_transfer_mode, v.jailed_can_trade, v.bankruptcy_auctions_enabled, v.continue_with_sole_survivor, v.advanced_controls_enabled, v.first_stalemate_enabled, v.second_stalemate_enabled, v.diagnostic_log_enabled, v.chance_deck, v.community_chest_deck); }
template<class A> void visit(A& a, PlayerState& v) { a(v.id, v.setup, v.location, v.cash, v.active, v.jailed, v.failed_jail_rolls, v.completed_circuits, v.jail_cards, v.advanced, v.next_throw); }
template<class A> void visit(A& a, DevelopmentUnit& v) { a(v.cost, v.serial); }
template<class A> void visit(A& a, PropertyState& v) { a(v.owner, v.mortgage_principal, v.development_costs, v.mortgage_interest_due); }
template<class A> void visit(A& a, DevelopmentChange& v) { a(v.space, v.before, v.after); }
template<class A> void visit(A& a, DevelopmentPlan& v) { a(v.player, v.changes, v.charge, v.refund_due, v.refund_paid, v.houses_after, v.hotels_after); }
template<class A> void visit(A& a, BuildingDemand& v) { a(v.player, v.space); }
template<class A> void visit(A& a, BuildingAuction& v) { a(v.remaining, v.next_bidder, v.leader, v.high_bid); }
template<class A> void visit(A& a, TradeBundle& v) { a(v.cash, v.deeds, v.jail_cards); }
template<class A> void visit(A& a, MortgageDecision& v) { a(v.space, v.choice); }
template<class A> void visit(A& a, TradeTerms& v) { a(v.proposer, v.recipient, v.offered, v.requested, v.mortgage_choices); }
template<class A> void visit(A& a, TradeAccount& v) { a(v.player, v.cash_before, v.cash_after, v.mortgage_fees, v.development_refund); }
template<class A> void visit(A& a, MortgageTransfer& v) { a(v.space, v.recipient, v.principal, v.locked_interest, v.payable_now, v.redeemed); }
template<class A> void visit(A& a, TradePreview& v) { a(v.terms, v.accounts, v.development, v.mortgages, v.bank_after, v.houses_after, v.hotels_after); }
template<class A> void visit(A& a, AiTradeWindow& v) { a(v.actor, v.completed_moves, v.debt_id, v.approached); }
template<class A> void visit(A& a, AiTradeRebuff& v) { a(v.terms,v.group_signature,v.actor_cash,v.peer_cash); }
template<class A> void visit(A& a, TradeOffer& v) { a(v.id, v.round, v.resume_phase, v.preview); }
template<class A> void visit(A& a, DebtSettlement& v) { a(v.obligation, v.paid, v.written_off); }
template<class A> void visit(A& a, BankruptcyPreview& v) { a(v.debt, v.liquidation, v.cash_to_creditor, v.written_off, v.deeds, v.jail_cards, v.redistribution, v.redistribution_refund_due, v.redistribution_refund_paid); }
template<class A> void visit(A& a, BankruptcyContext& v) { a(v.auction_queue, v.mortgage_recipient, v.inherited_mortgages, v.redeem_after_payment, v.advanced_elimination); }
template<class A> void visit(A& a, SpeedRollState& v) { a(v.player,v.dice,v.face,v.express_pending,v.extra_roll); }
template<class A> void visit(A& a, VictoryState& v) { a(v.kind, v.winner); }
template<class A> void visit(A& a, CompetitiveSeatResult& v) {
    a(v.player,v.name,v.human_profile_id,v.controller,v.controller_type_changed,v.active,v.cash,v.net_worth,v.finance,
        v.finance.go_bonus_received,v.finance.snake_eyes_received,v.finance.parking_fixed_received,v.finance.parking_jackpot_received,v.personality_id,v.personality);
}
template<class A> void visit(A& a, CompetitiveResult& v) {
    a(v.outcome.kind,v.outcome.winner,v.outcome.reason,v.outcome.shared_winners,v.completed_moves,v.elapsed_ms,v.audit_entries,v.exact,v.seats,v.squares);
}
template<class A> void visit(A& a, BankState& v) { a(v.cash_reserve, v.parking_escrow, v.houses_available, v.hotels_available); }

template<class E> constexpr auto enum_max() {
    if constexpr (std::is_same_v<E, ControllerKind>) return ControllerKind::predefined_ai;
    else if constexpr (std::is_same_v<E, AiDifficulty>) return AiDifficulty::hard;
    else if constexpr (std::is_same_v<E, TurnPhase>) return TurnPhase::between_turns;
    else if constexpr (std::is_same_v<E, TransactionTiming>) return TransactionTiming::between_and_own_turn;
    else if constexpr (std::is_same_v<E, SpeedFace>) return SpeedFace::express;
    else if constexpr (std::is_same_v<E, SpaceKind>) return SpaceKind::luxury_tax;
    else if constexpr (std::is_same_v<E, DeckKind>) return DeckKind::community_chest;
    else if constexpr (std::is_same_v<E, CardEdition>) return CardEdition::custom;
    else if constexpr (std::is_same_v<E, ShuffleMode>) return ShuffleMode::reshuffle_after_draw;
    else if constexpr (std::is_same_v<E, CardAction>) return CardAction::collect_percent_cash;
    else if constexpr (std::is_same_v<E, CardDrawStatus>) return CardDrawStatus::chain_limit;
    else if constexpr (std::is_same_v<E, MortgageTransferMode>) return MortgageTransferMode::defer;
    else if constexpr (std::is_same_v<E, MortgageTransferChoice>) return MortgageTransferChoice::retain;
    else if constexpr (std::is_same_v<E, IncomeTaxMode>) return IncomeTaxMode::lower;
    else if constexpr (std::is_same_v<E, UtilityRollMode>) return UtilityRollMode::fresh;
    else if constexpr (std::is_same_v<E, PaymentCause>) return PaymentCause::card;
    else if constexpr (std::is_same_v<E, VictoryKind>) return VictoryKind::shared;
    else if constexpr (std::is_same_v<E, VictoryMode>) return VictoryMode::timed;
    else if constexpr (std::is_same_v<E, VictoryReason>) return VictoryReason::time_limit;
    else if constexpr (std::is_same_v<E, LuckDirection>) return LuckDirection::unlucky;
    else if constexpr (std::is_same_v<E, AuditKind>) return AuditKind::controller_substitution;
    else if constexpr (std::is_same_v<E, StalemateKind>) return StalemateKind::cash_and_buildings;
    else {
        static_assert(std::is_same_v<E, SpaceId> || std::is_same_v<E, PlayerId> || std::is_same_v<E, GroupId>);
        return static_cast<E>(std::numeric_limits<std::underlying_type_t<E>>::max());
    }
}

template<bool Reading> class Archive {
public:
    SaveBytes output;
    std::span<const std::uint8_t> input;
    std::size_t offset{};
    explicit Archive(std::span<const std::uint8_t> bytes = {}) : input(bytes) {}
    template<class... T> void operator()(T&... values) { (field(values), ...); }
    [[nodiscard]] std::size_t remaining() const { return input.size() - offset; }

private:
    void byte(std::uint8_t& v) {
        if constexpr (Reading) {
            if (remaining() == 0) invalid("Truncated save payload");
            v = input[offset++];
        } else {
            if (output.size() >= maximum_save_bytes - header_size) invalid("Save exceeds size limit");
            output.push_back(v);
        }
    }
    void number(std::uint64_t& v) {
        if constexpr (Reading) v = 0;
        for (unsigned i = 0; i < 8U; ++i) {
            auto b = static_cast<std::uint8_t>(v >> (8U * i));
            byte(b);
            if constexpr (Reading) v |= static_cast<std::uint64_t>(b) << (8U * i);
        }
    }
    template<std::size_t I = 0, class V> void select(V& v, std::uint64_t index) {
        if constexpr (I == std::variant_size_v<V>) invalid("Invalid save variant");
        else if (index == I) { v.template emplace<I>(); field(std::get<I>(v)); }
        else select<I+1>(v,index);
    }
    template<class T> void field(T& v) {
        if constexpr (std::is_same_v<T,bool>) {
            std::uint8_t b = v ? 1U : 0U;
            byte(b);
            if constexpr (Reading) {
                if (b > 1U) invalid("Invalid save boolean");
                v = b != 0;
            }
        } else if constexpr (std::is_integral_v<T>) {
            std::uint64_t n;
            if constexpr (std::is_signed_v<T>) n = std::bit_cast<std::uint64_t>(static_cast<std::int64_t>(v));
            else n = static_cast<std::uint64_t>(v);
            number(n);
            if constexpr (Reading) {
                if constexpr (std::is_signed_v<T>) {
                    const auto s = std::bit_cast<std::int64_t>(n);
                    if (s < std::numeric_limits<T>::min() || s > std::numeric_limits<T>::max()) invalid("Save integer outside range");
                    v = static_cast<T>(s);
                } else {
                    if (n > std::numeric_limits<T>::max()) invalid("Save integer outside range");
                    v = static_cast<T>(n);
                }
            }
        } else if constexpr (std::is_enum_v<T>) {
            // All persisted enumerator codes are nonnegative.
            auto raw = static_cast<std::uint64_t>(v);
            number(raw);
            if (raw > static_cast<std::uint64_t>(enum_max<T>())) invalid("Unknown save enum");
            if constexpr (Reading) v = static_cast<T>(raw);
        } else if constexpr (std::is_same_v<T,std::string>) {
            auto n = static_cast<std::uint64_t>(v.size());
            number(n);
            if (n > string_limit) invalid("Save string exceeds limit");
            if constexpr (Reading) {
                if (n > remaining()) invalid("Truncated save string");
                v.assign(reinterpret_cast<const char*>(input.data() + offset), static_cast<std::size_t>(n));
                offset += static_cast<std::size_t>(n);
            } else {
                if (n > maximum_save_bytes - header_size - output.size()) invalid("Save exceeds size limit");
                for (const char ch : v) output.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(ch)));
            }
        } else if constexpr (IsOptional<T>::value) {
            bool present = v.has_value();
            field(present);
            if constexpr (Reading) {
                if (present) v.emplace(); else v.reset();
            }
            if (present) field(*v);
        } else if constexpr (IsVector<T>::value) {
            auto n = static_cast<std::uint64_t>(v.size());
            number(n);
            if (n > collection_limit) invalid("Save collection exceeds limit");
            if constexpr (Reading) {
                if (n > remaining()) invalid("Truncated save collection");
                v.clear();
                // Read incrementally rather than allocating based on untrusted length.
                for (std::uint64_t i = 0; i < n; ++i) {
                    typename T::value_type item{};
                    field(item);
                    v.push_back(std::move(item));
                }
            } else for (auto& item : v) field(item);
        } else if constexpr (IsArray<T>::value) {
            for (auto& item : v) field(item);
        } else if constexpr (IsVariant<T>::value) {
            auto index = static_cast<std::uint64_t>(v.index());
            number(index);
            if constexpr (Reading) select(v,index);
            else std::visit([this](auto& item){ field(item); },v);
        } else if constexpr (std::is_same_v<T,DiceGenerator>) {
            auto state = v.state();
            number(state);
            if constexpr (Reading) v = DiceGenerator(state);
        } else visit(*this,v);
    }
};

void header_number(SaveBytes& out, std::uint64_t n) {
    for (unsigned i=0; i<8U; ++i) out.push_back(static_cast<std::uint8_t>(n >> (8U*i)));
}
std::uint64_t header_number(std::span<const std::uint8_t> bytes, std::size_t pos) {
    std::uint64_t n=0;
    for (unsigned i=0; i<8U; ++i) n |= static_cast<std::uint64_t>(bytes[pos+i]) << (8U*i);
    return n;
}
} // namespace

template<class A> void SaveCodec::fields(A& ar, GameState& g) {
    // The board, rules, player snapshots and deck definitions precede this
    // block so board/rules can be constructed and validated before hydration.
    ar(g.properties_, g.bank_, g.square_stats_, g.player_stats_,
       g.phase_, g.current_player_, g.completed_moves_, g.initial_seed_,
       g.dice_, g.intervention_rng_, g.audit_history_, g.diagnostic_events_,
       g.stalemate_counters_, g.pending_stalemate_, g.last_stalemate_id_,
       g.pending_card_, g.last_card_draw_, g.card_chain_count_,
       g.order_candidates_, g.order_rolls_, g.consecutive_doubles_,
       g.pending_landing_, g.pending_jail_fine_, g.auction_, g.pending_debt_,
       g.last_obligation_id_, g.last_debt_settlement_, g.bankruptcy_,
       g.last_bankruptcy_, g.returned_jail_cards_, g.victory_,
       g.last_development_serial_, g.building_auction_, g.pending_trade_, g.last_trade_id_);
}
// Append extensions rather than modifying the established v1 field order.
template<class A> void SaveCodec::fields_v2(A& ar, GameState& g) {
    ar(g.rules_.free_parking_fixed_reward, g.rules_.free_parking_tax_jackpot,
       g.rules_.go_landing_bonus, g.rules_.snake_eyes_reward);
    for (auto& s : g.player_stats_)
        ar(s.go_bonus_received, s.snake_eyes_received, s.parking_fixed_received, s.parking_jackpot_received);
    if (g.last_card_draw_)
        ar(g.last_card_draw_->go_bonus.paid, g.last_card_draw_->go_bonus.shortfall);
}
template<class A> void SaveCodec::fields_v3(A& ar, GameState& g) {
    if (g.bankruptcy_) ar(g.bankruptcy_->voluntary_resignation);
}
template<class A> void SaveCodec::fields_v4(A& ar, GameState& g) {
    ar(g.rules_.starting_deeds_per_player,g.rules_.starting_deeds_paid,g.rules_.victory_mode,
       g.rules_.time_limit_ms,g.timer_.elapsed_ms,g.timer_.paused,g.victory_.reason,g.victory_.shared_winners);
}
template<class A> void SaveCodec::fields_v5(A& ar, GameState& g) {
    ar(g.rules_.speed_die_enabled,g.rules_.speed_die_extra_cash,g.speed_rng_,g.speed_roll_);
}
SaveBytes SaveCodec::encode(const GameState& game) {
    validate(game); // do not replace a usable save with an invalid snapshot
    auto g = game; // codec never mutates the authoritative state
    Archive<false> ar;
    auto profile = g.board_.profile_id();
    auto version = g.board_.version();
    auto currency = g.board_.currency();
    auto spaces = g.board_.spaces();
    auto taxes = g.board_.taxes();
    ar(profile,version,currency,spaces,taxes,g.rules_,g.players_,g.chance_,g.chest_);
    fields(ar,g);
    fields_v2(ar,g);
    fields_v3(ar,g);
    fields_v4(ar,g);
    fields_v5(ar,g);
    for(auto& p:g.players_) ar(p.personality);
    ar(g.ai_trade_window_);
    ar(g.luck_rng_);
    ar(g.rules_.cheating_enabled,g.rules_.max_cheat_attempts,g.cheating_rng_,g.pending_rent_challenge_);
    ar(g.rules_.construction_timing,g.rules_.trade_timing,g.transaction_windows_enabled_,g.building_auction_resume_);
    ar(g.ai_trade_rebuffs_);
    for(auto& rebuff:g.ai_trade_rebuffs_) ar(rebuff.goal);
    ar(g.pending_rent_decision_);
    for(auto& p:g.players_) ar(p.setup.human_profile_id,p.controller_type_changed);
    ar(g.competitive_result_);
    for(auto& p:g.players_) ar(p.custom_ai,p.activity);
    if(g.competitive_result_) for(auto& seat:g.competitive_result_->seats) ar(seat.custom_ai,seat.activity);
    ar(g.ai_trade_initiators_);
    SaveBytes out(magic.begin(),magic.end());
    header_number(out,save_format_version);
    header_number(out,static_cast<std::uint64_t>(ar.output.size()));
    header_number(out,checksum(ar.output));
    out.insert(out.end(),ar.output.begin(),ar.output.end());
    return out;
}
GameState SaveCodec::decode(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < header_size || bytes.size() > maximum_save_bytes ||
        !std::equal(magic.begin(),magic.end(),bytes.begin())) invalid("Not a supported property game save");
    const auto format = header_number(bytes,8);
    if (format < 1 || format > save_format_version) invalid("Unsupported save version");
    const auto body = bytes.subspan(header_size);
    if (header_number(bytes,16) != body.size()) invalid("Save length mismatch");
    if (header_number(bytes,24) != checksum(body)) invalid("Save checksum mismatch");
    Archive<true> ar(body);
    std::string profile,currency;
    std::uint32_t version{};
    BoardDefinition::Spaces spaces{};
    TaxDefaults taxes{};
    SetupRules rules{};
    std::vector<PlayerState> players;
    DeckState chance{DeckKind::chance,CardEdition::original,ShuffleMode::cycle,{},{},DiceGenerator(0)};
    DeckState chest{DeckKind::community_chest,CardEdition::original,ShuffleMode::cycle,{},{},DiceGenerator(0)};
    ar(profile,version,currency,spaces,taxes,rules,players,chance,chest);
    validate_rule_values(rules);
    if (players.size() < GameState::min_players || players.size() > GameState::max_players)
        invalid("Invalid saved setup");
    BoardDefinition board(std::move(profile),version,std::move(currency),std::move(spaces),taxes);
    // Validate the complete captured definitions as custom decks, without
    // depending on a potentially changed built-in edition in a later build.
    auto bootstrap = rules;
    bootstrap.starting_cash = 0; // an advanced edit can reduce total supply
    bootstrap.bank_budget.reset();
    bootstrap.chance_deck = {CardEdition::custom,chance.shuffle,chance.definitions};
    bootstrap.community_chest_deck = {CardEdition::custom,chest.shuffle,chest.definitions};
    std::vector<PlayerSetup> setups;
    for (const auto& p : players) {
        // Saved AI identity and current policy are hydrated below, not looked
        // up afresh from a possibly different profile collection.
        auto setup=p.setup;
        setup.controller=ControllerKind::human;
        setup.personality_id.reset();
        setups.push_back(std::move(setup));
    }
    GameState g(std::move(board),std::move(bootstrap),std::move(setups),0);
    g.rules_ = std::move(rules);
    g.players_ = std::move(players);
    g.chance_ = std::move(chance);
    g.chest_ = std::move(chest);
    fields(ar,g);
    if (format >= 2) fields_v2(ar,g);
    if (format >= 3) fields_v3(ar,g);
    if (format >= 4) fields_v4(ar,g);
    if (format >= 5) fields_v5(ar,g);
    else g.speed_rng_ = DiceGenerator(g.initial_seed_ ^ UINT64_C(0xe9c7b149d62a830f));
    if (format < 6 && std::any_of(g.audit_history_.begin(),g.audit_history_.end(),
        [](const auto& a){return a.kind == AuditKind::rule_change;}))
        invalid("Rule-change history requires save version six");
    if (format>=7) {
        for(auto& p:g.players_) ar(p.personality);
    } else {
        // Earlier formats captured current policy but had no resolved AI
        // identity. Keep those policy values and derive metadata once.
        for(auto& p:g.players_) {
            const auto settings=p.advanced;
            if(p.setup.controller==ControllerKind::predefined_ai && !p.setup.personality_id)
                invalid("Missing predefined personality ID");
            g.initialize_personality(p);
            p.advanced=settings;
            // The old random seats never had generated policy. Migration
            // must not retroactively select Stupid or other traits.
            if(p.setup.controller==ControllerKind::random_ai)
                p.personality=AiPersonality{settings.stupid?"Stupid":"Random",AiDifficulty::normal,
                    settings.stupid?std::vector<GroupId>{}:default_ai_preferences()};
        }
    }
    if (format>=8) ar(g.ai_trade_window_);
    if (format>=9) ar(g.luck_rng_);
    else {
        g.luck_rng_ = DiceGenerator(g.initial_seed_ ^ UINT64_C(0x57b349ac8e1d620f));
        if (std::any_of(g.audit_history_.begin(),g.audit_history_.end(),
            [](const auto& a){return a.kind == AuditKind::luck_intervention;}))
            invalid("Luck history requires save version nine");
    }
    if (format>=10) ar(g.rules_.cheating_enabled,g.rules_.max_cheat_attempts,g.cheating_rng_,g.pending_rent_challenge_);
    else {
        g.cheating_rng_=DiceGenerator(g.initial_seed_ ^ UINT64_C(0xd5f0689ec3b2714a));
        // Old sessions had dormant cheating data; do not enable it retroactively.
        // Observation 100 was formerly accepted, but is now capped at 99.
        for (auto& p:g.players_) if (p.advanced.observant==100U) p.advanced.observant=99U;
        if (g.phase_==TurnPhase::awaiting_rent_challenge ||
            std::any_of(g.audit_history_.begin(),g.audit_history_.end(),
                [](const auto& a){return a.kind==AuditKind::cheating;}))
            invalid("Cheating state requires save version ten");
    }
    if (format>=11) ar(g.rules_.construction_timing,g.rules_.trade_timing,g.transaction_windows_enabled_,g.building_auction_resume_);
    if (format>=12) ar(g.ai_trade_rebuffs_);
    if (format>=13) for(auto& rebuff:g.ai_trade_rebuffs_) ar(rebuff.goal);
    else if(format==12) for(auto& rebuff:g.ai_trade_rebuffs_) rebuff.goal=g.ai_trade_goal(rebuff.terms);
    if(format>=14) ar(g.pending_rent_decision_);
    if(format>=15) for(auto& p:g.players_) ar(p.setup.human_profile_id,p.controller_type_changed);
    else for(const auto& a:g.audit_history_) if(a.field=="controller" && a.affected_player &&
        (a.before=="human")!=(a.after=="human"))
        for(auto& p:g.players_) if(p.id==*a.affected_player) p.controller_type_changed=true;
    if(format>=16) ar(g.competitive_result_);
    else if(g.victory_.kind!=VictoryKind::none) g.capture_competitive_result(false);
    if(format>=17) {
        for(auto& p:g.players_) ar(p.custom_ai,p.activity);
        if(g.competitive_result_) for(auto& seat:g.competitive_result_->seats) ar(seat.custom_ai,seat.activity);
    } else {
        for(auto& p:g.players_) {
            p.activity.complete=g.completed_moves_==0&&!g.pending_landing_&&!g.pending_jail_fine_&&!g.pending_debt_&&!g.speed_roll_;
            if(p.setup.controller==ControllerKind::predefined_ai&&p.setup.personality_id&&p.personality)
                p.custom_ai=*p.personality!=make_predefined_ai_profile(*p.setup.personality_id).personality;
        }
        if(g.competitive_result_) for(auto& seat:g.competitive_result_->seats) {
            seat.activity.complete=false;
            if(seat.controller==ControllerKind::predefined_ai&&seat.personality_id&&seat.personality)
                seat.custom_ai=*seat.personality!=make_predefined_ai_profile(*seat.personality_id).personality;
        }
    }
    if(format>=18) ar(g.ai_trade_initiators_);
    else if(g.ai_trade_window_) {
        // Older saves recorded only the last proposal window, not a full turn.
        // Retain a plausible current-turn attempt rather than immediately reoffer.
        const auto& w=*g.ai_trade_window_;
        if(w.completed_moves<=g.completed_moves_) {
            const auto elapsed=g.completed_moves_-w.completed_moves;
            if(elapsed==0 || (g.current_player_==w.actor &&
                elapsed<=3 && g.phase_!=TurnPhase::between_turns))
                g.ai_trade_initiators_.push_back(w.actor);
        }
    }
    if (ar.remaining() != 0) invalid("Trailing data in save payload");
    validate(g);
    // Previously retained diagnostics may be larger than the new bounded
    // capture. Normalize only that optional stream, never the audit history.
    if(g.diagnostic_events_.size()>=diagnostic_capture_limit) {
        g.diagnostic_events_.resize(diagnostic_capture_limit);
        g.diagnostic_events_.back().message=diagnostic_limit_notice;
    }
    for(auto& event:g.diagnostic_events_) if(event.message.size()>diagnostic_message_limit) {
        event.message.resize(diagnostic_message_limit-3);event.message+="...";
    }
    return g;
}
SaveBytes serialize_game(const GameState& game) {
    try { return SaveCodec::encode(game); }
    catch (const SaveError&) { throw; }
    catch (const std::exception& e) { throw SaveError(std::string("Cannot serialize game: ") + e.what()); }
}
GameState deserialize_game(std::span<const std::uint8_t> bytes) {
    try { return SaveCodec::decode(bytes); }
    catch (const SaveError&) { throw; }
    catch (const std::exception& e) { throw SaveError(std::string("Invalid saved game: ") + e.what()); }
}

std::filesystem::path save_slot_path(const std::filesystem::path& directory, unsigned slot) {
    if (slot == 0 || slot > default_save_slots) throw SaveError("Save slot must be 1 through 10");
    return directory / ("slot-" + std::to_string(slot) + ".mretro");
}
namespace {
void write_payload(const SaveBytes& bytes, const std::filesystem::path& file, std::string_view prefix) {
    if (file.filename().empty()) throw SaveError("Missing save filename");
    auto parent = file.parent_path();
    if (parent.empty()) parent = ".";
    // Reserve an exclusive temporary directory on the destination volume.
    // Concurrent saves never share a temporary file; no deletion of the target.
    std::filesystem::path temp;
    for (unsigned retry=0;retry<16U;++retry) {
        const auto candidate = parent / (std::string(prefix) + std::to_string(new_game_seed()));
        std::error_code ec;
        if (std::filesystem::create_directory(candidate,ec)) { temp = candidate; break; }
        if (ec && ec != std::errc::file_exists) throw SaveError("Cannot create save staging directory: " + ec.message());
    }
    if (temp.empty()) throw SaveError("Cannot reserve save staging directory");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path,ec); }
    } cleanup{temp};
    const auto staging = temp / "payload";
    std::ofstream out(staging,std::ios::binary | std::ios::trunc);
    if (!out) throw SaveError("Cannot open temporary save");
    out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    out.flush();
    out.close();
    if (!out) throw SaveError("Cannot finish temporary save");
    std::error_code ec;
    std::filesystem::rename(staging,file,ec); // POSIX-equivalent atomic replacement
    if (ec) throw SaveError("Cannot replace save: " + ec.message());
}
SaveBytes read_payload(const std::filesystem::path& file) {
    std::ifstream in(file,std::ios::binary | std::ios::ate);
    if (!in) throw SaveError("Cannot open save file");
    const auto pos = in.tellg();
    if (pos < std::streampos{0} || pos > static_cast<std::streamoff>(maximum_save_bytes)) throw SaveError("Invalid save file size");
    SaveBytes bytes(static_cast<std::size_t>(pos));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    if (!in || in.peek() != std::char_traits<char>::eof()) throw SaveError("Could not read complete save");
    return bytes;
}

// Configuration v1 explicitly contains the original 47 fields. It has its own
// version and magic; session-specific fields and runtime audit are absent.
template<class A> void configuration_fields(A& ar, RuleConfiguration& configuration) {
    auto& r=configuration.rules;
    ar(configuration.name,r,r.free_parking_fixed_reward,r.free_parking_tax_jackpot,
       r.go_landing_bonus,r.snake_eyes_reward,r.starting_deeds_per_player,
       r.starting_deeds_paid,r.victory_mode,r.time_limit_ms,r.speed_die_enabled,r.speed_die_extra_cash);
}
} // namespace

void save_game(const GameState& game, const std::filesystem::path& file) {
    write_payload(serialize_game(game),file,".mretro-tmp-");
}
GameState load_game(const std::filesystem::path& file) {
    return load_session(file).game;
}

namespace {
constexpr std::array<std::uint8_t,8> session_magic{{'P','T','G','U','I','S','V',0}};
void validate_presentation(const SavedSession& session) {
    const auto& p=session.presentation;
    for(const auto& values:{p.colors,p.shapes}) {
        auto sorted=values;
        std::sort(sorted.begin(),sorted.end());
        if(sorted!=std::array<std::uint8_t,6>{0,1,2,3,4,5}) invalid("Invalid saved seat appearance");
    }
    if(p.competitive_elapsed_ms&&(!session.game.competitive_result()||*p.competitive_elapsed_ms>p.elapsed_ms)) invalid("Invalid competitive duration");
    if(p.victory_acknowledged&&!session.game.competitive_result()) invalid("Invalid victory acknowledgement");
    if(p.end_ack) {
        const auto seat=std::find_if(session.game.players().begin(),session.game.players().end(),[&](const auto& player){return player.id==*p.end_ack;});
        if(session.game.phase()!=TurnPhase::awaiting_roll||
           session.game.current_player()==p.end_ack||seat==session.game.players().end()||
           seat->setup.controller!=ControllerKind::human)
            invalid("Invalid turn acknowledgement");
    }
}
}
void save_session(const SavedSession& session,const std::filesystem::path& file) {
    validate_presentation(session);
    auto engine=serialize_game(session.game);
    SaveBytes body;
    const auto& p=session.presentation;
    body.insert(body.end(),p.colors.begin(),p.colors.end());
    body.insert(body.end(),p.shapes.begin(),p.shapes.end());
    header_number(body,p.elapsed_ms);
    body.push_back(static_cast<std::uint8_t>(p.victory_acknowledged));
    body.push_back(p.end_ack?static_cast<std::uint8_t>(*p.end_ack):0U);
    body.push_back(static_cast<std::uint8_t>(p.competitive_elapsed_ms.has_value()));
    header_number(body,p.competitive_elapsed_ms.value_or(0));
    body.insert(body.end(),engine.begin(),engine.end());
    SaveBytes bytes(session_magic.begin(),session_magic.end());
    header_number(bytes,2);header_number(bytes,static_cast<std::uint64_t>(body.size()));
    header_number(bytes,checksum(body));bytes.insert(bytes.end(),body.begin(),body.end());
    if(bytes.size()>maximum_save_bytes) invalid("Session save exceeds file size limit");
    write_payload(bytes,file,".mretro-session-tmp-");
}
SavedSession load_session(const std::filesystem::path& file) {
    const auto bytes=read_payload(file);
    if(bytes.size()<header_size||!std::equal(session_magic.begin(),session_magic.end(),bytes.begin())) {
        auto game=deserialize_game(bytes);
        SessionPresentation p;
        p.elapsed_ms=game.timer().elapsed_ms;
        // Native solo saves already chose continuation.
        p.victory_acknowledged=game.solo_playing();
        return {std::move(game),p};
    }
    const auto body=std::span<const std::uint8_t>(bytes).subspan(header_size);
    const auto version=header_number(bytes,8);
    const std::size_t presentation_size=version==2?31U:22U;
    if((version!=1&&version!=2)||header_number(bytes,16)!=body.size()||
       header_number(bytes,24)!=checksum(body)||body.size()<presentation_size+header_size)
        invalid("Invalid or unsupported graphical session save");
    SessionPresentation p;
    std::copy_n(body.begin(),6,p.colors.begin());
    std::copy_n(body.begin()+6,6,p.shapes.begin());
    p.elapsed_ms=header_number(body,12);
    if(body[20]>1U||body[21]>6U) invalid("Invalid session acknowledgement");
    p.victory_acknowledged=body[20]!=0;
    if(body[21]) p.end_ack=static_cast<PlayerId>(body[21]);
    if(version==2) {
        if(body[22]>1U) invalid("Invalid duration flag");
        if(body[22]) p.competitive_elapsed_ms=header_number(body,23);
    }
    SavedSession session{deserialize_game(body.subspan(presentation_size)),p};
    validate_presentation(session);
    return session;
}

SaveBytes serialize_rule_configuration(const RuleConfiguration& configuration) {
    try {
        validate_rule_configuration(configuration);
        auto copy=configuration;
        Archive<false> ar;
        configuration_fields(ar,copy);
        ar(copy.rules.cheating_enabled,copy.rules.max_cheat_attempts);
        ar(copy.rules.construction_timing,copy.rules.trade_timing);
        SaveBytes bytes(configuration_magic.begin(),configuration_magic.end());
        header_number(bytes,rule_configuration_version);
        header_number(bytes,static_cast<std::uint64_t>(ar.output.size()));
        header_number(bytes,checksum(ar.output));
        bytes.insert(bytes.end(),ar.output.begin(),ar.output.end());
        return bytes;
    } catch (const SaveError&) { throw; }
      catch (const std::exception& e) { throw SaveError(std::string("Cannot serialize configuration: ")+e.what()); }
}
RuleConfiguration deserialize_rule_configuration(std::span<const std::uint8_t> bytes) {
    try {
        if (bytes.size()<header_size || bytes.size()>maximum_save_bytes ||
            !std::equal(configuration_magic.begin(),configuration_magic.end(),bytes.begin()))
            invalid("Not a supported rule configuration");
        const auto version=header_number(bytes,8);
        if (version<1 || version>rule_configuration_version) invalid("Unsupported configuration version");
        const auto body=bytes.subspan(header_size);
        if (header_number(bytes,16)!=body.size() || header_number(bytes,24)!=checksum(body))
            invalid("Configuration length or checksum mismatch");
        RuleConfiguration configuration;
        Archive<true> ar(body);
        configuration_fields(ar,configuration);
        if (version>=2) ar(configuration.rules.cheating_enabled,configuration.rules.max_cheat_attempts);
        if (version>=3) ar(configuration.rules.construction_timing,configuration.rules.trade_timing);
        if (ar.remaining()!=0) invalid("Trailing configuration data");
        validate_rule_configuration(configuration);
        return configuration;
    } catch (const SaveError&) { throw; }
      catch (const std::exception& e) { throw SaveError(std::string("Invalid rule configuration: ")+e.what()); }
}
void save_rule_configuration(const RuleConfiguration& configuration, const std::filesystem::path& file) {
    write_payload(serialize_rule_configuration(configuration),file,".ptrules-tmp-");
}
RuleConfiguration load_rule_configuration(const std::filesystem::path& file) {
    return deserialize_rule_configuration(read_payload(file));
}

} // namespace property_game
