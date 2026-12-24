#include "property_game/engine.hpp"
#include "property_game/game_state.hpp"

#include <charconv>
#include <exception>
#include <stdexcept>
#include <system_error>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace {

void print_help(std::ostream& out) {
    out << "Usage: property-game [--help | --version | --board | --new-game NAME NAME [NAME...] | --start-game SEED NAME NAME [NAME...]]\n"
           "Inspect the native board and initialize 2-6 local human players.\n";
}

void print_board() {
    const auto board = property_game::make_us_board();
    for (std::size_t pos = 0; pos < board.spaces().size(); ++pos) {
        const auto& space = board.at_position(pos);
        std::cout << pos << ": " << space.name;
        if (space.deed) {
            std::cout << " (" << board.currency() << space.deed->price << ')';
        }
        std::cout << '\n';
    }
}

void print_setup(int argc, char* argv[], bool start_order = false) {
    std::uint64_t seed = 0;
    if (start_order) {
        if (argc < 3) {
            throw std::invalid_argument("Starting order requires a numeric seed");
        }
        const std::string_view input{argv[2]};
        const auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), seed);
        if (error != std::errc{} || end != input.data() + input.size()) {
            throw std::invalid_argument("Invalid unsigned seed");
        }
    } else {
        seed = property_game::new_game_seed();
    }
    std::vector<property_game::PlayerSetup> players;
    for (int i = start_order ? 3 : 2; i < argc; ++i) {
        players.push_back({argv[i], property_game::ControllerKind::human, std::nullopt});
    }
    property_game::GameState game{property_game::make_us_board(), {}, std::move(players), seed};
    std::cout << "Initialized " << game.players().size() << " players.\n";
    std::cout << "Game seed: " << game.initial_seed() << '\n';
    for (const auto& player : game.players()) {
        std::cout << player.setup.name << ": " << game.board().currency() << player.cash << '\n';
    }
    if (!start_order) {
        std::cout << "Awaiting starting-order rolls.\n";
        return;
    }
    // Each call completes one roll, never an unbounded engine action. The CLI
    // limits demonstration output in the unlikely event of persistent ties.
    std::size_t rolls = 0;
    while (const auto id = game.next_order_player()) {
        if (++rolls > 1000U) {
            throw std::runtime_error("Starting-order demonstration roll limit reached");
        }
        const auto result = game.roll_for_order(*id);
        std::cout << game.player(*id).setup.name << " rolled " << result.dice.first
                  << " + " << result.dice.second << '\n';
    }
    if (const auto first = game.current_player()) {
        std::cout << "First player: " << game.player(*first).setup.name << '\n';
        std::cout << "Awaiting the first movement roll.\n";
    }
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc == 1) {
            std::cout << "property-game " << property_game::engine_version()
                      << "\nHeadless engine available; interactive gameplay interface not implemented yet.\n";
            return 0;
        }
        const std::string_view argument{argv[1]};
        if (argc == 2) {
            if (argument == "--version") {
                std::cout << "property-game " << property_game::engine_version() << '\n';
                return 0;
            }
            if (argument == "--help" || argument == "-h") {
                print_help(std::cout);
                return 0;
            }
            if (argument == "--board") {
                print_board();
                return 0;
            }
        }
        if (argument == "--new-game" || argument == "--start-game") {
            print_setup(argc, argv, argument == "--start-game");
            return 0;
        }
    } catch (const std::exception& error) {
        std::cerr << "Setup failed: " << error.what() << '\n';
        return 2;
    }
    std::cerr << "Invalid arguments.\n";
    print_help(std::cerr);
    return 2;
}
