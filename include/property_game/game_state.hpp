#pragma once

#include "property_game/board.hpp"
#include "property_game/dice.hpp"
#include "property_game/rules.hpp"
#include "property_game/statistics.hpp"
#include "property_game/advanced_controls.hpp"
#include "property_game/personality.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace property_game {

enum class ControllerKind { human, random_ai, predefined_ai };
enum class TurnPhase {
    awaiting_start_order, awaiting_roll, awaiting_landing, awaiting_jail_fine, awaiting_auction, awaiting_building_auction, awaiting_trade, awaiting_bankruptcy_mortgages, awaiting_debt, awaiting_card_choice, awaiting_stalemate_confirmation, finished, awaiting_speed_choice, awaiting_rent_challenge, awaiting_turn_end, between_turns
};

[[nodiscard]] constexpr bool transaction_boundary(TurnPhase phase) noexcept {
    return phase == TurnPhase::awaiting_roll || phase == TurnPhase::awaiting_turn_end ||
        phase == TurnPhase::between_turns;
}

struct OrderRoll {
    PlayerId player{};
    DiceRoll dice{};
};
struct PendingLanding {
    PlayerId player{};
    SpaceId space{};
    DiceRoll dice{};
    bool extra_roll{};
    std::uint32_t card_rent_multiplier{}; // zero = ordinary rent; utility uses fresh dice
};
struct PendingJailFine {
    PlayerId player{};
    Money amount{};
    DiceRoll movement_roll{}; // compulsory payment after a failed final attempt
};
enum class SpeedFace { one = 1, two, three, bus, express };
struct SpeedRollState {
    PlayerId player{};
    DiceRoll dice{};
    SpeedFace face{SpeedFace::one};
    bool express_pending{};
    bool extra_roll{};
    bool operator==(const SpeedRollState&) const = default;
};
enum class MoveOutcome { landed, sent_to_jail, stayed_in_jail, jail_fine_due, speed_choice };
struct MovementResult {
    PlayerId player{};
    DiceRoll dice{};
    SpaceId from{};
    SpaceId position{};
    MoveOutcome outcome{};
    Money salary_paid{};
    Money salary_shortfall{};
    RewardPayment go_bonus{};
    RewardPayment snake_eyes_bonus{};
    std::optional<SpeedFace> speed_face{};
    // Actual perimeter steps; absent for direct transfers and moves with no travel.
    std::optional<std::size_t> forward_distance{};
};
struct ParkingPayout {
    RewardPayment fixed{};
    Money jackpot_paid{};
};

enum class MortgageTransferChoice { redeem, retain };
enum class TaxChoice { flat, percentage };
enum class PaymentCause { rent, income_tax, luxury_tax, jail_fine, mortgage_transfer, card };

struct CashObligation {
    std::uint64_t id{};
    PlayerId payer{};
    std::optional<PlayerId> recipient; // null = bank
    Money amount{};
    PaymentCause cause{};
    std::optional<RentOrigin> rent_origin;
    bool operator==(const CashObligation&) const = default;
};

// Host-only pending challenge; do not announce its existence to the owner.
inline constexpr std::uint64_t rent_decision_deadline_ms = 5000;
inline constexpr std::uint64_t rent_challenge_deadline_ms = 10000;
struct PendingRentChallenge {
    CashObligation obligation;
    std::uint64_t elapsed_ms{};
    bool operator==(const PendingRentChallenge&) const = default;
};

struct CardPaymentInstruction {
    PlayerId payer{};
    std::optional<PlayerId> recipient;
    Money amount{};
};

struct PendingCard {
    PlayerId drawer{};
    JailReleaseCard identity;
    bool extra_roll{};
    std::vector<CardPaymentInstruction> remaining; // obligation IDs allocated at settlement
};

struct AuctionState {
    SpaceId space{};
    std::vector<PlayerId> remaining; // passed bidders removed
    PlayerId next_bidder{};
    std::optional<PlayerId> leader;
    Money high_bid{};
};

struct PlayerSetup {
    std::string name;
    ControllerKind controller{ControllerKind::human};
    std::optional<std::string> personality_id;
    std::optional<AiProfile> profile{}; // explicit predefined/custom setup snapshot
    AiDifficulty random_difficulty{AiDifficulty::normal};
    std::uint64_t human_profile_id{}; // zero means guest
};

