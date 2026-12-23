#pragma once

#include <string_view>

namespace property_game {

// Returns the version of the linked native engine, independent of any UI.
[[nodiscard]] std::string_view engine_version() noexcept;

} // namespace property_game
