#include "property_game/game_state.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <utility>

namespace property_game {
namespace {

bool blank(const std::string& value) {
    return value.empty() || std::all_of(value.begin(), value.end(), [](char ch) {
        return std::isspace(static_cast<unsigned char>(ch)) != 0;
    });
}

std::optional<std::uint32_t> inventory_limit(std::uint32_t limit) {
    if (limit == 0) {
        return std::nullopt;
    }
    return limit;
}

void validate_controller(const PlayerSetup& player) {
    if (blank(player.name)) {
        throw std::invalid_argument("Player name cannot be blank");
    }
    switch (player.controller) {
    case ControllerKind::human:
    case ControllerKind::random_ai:
        if (player.personality_id) {
            throw std::invalid_argument("Only predefined AI accepts a personality ID");
        }
        break;
    case ControllerKind::predefined_ai:
        if (!player.personality_id || blank(*player.personality_id)) {
            throw std::invalid_argument("Predefined AI requires a personality ID");
        }
        break;
    default:
        throw std::invalid_argument("Unknown controller type");
    }
}

} // namespace

GameState::GameState(BoardDefinition board, SetupRules rules, std::vector<PlayerSetup> players,
                     std::uint64_t seed)
    : board_(std::move(board)), rules_(std::move(rules)), initial_seed_(seed), dice_(seed),
      intervention_rng_(seed ^ UINT64_C(0x87a142648b947ee3)),
      chance_(make_deck(board_, DeckKind::chance, rules_.chance_deck, seed ^ UINT64_C(0xb83e7c4d1aa92035))),
      chest_(make_deck(board_, DeckKind::community_chest, rules_.community_chest_deck, seed ^ UINT64_C(0x7c035f18a4e2d96b))) {
    if (players.size() < min_players || players.size() > max_players) {
        throw std::invalid_argument("A new game requires two to six players");
    }
    if (rules_.starting_cash < 0 || rules_.go_salary < 0 || rules_.jail_fine < 0 ||
        rules_.jail_attempt_limit == 0 || rules_.dice_sides < 2 || rules_.dice_sides > 20 ||
        (rules_.bank_budget && *rules_.bank_budget < 0) ||
        rules_.auction_opening <= 0 || rules_.auction_increment <= 0 ||
        (rules_.houses_before_hotel != 3 && rules_.houses_before_hotel != 4) ||
        rules_.mortgage_interest_percent > 100 ||
        (rules_.mortgage_transfer_mode != MortgageTransferMode::historical_choice &&
         rules_.mortgage_transfer_mode != MortgageTransferMode::immediate_redemption &&
         rules_.mortgage_transfer_mode != MortgageTransferMode::defer) ||
        (rules_.income_flat && *rules_.income_flat < 0) ||
        (rules_.income_percent && *rules_.income_percent > 100) ||
        (rules_.luxury_tax && *rules_.luxury_tax < 0) ||
        (rules_.utility_roll_mode != UtilityRollMode::movement &&
         rules_.utility_roll_mode != UtilityRollMode::fresh) ||
        (rules_.income_tax_mode != IncomeTaxMode::choice &&
         rules_.income_tax_mode != IncomeTaxMode::flat &&
         rules_.income_tax_mode != IncomeTaxMode::percentage &&
         rules_.income_tax_mode != IncomeTaxMode::lower)) {
        throw std::invalid_argument("Invalid starting rule values");
    }
    Money distributed_cash = 0;
    for (const auto& setup : players) {
        validate_controller(setup);
        distributed_cash = checked_add(distributed_cash, rules_.starting_cash);
    }
    if (rules_.bank_budget && distributed_cash > *rules_.bank_budget) {
        throw std::invalid_argument("Finite money supply cannot fund starting balances");
    }
    if (rules_.bank_budget) {
        bank_.cash_reserve = checked_subtract(*rules_.bank_budget, distributed_cash);
    }
    bank_.houses_available = inventory_limit(rules_.house_limit);
    bank_.hotels_available = inventory_limit(rules_.hotel_limit);

    square_stats_.resize(board_.spaces().size());
    for (auto& stats : square_stats_) stats.player_arrivals.resize(players.size());
    player_stats_.resize(players.size());
    players_.reserve(players.size());
    for (auto& setup : players) {
        const auto id = static_cast<PlayerId>(players_.size() + 1);
        players_.push_back(PlayerState{id, std::move(setup), board_.at_position(0).id,
                                      rules_.starting_cash});
        order_candidates_.push_back(id);
    }
    for (std::size_t pos = 0; pos < board_.spaces().size(); ++pos) {
        if (board_.at_position(pos).deed) {
            properties_[pos].emplace();
        }
    }
}

const PlayerState& GameState::player(PlayerId id) const {
    for (const auto& player_state : players_) {
        if (player_state.id == id) {
            return player_state;
        }
    }
    throw std::out_of_range("Unknown player ID");
}

const PropertyState& GameState::property(SpaceId id) const {
    const auto& state = properties_[board_.position_of(id)];
    if (!state) {
        throw std::invalid_argument("Space does not have an ownership record");
    }
    return *state;
}

} // namespace property_game