struct PlayerState {
    PlayerId id{};
    PlayerSetup setup;
    SpaceId location{};
    Money cash{};
    bool active{true};
    bool jailed{false};
    std::uint32_t failed_jail_rolls{};
    std::uint64_t completed_circuits{};
    std::vector<JailReleaseCard> jail_cards{};
    AdvancedPlayerSettings advanced{};
    std::optional<DiceRoll> next_throw{};
    std::optional<AiPersonality> personality{}; // persisted resolved identity
    bool controller_type_changed{}; // competitive history eligibility
    bool custom_ai{}; // sticky setup customization
    PlayerActivityStatistics activity{};
};

struct DevelopmentUnit {
    Money cost{};
    std::uint64_t serial{};
    bool operator==(const DevelopmentUnit&) const = default;
};

struct PropertyState {
    std::optional<PlayerId> owner; // null = bank-owned
    std::optional<Money> mortgage_principal; // null = unmortgaged
    // Cost basis per development unit (hotel includes prerequisite houses).
    std::vector<DevelopmentUnit> development_costs;
    Money mortgage_interest_due{}; // locked when the mortgage is created
};

struct DevelopmentChange {
    SpaceId space{};
    std::vector<DevelopmentUnit> before;
    std::vector<DevelopmentUnit> after;
    bool operator==(const DevelopmentChange&) const = default;
};

struct DevelopmentPlan {
    PlayerId player{};
    std::vector<DevelopmentChange> changes;
    Money charge{};
    Money refund_due{};
    Money refund_paid{};
    std::optional<std::uint32_t> houses_after;
    std::optional<std::uint32_t> hotels_after;
    bool operator==(const DevelopmentPlan&) const = default;
};

struct BuildingDemand {
    PlayerId player{};
    SpaceId space{};
    bool operator==(const BuildingDemand&) const = default;
};

struct BuildingAuction {
    std::vector<BuildingDemand> remaining;
    PlayerId next_bidder{};
    std::optional<BuildingDemand> leader;
    Money high_bid{};
};

struct AcquisitionPreview {
    PlayerId player{};
    SpaceId space{};
    Money price{};
    DevelopmentPlan development;
    Money cash_after{};
    std::optional<Money> bank_after;
    bool operator==(const AcquisitionPreview&) const = default;
};

struct TradeBundle {
    Money cash{};
    std::vector<SpaceId> deeds;
    std::vector<JailReleaseCard> jail_cards;
    bool operator==(const TradeBundle&) const = default;
};

struct MortgageDecision {
    SpaceId space{};
    MortgageTransferChoice choice{};
    bool operator==(const MortgageDecision&) const = default;
};

struct TradeTerms {
    PlayerId proposer{};
    PlayerId recipient{};
    TradeBundle offered;
    TradeBundle requested;
    std::vector<MortgageDecision> mortgage_choices;
    bool operator==(const TradeTerms&) const = default;
};

struct TradeAccount {
    PlayerId player{};
    Money cash_before{};
    Money cash_after{};
    Money mortgage_fees{};
    Money development_refund{};
    bool operator==(const TradeAccount&) const = default;
};

struct MortgageTransfer {
    SpaceId space{};
    PlayerId recipient{};
    Money principal{};
    Money locked_interest{};
    Money payable_now{};
    bool redeemed{};
    bool operator==(const MortgageTransfer&) const = default;
};

struct TradePreview {
    TradeTerms terms;
    std::array<TradeAccount, 2> accounts;
    std::vector<DevelopmentChange> development;
    std::vector<MortgageTransfer> mortgages;
    std::optional<Money> bank_after;
    std::optional<std::uint32_t> houses_after;
    std::optional<std::uint32_t> hotels_after;
    bool operator==(const TradePreview&) const = default;
};

struct TradeOffer {
    std::uint64_t id{};
    std::uint32_t round{};
    TurnPhase resume_phase{};
    TradePreview preview;
};

// Automated proposals are bounded per pre-roll move or debt obligation.
struct AiTradeWindow {
    PlayerId actor{};
    std::uint64_t completed_moves{};
    std::optional<std::uint64_t> debt_id;
    std::vector<PlayerId> approached;
};

// Last rejected unsolicited asset offer for a directed pair and strategic objective. This records
// public economic facts only, not elapsed moves or private opponent settings.
struct AiTradeRebuff {
    TradeTerms terms;
    std::uint64_t group_signature{};
    Money actor_cash{};
    Money peer_cash{};
    GroupId goal{};
};

struct DebtSettlement {
    CashObligation obligation;
    Money paid{};
    Money written_off{};
    bool operator==(const DebtSettlement&) const = default;
};

