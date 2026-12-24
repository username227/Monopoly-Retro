#pragma once
#include "property_game/save_game.hpp"

namespace property_game {
struct SaveCodec {
    static SaveBytes encode(const GameState&);
    static GameState decode(std::span<const std::uint8_t>);
    static void validate(const GameState&);
private:
    template<class Archive> static void fields(Archive&, GameState&);
    template<class Archive> static void fields_v2(Archive&, GameState&);
    template<class Archive> static void fields_v3(Archive&, GameState&);
    template<class Archive> static void fields_v4(Archive&, GameState&);
    template<class Archive> static void fields_v5(Archive&, GameState&);
};
}
