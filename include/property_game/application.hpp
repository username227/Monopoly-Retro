#pragma once

#include "property_game/ai_controller.hpp"
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace property_game::app {

enum class TurnFlow { manual, interactive };
enum class TransactionKind { construction, mortgage, trade };
enum class Speed { very_fast, fast, normal, slow, very_slow };
struct Preferences {
    Speed speed{Speed::normal};
    bool animations{true};
    bool sound{true};
    unsigned auction_delay_ms{1000};
    bool dice_animation{};
    bool financial_animation{true};
    unsigned ai_delay_ms{};
    unsigned volume{75};
    unsigned sound_mask{0x7ffU};
};

// Public presentation facts, copied at command boundaries. No RNG, AI
// settings, deck order, audit records or pending cheat details are included.
struct PlayerView {
    PlayerId id{};
    std::string name;
    SpaceId location{};
    Money cash{};
    bool active{};
    bool jailed{};
    bool operator==(const PlayerView&) const = default;
};
struct PropertyView {
    SpaceId space{};
    std::optional<PlayerId> owner;
    bool mortgaged{};
    std::size_t development_units{};
    bool operator==(const PropertyView&) const = default;
};
struct Snapshot {
    std::vector<PlayerView> players;
    std::vector<PropertyView> properties;
    std::optional<PlayerId> turn_player;
    std::uint64_t completed_moves{};
    bool finished{};
    bool operator==(const Snapshot&) const = default;
};
struct TokenPosition {
    PlayerId player{};
    SpaceId location{};
    bool jailed{};
    bool jail_landing{}; // actual Go to Jail landing, not a pass through the square
};
[[nodiscard]] std::uint64_t movement_step_ms(Speed speed) noexcept;

enum class TravelKind { forward, backward, direct };
struct TravelPath {
    PlayerId player{};
    SpaceId from{}, destination{};
    TravelKind kind{};
    std::size_t steps{};
    bool jailed{};
};
struct GoCredit { PlayerId player{}; Money amount{},salary{},bonus{}; };
struct RentPayment { PlayerId payer{}, recipient{}; Money amount{}; };

struct Event {
    std::optional<PlayerId> actor;
    std::optional<DecisionKind> action;
    std::optional<DiceRoll> dice;
    std::optional<MovementResult> movement;
    Snapshot before;
    Snapshot after;
    std::optional<CardDrawResult> card;
    std::optional<TradeReason> trade_reason;
    std::optional<Money> bid_amount;
    std::optional<TravelPath> path;
    std::optional<RentPayment> rent_payment;
    std::optional<DebtSettlement> tax_payment; // actual settlement, never a pre-choice quote
    std::optional<TradePreview> ai_trade_completed{}; // settled AI-to-AI terms, not a pending offer
};

[[nodiscard]] std::optional<GoCredit> go_credit(const Event& event) noexcept;
[[nodiscard]] Snapshot snapshot(const GameState& game);

// Shared presentation guard for every player-facing financial view. The
// percentage tax choice must not reveal the calculated worth before selection.
[[nodiscard]] bool net_worth_hidden(const GameState& game, PlayerId player) noexcept;
[[nodiscard]] std::optional<Money> visible_net_worth(const GameState& game, PlayerId player);

// One authoritative game, no SDL dependency. Each call executes at most one
// decision. Presentation events must be consumed before another decision;
// timing is driven by the host's monotonic elapsed milliseconds.
// Live advanced commands are deliberately narrower than arbitrary GameState mutation.
enum class AdvancedAction { cash, relocate, next_throw, luck, difficulty, controller,
    settings, eliminate, first_stalemate };
struct AdvancedEdit {
    AdvancedAction action{};
    PlayerId player{};
    Money cash{};
    SpaceId space{};
    std::optional<DiceRoll> roll{};
    int luck{};
    AiDifficulty difficulty{AiDifficulty::normal};
    ControllerKind controller{ControllerKind::human};
    std::optional<std::string> personality{};
    AdvancedPlayerSettings settings{};
    bool confirmed{};
};

class Controller {
public:
    explicit Controller(GameState game, Preferences preferences = {}, TurnFlow flow = TurnFlow::manual);
    [[nodiscard]] const GameState& game() const noexcept { return game_; }
    [[nodiscard]] const Preferences& preferences() const noexcept { return preferences_; }
    void set_preferences(Preferences preferences) noexcept;
    void set_fast_mode(bool enabled) noexcept;
    [[nodiscard]] bool fast_mode() const noexcept { return fast_mode_; }
    [[nodiscard]] Preferences effective_preferences() const noexcept;
    void replace_game(GameState game);
    [[nodiscard]] bool persistence_ready() const;
    void restore_game(GameState game,std::optional<PlayerId> end_ack);
    void substitute_controller(PlayerId id,ControllerKind kind,AiDifficulty difficulty);
    [[nodiscard]] bool can_edit_rules() const noexcept;
    [[nodiscard]] RuleChangePreview preview_rule_changes(const SetupRules& desired) const;
    void apply_rule_changes(const SetupRules& desired,const RuleChangePreview& confirmed);
    void apply_advanced(const AdvancedEdit& edit);
    void resign(PlayerId player,bool confirmed);
    void continue_solo();
    void end_solo();
    [[nodiscard]] bool ready() const noexcept;
    [[nodiscard]] bool waiting_for_card_ack() const noexcept { return card_ack_; }
    [[nodiscard]] bool acknowledge_card() noexcept;
    [[nodiscard]] std::optional<DiceRoll> animated_dice() const noexcept;
    [[nodiscard]] std::vector<DecisionAction> human_actions() const;
    // A stale actor/context or unavailable action is rejected without mutation.
    [[nodiscard]] bool submit(const DecisionContext& context, const DecisionAction& action);
    [[nodiscard]] bool submit_bid(const DecisionContext& context, Money amount);
    [[nodiscard]] bool confirm_bankruptcy(const DecisionContext& context,const BankruptcyPreview& preview);
    void update(std::uint64_t elapsed_ms,bool hold_pre_roll=false);
    // One deliberate press: roll or finish the turn, never a discretionary choice.
    [[nodiscard]] bool advance();
    [[nodiscard]] bool waiting_for_end_ack() const noexcept { return end_ack_.has_value(); }
    [[nodiscard]] std::optional<PlayerId> end_ack_actor() const noexcept { return end_ack_; }
    void request_pause(bool value);
    // Emergency host pause after a rejected arithmetic operation.
    void pause_after_error() noexcept;
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] bool pause_pending() const noexcept { return pause_requested_&&!paused_; }
    void request_transaction(TransactionKind kind);
    void close_transaction() noexcept;
    [[nodiscard]] std::optional<TransactionKind> transaction_request() const noexcept { return transaction_request_; }
    [[nodiscard]] std::optional<TransactionKind> open_transaction() const noexcept { return transaction_open_; }
    [[nodiscard]] std::vector<PlayerId> transaction_actors(TransactionKind kind) const;
    [[nodiscard]] std::optional<std::string> transaction_error(PlayerId actor,const DecisionAction& action) const;
    [[nodiscard]] std::vector<DecisionAction> transaction_actions(PlayerId actor) const;
    [[nodiscard]] bool submit_transaction(PlayerId actor,const DecisionAction& action);
    [[nodiscard]] bool submit_trade(const TradeTerms& terms,const TradePreview& confirmed);
    [[nodiscard]] bool submit_counter(std::uint64_t offer_id,const TradeTerms& terms,const TradePreview& confirmed);
    [[nodiscard]] bool respond_trade(PlayerId actor,std::uint64_t offer_id,bool accept);
    [[nodiscard]] std::optional<Event> take_event();
    // Dismiss presentation only, never advance a timer or execute a decision.
    void skip_delay() noexcept;
    // Read-only display override; game() always contains the authoritative destination.
    [[nodiscard]] std::optional<TokenPosition> displayed_token() const noexcept;
    [[nodiscard]] std::optional<GoCredit> pending_go_credit() const noexcept;

private:
    void record(const Snapshot& before, std::optional<PlayerId> actor,
                std::optional<DecisionKind> action, const AiStepPresentation& details,
                bool auction, std::optional<Money> bid_amount={});
    bool execute_human(const DecisionContext& context,const DecisionAction& action);
    void settle_host_requests();
    [[nodiscard]] bool safe_boundary() const noexcept;
    GameState game_;
    Preferences preferences_;
    TurnFlow flow_;
    bool paused_{},pause_requested_{},card_ack_{},card_ack_ai_{},fast_mode_{};
    std::optional<std::uint64_t> last_settlement_id_;
    std::uint64_t dice_remaining_ms_{};
    static constexpr std::uint64_t dice_duration_ms=650;
    std::optional<PlayerId> end_ack_;
    std::optional<TransactionKind> transaction_request_,transaction_open_;
    std::deque<Event> events_;
    std::uint64_t delay_ms_{};
    struct Travel {
        std::vector<TokenPosition> frames;
        std::uint64_t step_ms{}, elapsed_ms{};
    };
    std::optional<Travel> travel_;
    std::optional<GoCredit> go_credit_;
    std::size_t go_frame_{};
};

} // namespace property_game::app