struct BankruptcyPreview {
    CashObligation debt;
    DevelopmentPlan liquidation;
    Money cash_to_creditor{};
    Money written_off{};
    std::vector<SpaceId> deeds;
    std::vector<JailReleaseCard> jail_cards;
    std::vector<DevelopmentChange> redistribution;
    Money redistribution_refund_due{};
    Money redistribution_refund_paid{};
    bool operator==(const BankruptcyPreview&) const = default;
};

struct BankruptcyContext {
    std::vector<SpaceId> auction_queue;
    std::optional<PlayerId> mortgage_recipient;
    std::vector<SpaceId> inherited_mortgages;
    std::vector<SpaceId> redeem_after_payment;
    bool advanced_elimination{};
    bool voluntary_resignation{};
};

enum class VictoryKind { none, winner, draw, shared };
enum class VictoryReason { last_survivor, first_bankruptcy, time_limit };
struct VictoryState {
    VictoryKind kind{VictoryKind::none};
    std::optional<PlayerId> winner;
    VictoryReason reason{VictoryReason::last_survivor};
    std::vector<PlayerId> shared_winners{};
};
// Captured once, at the first settled competitive outcome. The live
// victory state can later become a draw if the solo player goes bankrupt.
struct CompetitiveSeatResult {
    PlayerId player{};
    std::string name;
    std::uint64_t human_profile_id{};
    ControllerKind controller{ControllerKind::human};
    bool controller_type_changed{},active{};
    Money cash{},net_worth{};
    PlayerFinanceStatistics finance;
    std::optional<std::string> personality_id;
    std::optional<AiPersonality> personality;
    bool custom_ai{};
    PlayerActivityStatistics activity{};
};
struct CompetitiveResult {
    VictoryState outcome;
    std::uint64_t completed_moves{},elapsed_ms{},audit_entries{};
    bool exact{true}; // legacy saves may already include solo activity
    std::vector<CompetitiveSeatResult> seats;
    std::vector<SquareStatistics> squares;
};
struct GameTimer {
    std::uint64_t elapsed_ms{};
    bool paused{};
};

struct BankState {
    std::optional<Money> cash_reserve; // null = unlimited, distinct from zero
    Money parking_escrow{};
    std::optional<std::uint32_t> houses_available;
    std::optional<std::uint32_t> hotels_available;
    bool operator==(const BankState&) const = default;
};

// Preview contains actual rule differences and resulting balances/inventory.
// A later apply re-stages and compares the preview before committing.
struct RuleChangePreview {
    std::vector<RuleValueChange> changes;
    BankState bank_after;
    std::uint64_t completed_moves{};
    std::optional<PlayerId> turn_player;
    std::uint32_t consecutive_doubles{};
    bool ends_game{};
    bool operator==(const RuleChangePreview&) const = default;
};

class GameState {
public:
    static constexpr std::size_t min_players = minimum_game_players;
    static constexpr std::size_t max_players = maximum_game_players;

    // Validates the complete setup before returning any playable state.
    // Explicit seeds enable replay; ordinary new games use fresh entropy.
    // Injected rolls do not advance the random generator.
    GameState(BoardDefinition board, SetupRules rules, std::vector<PlayerSetup> players,
              std::uint64_t seed = new_game_seed());

