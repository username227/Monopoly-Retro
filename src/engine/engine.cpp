#include "property_game/engine.hpp"
#include "property_game/version.hpp"

namespace property_game {

std::string_view engine_version() noexcept {
    return detail::build_version;
}

} // namespace property_game
