#include "property_game/engine.hpp"

#include <iostream>
#include <string_view>

namespace {

void print_help(std::ostream& out) {
    out << "Usage: property-game [--help | --version]\n"
           "Native property-trading engine (foundation checkpoint).\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 1) {
        std::cout << "property-game " << property_game::engine_version()
                  << "\nGameplay is not implemented yet.\n";
        return 0;
    }
    if (argc == 2) {
        const std::string_view argument{argv[1]};
        if (argument == "--version") {
            std::cout << "property-game " << property_game::engine_version() << '\n';
            return 0;
        }
        if (argument == "--help" || argument == "-h") {
            print_help(std::cout);
            return 0;
        }
    }
    std::cerr << "Invalid arguments.\n";
    print_help(std::cerr);
    return 2;
}