    [[nodiscard]] const BoardDefinition& board() const noexcept { return board_; }
    [[nodiscard]] const SetupRules& rules() const noexcept { return rules_; }
    [[nodiscard]] RuleChangePreview preview_rule_changes(const SetupRules& desired) const;
    void apply_rule_changes(const SetupRules& desired, const RuleChangePreview& confirmed);
    [[nodiscard]] const std::vector<PlayerState>& players() const noexcept { return players_; }
    [[nodiscard]] const PlayerState& player(PlayerId id) const;
    [[nodiscard]] const PropertyState& property(SpaceId id) const;
    // Ordinary hypothetical rent on an owned deed for an explicit dice total.
    // No card multiplier, random draw, payment or state mutation; returns zero
    // for unowned/mortgaged/non-rent-eligible deeds. Caller excludes own rent.
    [[nodiscard]] Money quote_ordinary_rent(SpaceId id, std::uint32_t dice_total) const;
    [[nodiscard]] const SquareStatistics& square_statistics(SpaceId id) const;
    [[nodiscard]] const PlayerFinanceStatistics& player_statistics(PlayerId id) const;
    [[nodiscard]] WealthSnapshot wealth(PlayerId id) const;
    [[nodiscard]] Money book_net_worth(PlayerId id) const;
    [[nodiscard]] std::vector<RankedWealth> wealth_ranking() const;
    [[nodiscard]] std::vector<RankedLanding> top_properties(std::size_t limit = 10) const;
    [[nodiscard]] const BankState& bank() const noexcept { return bank_; }
    [[nodiscard]] TurnPhase phase() const noexcept { return phase_; }
    [[nodiscard]] std::optional<PlayerId> current_player() const noexcept { return current_player_; }
    [[nodiscard]] std::uint64_t completed_moves() const noexcept { return completed_moves_; }
    [[nodiscard]] std::uint64_t initial_seed() const noexcept { return initial_seed_; }
    [[nodiscard]] std::uint64_t rng_state() const noexcept { return dice_.state(); }
    [[nodiscard]] std::uint32_t consecutive_doubles() const noexcept { return consecutive_doubles_; }
    [[nodiscard]] const std::optional<PendingLanding>& pending_landing() const noexcept { return pending_landing_; }
    [[nodiscard]] const std::optional<PendingJailFine>& pending_jail_fine() const noexcept { return pending_jail_fine_; }
    [[nodiscard]] std::optional<PlayerId> next_order_player() const noexcept;
    // Interactive hosts opt in before the first order roll to expose explicit
    // transaction windows. Automatic hosts retain the original move cadence.
    void enable_transaction_windows();
    [[nodiscard]] bool transaction_windows_enabled() const noexcept { return transaction_windows_enabled_; }
    // Close a fully resolved own-turn window or the between-turn window.
    // Between turns current_player() identifies the upcoming seat.
    void continue_turn(PlayerId id);
    // Read-only legality of discretionary transaction windows. Individual
    // asset/offer previews remain authoritative for the actual transaction.
    [[nodiscard]] bool construction_window(PlayerId id) const;
    [[nodiscard]] bool mortgage_window(PlayerId id) const;
    [[nodiscard]] bool trade_window(PlayerId proposer, PlayerId recipient) const;

