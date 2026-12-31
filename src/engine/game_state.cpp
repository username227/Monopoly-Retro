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
        if (player.personality_id || player.profile) {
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
      speed_rng_(seed ^ UINT64_C(0xe9c7b149d62a830f)),
      luck_rng_(seed ^ UINT64_C(0x57b349ac8e1d620f)),
      cheating_rng_(seed ^ UINT64_C(0xd5f0689ec3b2714a)),
      chance_(make_deck(board_, DeckKind::chance, rules_.chance_deck, seed ^ UINT64_C(0xb83e7c4d1aa92035))),
      chest_(make_deck(board_, DeckKind::community_chest, rules_.community_chest_deck, seed ^ UINT64_C(0x7c035f18a4e2d96b))) {
    const auto funding = initial_funding(rules_, players.size());
    validate_starting_distribution(board_, rules_, players.size());
    std::vector<std::uint64_t> profile_ids;
    for (const auto& setup : players) {
        validate_controller(setup);
        if (setup.human_profile_id) {
            if (setup.controller != ControllerKind::human || std::find(profile_ids.begin(),profile_ids.end(),setup.human_profile_id)!=profile_ids.end())
                throw std::invalid_argument("Invalid or duplicate human profile");
            profile_ids.push_back(setup.human_profile_id);
        }
    }
    if (rules_.cheating_enabled && std::count_if(players.begin(), players.end(),
        [](const auto& p){ return p.controller == ControllerKind::human; }) > 1)
        throw std::invalid_argument("Cheating requires at most one human seat");
    bank_.cash_reserve = funding.bank_reserve;
    bank_.houses_available = inventory_limit(rules_.house_limit);
    bank_.hotels_available = inventory_limit(rules_.hotel_limit);

    square_stats_.resize(board_.spaces().size());
    for (auto& stats : square_stats_) stats.player_arrivals.resize(players.size());
    player_stats_.resize(players.size());
    players_.reserve(players.size());
    for (auto& setup : players) {
        const auto id = static_cast<PlayerId>(players_.size() + 1);
        players_.push_back(PlayerState{id, std::move(setup), board_.at_position(0).id,
                                      effective_starting_cash(rules_)});
        initialize_personality(players_.back());
        if (rules_.cheating_enabled) players_.back().advanced.cheats_left = rules_.max_cheat_attempts;
        order_candidates_.push_back(id);
    }
    for (std::size_t pos = 0; pos < board_.spaces().size(); ++pos) {
        if (board_.at_position(pos).deed) {
            properties_[pos].emplace();
        }
    }
    if (rules_.starting_deeds_per_player != 0) {
        std::vector<SpaceId> deeds;
        for (const auto& space : board_.spaces()) if (space.deed) deeds.push_back(space.id);
        DiceGenerator deal_rng(seed ^ UINT64_C(0x9f146be768866a51));
        for (std::size_t n=deeds.size();n>1;--n)
            std::swap(deeds[n-1],deeds[static_cast<std::size_t>(deal_rng.uniform_below(n))]);
        std::size_t cursor=0;
        for (std::uint32_t round=0;round<rules_.starting_deeds_per_player;++round) {
            for (auto& p : players_) {
                const auto space=deeds.at(cursor++);
                const auto price=rules_.starting_deeds_paid ? board_.by_id(space).deed->price : Money{0};
                transfer_cash(p.id,std::nullopt,price);
                mutable_property(space).owner=p.id;
                record_ownership(space,p.id,price);
            }
        }
    }
}

void GameState::initialize_personality(PlayerState& p) {
    if(p.setup.controller==ControllerKind::human) {
        p.personality.reset();
        return;
    }
    auto profile=p.setup.controller==ControllerKind::random_ai ?
        make_random_ai_profile(initial_seed_ ^ UINT64_C(0x83b924fcd1a7e052) ^
            (static_cast<std::uint64_t>(p.id)*UINT64_C(0x9e3779b97f4a7c15)),p.setup.random_difficulty) :
        (p.setup.profile ? *p.setup.profile : make_predefined_ai_profile(*p.setup.personality_id));
    validate_ai_profile(profile);
    if (p.setup.controller==ControllerKind::predefined_ai) {
        const auto standard=make_predefined_ai_profile(*p.setup.personality_id);
        // Custom seats and nonstandard combinations are excluded from
        // standard personality statistics, even when traits equal the defaults.
        p.custom_ai=p.custom_ai||*p.setup.personality_id=="custom"||profile!=standard;
    }
    if(profile.settings.sell_willingness==0U) profile.settings.never_sell=true;
    p.personality=std::move(profile.personality);
    p.advanced=profile.settings;
    // The setup-only input is consumed; resolved identity and live settings
    // now constitute the authoritative snapshot.
    p.setup.profile.reset();
    p.setup.random_difficulty=AiDifficulty::normal;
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
