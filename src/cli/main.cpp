#include "property_game/engine.hpp"
#include "property_game/game_state.hpp"

#include <exception>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace {

void print_help(std::ostream& out) {
    out << "Usage: property-game [--help | --version | --board | --new-game NAME NAME [NAME...]]\n"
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

void print_setup(int argc, char* argv[]) {
    std::vector<property_game::PlayerSetup> players;
    for (int i = 2; i < argc; ++i) {
        players.push_back({argv[i], property_game::ControllerKind::human, std::nullopt});
    }
    const property_game::GameState game{property_game::make_us_board(), {}, std::move(players)};
    std::cout << "Initialized " << game.players().size() << " players.\n";
    for (const auto& player : game.players()) {
        std::cout << player.setup.name << ": " << game.board().currency() << player.cash << '\n';
    }
    std::cout << "Awaiting starting-order rolls (not implemented yet).\n";
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc == 1) {
            std::cout << "property-game " << property_game::engine_version()
                      << "\nGameplay is not implemented yet.\n";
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
        if (argument == "--new-game") {
            print_setup(argc, argv);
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