    // Every accepted command is atomic; forced rolls are a deterministic testing
    // hook. Player IDs and immutable state views are shared by all controllers.
    OrderRoll roll_for_order(PlayerId id, std::optional<DiceRoll> forced = std::nullopt);
    MovementResult roll_movement(PlayerId id, std::optional<DiceRoll> forced = std::nullopt,
                                 std::optional<SpeedFace> forced_speed = std::nullopt);
    [[nodiscard]] bool speed_die_active(PlayerId id) const;
    [[nodiscard]] std::uint64_t speed_rng_state() const noexcept { return speed_rng_.state(); }
    [[nodiscard]] const std::optional<SpeedRollState>& speed_roll() const noexcept { return speed_roll_; }
    [[nodiscard]] std::vector<SpaceId> speed_destinations() const;
    MovementResult choose_speed_destination(PlayerId id, SpaceId destination);
    // Pre-roll voluntary payment releases a jailed player; forced pending payment
    // resumes its stored movement roll. Insufficient funds leave state unchanged.
    std::optional<MovementResult> pay_jail_fine(PlayerId id);
    [[nodiscard]] const DeckState& deck(DeckKind kind) const;
    [[nodiscard]] const std::optional<PendingCard>& pending_card() const noexcept { return pending_card_; }
    [[nodiscard]] const std::optional<CardDrawResult>& last_card_draw() const noexcept { return last_card_draw_; }
    [[nodiscard]] std::uint32_t card_chain_count() const noexcept { return card_chain_count_; }
    CardDrawResult draw_card(PlayerId id);
    void choose_card_action(PlayerId id, CardChoice choice);
    void use_jail_card(PlayerId id, JailReleaseCard card);
    // No-action spaces only.
    ParkingPayout resolve_no_action_landing(PlayerId id);
    [[nodiscard]] const std::optional<AuctionState>& auction() const noexcept { return auction_; }
    [[nodiscard]] const std::optional<CashObligation>& pending_debt() const noexcept { return pending_debt_; }
    [[nodiscard]] std::optional<Money> minimum_bid() const;
    [[nodiscard]] bool can_purchase_landing(PlayerId id) const;
    [[nodiscard]] AcquisitionPreview preview_purchase(PlayerId id) const;
    [[nodiscard]] AcquisitionPreview preview_bid(PlayerId id, Money amount) const;
    // Redistribution requires explicit confirmation of the current preview.
    void purchase_landing(PlayerId id, std::optional<AcquisitionPreview> confirmed = std::nullopt);
    void decline_landing(PlayerId id);
    void bid(PlayerId id, Money amount, std::optional<AcquisitionPreview> confirmed = std::nullopt);
    void pass_auction(PlayerId id);
    // Resolves owned deeds only. A supplementary roll is permitted only if
    // fresh utility dice are actually required; it never affects movement.
    [[nodiscard]] std::optional<CashObligation> resolve_owned_landing(
        PlayerId id, std::optional<DiceRoll> forced_utility = std::nullopt,
        bool deliberate_human_cheat = false);
    // Human payer may explicitly attempt evasion instead of ordinary payment.
    // AI payers automatically sample their configured probability.
    [[nodiscard]] bool can_attempt_rent_cheat(PlayerId id) const;
    // Start the human's timed choice after arrival presentation. The rent
    // obligation (including any fresh utility roll) is calculated once.
    void begin_rent_decision(PlayerId id);
    [[nodiscard]] const std::optional<PendingRentChallenge>& pending_rent_decision() const noexcept { return pending_rent_decision_; }
    [[nodiscard]] const std::optional<PendingRentChallenge>& pending_rent_challenge() const noexcept { return pending_rent_challenge_; }
    [[nodiscard]] std::uint64_t luck_rng_state() const noexcept { return luck_rng_.state(); }
    [[nodiscard]] std::uint64_t cheating_rng_state() const noexcept { return cheating_rng_.state(); }
    [[nodiscard]] bool can_challenge_rent_cheat(PlayerId owner) const noexcept;
    void challenge_rent_cheat(PlayerId owner, std::uint64_t obligation_id);
    [[nodiscard]] CashObligation resolve_tax_landing(
        PlayerId id, std::optional<TaxChoice> choice = std::nullopt);
    void pay_pending_debt(PlayerId id);
    [[nodiscard]] std::optional<PlayerId> financing_player() const;
    [[nodiscard]] const std::optional<DebtSettlement>& last_debt_settlement() const noexcept { return last_debt_settlement_; }
    [[nodiscard]] const std::optional<BankruptcyContext>& bankruptcy_context() const noexcept { return bankruptcy_; }
    [[nodiscard]] const std::optional<BankruptcyPreview>& last_bankruptcy() const noexcept { return last_bankruptcy_; }
    [[nodiscard]] const VictoryState& victory() const noexcept { return victory_; }
    [[nodiscard]] const std::optional<CompetitiveResult>& competitive_result() const noexcept { return competitive_result_; }
    [[nodiscard]] bool can_continue_solo() const noexcept;
    [[nodiscard]] bool solo_playing() const noexcept;
    void continue_solo();
    void end_solo();
    [[nodiscard]] const GameTimer& timer() const noexcept { return timer_; }
    // The host supplies monotonic elapsed milliseconds; no wall clock or RNG is
    // read by the engine. Paused, setup and finished time does not accrue.
    void advance_clock(std::uint64_t elapsed_ms);
    void set_timer_paused(bool paused);
    [[nodiscard]] const std::vector<JailReleaseCard>& returned_jail_cards() const noexcept { return returned_jail_cards_; }
    [[nodiscard]] DevelopmentPlan preview_liquidate_all(PlayerId id) const;
    void liquidate_all(PlayerId id, const DevelopmentPlan& confirmed);
    [[nodiscard]] BankruptcyPreview preview_bankruptcy(PlayerId id) const;
    void declare_bankruptcy(PlayerId id, const BankruptcyPreview& confirmed);
    // Historical choices must cover all inherited mortgages. Other modes are automatic.
    void choose_bankruptcy_mortgages(PlayerId id, const std::vector<MortgageDecision>& choices);
    [[nodiscard]] DevelopmentPlan preview_build(PlayerId id, SpaceId space) const;
    [[nodiscard]] DevelopmentPlan preview_sell(PlayerId id, SpaceId space) const;
    void build(PlayerId id, SpaceId space, const DevelopmentPlan& confirmed);
    void sell(PlayerId id, SpaceId space, const DevelopmentPlan& confirmed);
    // Explicit simultaneous demand for a scarce physical piece; the caller
    // supplies one requested street per interested player. Awards one piece.
    void start_building_auction(PlayerId id, std::vector<BuildingDemand> demand);
    [[nodiscard]] const std::optional<BuildingAuction>& building_auction() const noexcept { return building_auction_; }
    [[nodiscard]] std::optional<Money> minimum_building_bid() const;
    [[nodiscard]] DevelopmentPlan preview_building_bid(PlayerId id, Money amount) const;
    void bid_building(PlayerId id, Money amount, const DevelopmentPlan& confirmed);
    void pass_building(PlayerId id);
    [[nodiscard]] Money redemption_cost(SpaceId space) const;
    void mortgage(PlayerId id, SpaceId space);
    void redeem(PlayerId id, SpaceId space);
    // Offers and counteroffers contain complete bundles; no cash or asset
    // movement occurs until the recipient confirms the current offer ID.
    [[nodiscard]] TradePreview preview_trade(const TradeTerms& terms) const;
    [[nodiscard]] const std::optional<TradeOffer>& pending_trade() const noexcept { return pending_trade_; }
    void propose_trade(const TradeTerms& terms, const TradePreview& confirmed);
    [[nodiscard]] bool can_ai_propose_trade(PlayerId actor, PlayerId peer) const;
    [[nodiscard]] bool repeats_rejected_ai_trade(const TradeTerms& terms) const;
    void propose_ai_trade(const TradeTerms& terms, const TradePreview& confirmed);
    void counter_trade(PlayerId id, std::uint64_t offer_id, const TradeTerms& terms,
                       const TradePreview& confirmed);
    void accept_trade(PlayerId id, std::uint64_t offer_id, const TradePreview& confirmed);
    void reject_trade(PlayerId id, std::uint64_t offer_id);
    void withdraw_trade(PlayerId id, std::uint64_t offer_id);

    // Setup-locked permission; every successful edit is atomic and audited.
    [[nodiscard]] bool advanced_controls_enabled() const noexcept { return rules_.advanced_controls_enabled; }
    [[nodiscard]] const std::vector<AuditEntry>& audit_history() const noexcept { return audit_history_; }
    [[nodiscard]] const StalemateCounters& stalemate_counters() const noexcept { return stalemate_counters_; }
    [[nodiscard]] const std::optional<StalemateNotice>& pending_stalemate() const noexcept { return pending_stalemate_; }
    [[nodiscard]] std::uint64_t intervention_rng_state() const noexcept { return intervention_rng_.state(); }
    void advanced_set_cash(PlayerId id, Money cash);
    void advanced_relocate(PlayerId id, SpaceId space);
    void substitute_controller(PlayerId id, ControllerKind kind, AiDifficulty difficulty = AiDifficulty::normal);
    void advanced_set_controller(PlayerId id, ControllerKind kind, std::optional<std::string> personality = {});
    // Change strategy sophistication only; preserve resolved identity and all
    // independent live player settings. Uses the normal audited safe boundary.
    void advanced_set_ai_difficulty(PlayerId id, AiDifficulty difficulty);
    void advanced_set_next_throw(PlayerId id, std::optional<DiceRoll> roll);
    void advanced_set_luck(PlayerId id, int luck);
    void advanced_set_player_settings(PlayerId id, const AdvancedPlayerSettings& settings);
    void advanced_eliminate(PlayerId id, bool confirmed);
    // A current player may resign at a safe pre-roll boundary in any game.
    void resign(PlayerId id, bool confirmed);
    void advanced_set_keep_going(bool enabled);
    void advanced_set_diagnostic_log(bool enabled);
    void advanced_set_stalemate(StalemateKind kind, bool enabled);
    void advanced_request_first_stalemate();
    void decide_stalemate(std::uint64_t notice_id, bool accept);
    [[nodiscard]] const std::vector<DiagnosticEvent>& diagnostic_events() const noexcept { return diagnostic_events_; }
    [[nodiscard]] DiagnosticWriteResult append_diagnostics(const std::filesystem::path& file, std::size_t cursor) const;

private:
    friend struct SaveCodec;
    friend struct TradeQuoteAdapter;
    void initialize_personality(PlayerState& player);
    BoardDefinition board_;
    SetupRules rules_;
    std::vector<PlayerState> players_;
    std::array<std::optional<PropertyState>, BoardDefinition::space_count> properties_{};
    BankState bank_;
    std::vector<SquareStatistics> square_stats_;
    std::vector<PlayerFinanceStatistics> player_stats_;
    [[nodiscard]] PlayerFinanceStatistics& mutable_player_statistics(PlayerId id);
    void record_arrival(PlayerId id, SpaceId space);
    void record_ownership(SpaceId space, std::optional<PlayerId> owner,
                          Money acquisition_cash = 0, bool noncash = false);
    void record_property_amount(SpaceId space, Money PropertyLedger::*field, Money amount,
                                std::optional<std::size_t> period = std::nullopt);
    void record_development(PlayerId id, const std::vector<DevelopmentChange>& changes,
                            Money refund_paid, bool forced);
    void record_trade_statistics(const TradeTerms& terms, const TradePreview& preview);
    void record_mortgage_transfer_payment(const CashObligation& debt, Money paid);
    [[nodiscard]] LiquidationEstimate liquidation_estimate(PlayerId id) const;
    TurnPhase phase_{TurnPhase::awaiting_start_order};
    bool transaction_windows_enabled_{false};
    TurnPhase building_auction_resume_{TurnPhase::awaiting_roll};
    [[nodiscard]] bool timing_allows(TransactionTiming timing, PlayerId id, TurnPhase phase) const noexcept;
    void finish_transaction_window();
    std::optional<PlayerId> current_player_;
    std::uint64_t completed_moves_{};
    std::uint64_t initial_seed_{};
    DiceGenerator dice_;
    DiceGenerator intervention_rng_;
    DiceGenerator speed_rng_;
    DiceGenerator luck_rng_;
    DiceGenerator cheating_rng_;
    std::optional<PendingRentChallenge> pending_rent_challenge_;
    std::optional<PendingRentChallenge> pending_rent_decision_;
    std::optional<SpeedRollState> speed_roll_;
    std::vector<AuditEntry> audit_history_;
    std::vector<DiagnosticEvent> diagnostic_events_;
    StalemateCounters stalemate_counters_;
    std::optional<StalemateNotice> pending_stalemate_;
    std::uint64_t last_stalemate_id_{};
    RuleChangePreview stage_rule_changes(const SetupRules& desired);
    void require_advanced_boundary(bool allow_finished = false, bool allow_initial = false) const;
    void audit(AuditKind kind, std::optional<PlayerId> id, std::string field,
               std::string before, std::string after);
    void diagnose(std::string message);
    void advance_after_move(bool extra_roll);
    void eliminate_at_boundary(PlayerId id, bool advanced);
    void finish_boundary_elimination();
    void check_stalemates();
    void check_second_stalemate();
    void request_stalemate(StalemateKind kind, bool manual);
    [[nodiscard]] bool qualifying_group_exists() const;
    void apply_first_stalemate();
    void apply_second_stalemate();
    void return_deed_to_bank(SpaceId space);
    void strip_development(PlayerId id, const std::vector<SpaceId>& spaces, bool refund);

    DeckState chance_;
    DeckState chest_;
    std::optional<PendingCard> pending_card_;
    std::optional<CardDrawResult> last_card_draw_;
    std::uint32_t card_chain_count_{};
    [[nodiscard]] DeckState& mutable_deck(DeckKind kind);
    void return_card(JailReleaseCard card, bool after_draw);
    void release_pending_card();
    void continue_card_payments();
    void draw_from(PlayerId id, DeckKind kind);
    void execute_card(PlayerId id, const CardDefinition& card);
    void card_move(PlayerId id, std::size_t destination, bool forward, bool salary, std::uint32_t multiplier);
    std::vector<PlayerId> order_candidates_;
    std::vector<OrderRoll> order_rolls_;
    std::uint32_t consecutive_doubles_{};
    std::optional<PendingLanding> pending_landing_;
    std::optional<PendingJailFine> pending_jail_fine_;
    std::optional<AuctionState> auction_;
    std::optional<CashObligation> pending_debt_;
    std::uint64_t last_obligation_id_{};
    std::optional<DebtSettlement> last_debt_settlement_;
    std::optional<BankruptcyContext> bankruptcy_;
    std::optional<BankruptcyPreview> last_bankruptcy_;
    std::vector<JailReleaseCard> returned_jail_cards_;
    VictoryState victory_;
    std::optional<CompetitiveResult> competitive_result_;
    void capture_competitive_result(bool exact=true);
    GameTimer timer_;
    bool check_alternative_victory();
    [[nodiscard]] CashObligation new_obligation(PlayerId payer, std::optional<PlayerId> recipient,
                                                 Money amount, PaymentCause cause);
    void record_settlement(const CashObligation& debt, Money paid);
    [[nodiscard]] DevelopmentPlan plan_full_liquidation(PlayerId id) const;
    [[nodiscard]] BankruptcyPreview stage_bankruptcy(PlayerId id);
    void continue_bankruptcy();
    void settle_bankruptcy_mortgages(PlayerId id, const std::vector<MortgageDecision>& choices);
    void finish_bankruptcy_mortgages();
    [[nodiscard]] bool locked_inherited_mortgage(SpaceId space) const;
    [[nodiscard]] std::optional<PlayerId> financing_player_for(TurnPhase phase) const;
    void verify_auction_reservation(const GameState& before) const;
    std::uint64_t last_development_serial_{};
    std::optional<BuildingAuction> building_auction_;
    std::optional<TradeOffer> pending_trade_;
    std::uint64_t last_trade_id_{};
    std::optional<AiTradeWindow> ai_trade_window_;
    // Initiators already used in the current full turn, including debt rescue.
    std::vector<PlayerId> ai_trade_initiators_;
    std::vector<AiTradeRebuff> ai_trade_rebuffs_;
    [[nodiscard]] GroupId ai_trade_goal(const TradeTerms&) const;
    [[nodiscard]] TradePreview stage_trade(const TradeTerms& terms);
    void redistribute_trade_groups(const std::vector<std::pair<PlayerId, SpaceId>>& groups,
                                   TradePreview& preview);
    void end_trade();
    [[nodiscard]] std::optional<std::vector<std::size_t>> balanced_levels_for_total(
        const std::vector<SpaceId>& group, const std::vector<std::size_t>& caps,
        std::size_t total) const;
    void advance_building_auction(PlayerId after);

    [[nodiscard]] bool liquidation_context(PlayerId id) const noexcept;
    void require_asset_action(PlayerId id, bool allowed_in_jail, bool liquidation, bool construction = false) const;
    [[nodiscard]] std::vector<SpaceId> owned_group(PlayerId id, SpaceId space) const;
    [[nodiscard]] bool complete_group(PlayerId id, SpaceId space) const;
    [[nodiscard]] bool even_levels(const std::vector<std::size_t>& levels) const;
    [[nodiscard]] std::size_t rent_level(std::size_t units) const noexcept;
    [[nodiscard]] PropertyState& mutable_property(SpaceId id);
    [[nodiscard]] DevelopmentPlan make_development_plan(
        PlayerId id, std::vector<DevelopmentChange> changes, Money charge,
        Money refund_due, bool forced) const;
    void apply_development(const DevelopmentPlan& plan, bool forced = false);
    [[nodiscard]] std::vector<std::size_t> best_balanced_levels(
        const std::vector<SpaceId>& group, const std::vector<std::size_t>& caps,
        std::size_t maximum_total) const;
    [[nodiscard]] DevelopmentPlan plan_redistribution(PlayerId id, SpaceId acquired,
                                                       bool forced) const;
    [[nodiscard]] AcquisitionPreview plan_acquisition(PlayerId id, SpaceId space, Money price) const;
    [[nodiscard]] DevelopmentPlan plan_build(PlayerId id, SpaceId space, Money price) const;
    [[nodiscard]] Money building_price(SpaceId space) const;

    [[nodiscard]] bool acquisition_eligible(PlayerId id) const;
    [[nodiscard]] const SpaceDefinition& landed_deed(PlayerId id) const;
    void transfer_cash(PlayerId payer, std::optional<PlayerId> recipient, Money amount);
    void acquire_deed(PlayerId id, SpaceId space, Money price);
    void advance_auction(PlayerId after);
    [[nodiscard]] Money calculate_rent(SpaceId space, std::uint32_t dice_total) const;
    [[nodiscard]] Money gross_tax(PlayerId id, std::uint32_t percent) const;
    void settle_landing_obligation(const CashObligation& obligation);
    std::optional<CashObligation> try_rent_cheat(PlayerId payer, PlayerId owner, Money amount, bool deliberate, std::optional<CashObligation> prepared = std::nullopt);
    Money owned_landing_rent(PlayerId id, std::optional<DiceRoll> forced_utility);
    void finish_rent_cheat(const CashObligation& obligation, bool caught);
    void advance_rent_challenge(std::uint64_t elapsed_ms);
    CashObligation charge_landing(PlayerId id, std::optional<PlayerId> recipient,
                                  Money amount, PaymentCause cause);

    [[nodiscard]] PlayerState& mutable_player(PlayerId id);
    [[nodiscard]] DiceRoll take_roll(std::optional<DiceRoll> forced);
    [[nodiscard]] bool activate_luck(PlayerId id);
    void select_lucky_movement(PlayerId id, DiceRoll& roll, std::optional<SpeedFace>& speed);
    [[nodiscard]] DiceRoll select_lucky_utility(PlayerId id, SpaceId space, std::uint32_t multiplier, DiceRoll roll);
    [[nodiscard]] SpaceId jail_space() const;
    void require_current(PlayerId id, TurnPhase expected) const;
    void finish_move(bool extra_roll);
    void send_to_jail(PlayerState& player);
    void collect_fine(PlayerState& player);
    MovementResult move_forward(PlayerState& player, DiceRoll roll, bool extra_roll, bool ordinary_movement = false,
                                std::optional<std::size_t> distance = std::nullopt);
    bool continue_speed_move(bool extra_roll);
    [[nodiscard]] std::uint32_t speed_rent_bonus() const noexcept;
    RewardPayment pay_bank_reward(PlayerId id, Money amount, Money PlayerFinanceStatistics::*category);
};

} // namespace property_game
