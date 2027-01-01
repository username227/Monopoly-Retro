#pragma once

#include "property_game/money.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace property_game {

// Identifier values are independent of positions and display labels.
enum class SpaceId : std::uint16_t {};
enum class GroupId : std::uint16_t {
    brown = 1, light_blue, pink, orange, red, yellow, green, dark_blue,
    railroad, utility
};
enum class SpaceKind {
    go, street, community_chest, income_tax, railroad, chance, jail,
    utility, free_parking, go_to_jail, luxury_tax
};

struct StreetRents {
    Money house_cost{};
    Money hotel_cost{};
    // Index 0: undeveloped, 1..4: houses, 5: hotel.
    std::array<Money, 6> by_level{};
};
struct RailroadRents {
    std::array<Money, 4> by_count{};
};
struct UtilityRents {
    std::array<std::uint32_t, 2> dice_multiplier{};
};
using RentSchedule = std::variant<StreetRents, RailroadRents, UtilityRents>;

struct DeedDefinition {
    GroupId group{};
    Money price{};
    Money mortgage_value{};
    RentSchedule rents{};
};

struct SpaceDefinition {
    SpaceId id{};
    SpaceKind kind{};
    std::string name;
    std::optional<DeedDefinition> deed;
};

// Regional economic defaults; the selected tax rule will be resolved in a
// later checkpoint, rather than treating a tax square as an ownable deed.
struct TaxDefaults {
    Money income_flat{200};
    std::uint32_t historical_income_percent{10};
    Money historical_luxury{75};
    Money modern_luxury{100};
};

class BoardDefinition {
public:
    static constexpr std::size_t space_count = 40;
    using Spaces = std::array<SpaceDefinition, space_count>;

    // Validates the supported 40-space topology and all economic data.
    BoardDefinition(std::string profile_id, std::uint32_t version,
                    std::string currency, Spaces spaces, TaxDefaults taxes = {});
    [[nodiscard]] const std::string& profile_id() const noexcept { return profile_id_; }
    [[nodiscard]] std::uint32_t version() const noexcept { return version_; }
    [[nodiscard]] const std::string& currency() const noexcept { return currency_; }
    [[nodiscard]] const TaxDefaults& taxes() const noexcept { return taxes_; }
    [[nodiscard]] const Spaces& spaces() const noexcept { return spaces_; }
    [[nodiscard]] const SpaceDefinition& at_position(std::size_t position) const;
    [[nodiscard]] const SpaceDefinition& by_id(SpaceId id) const;
    [[nodiscard]] std::size_t position_of(SpaceId id) const;

private:
    std::string profile_id_;
    std::uint32_t version_;
    std::string currency_;
    Spaces spaces_;
    TaxDefaults taxes_;
};

// Initial US geographic/economic profile; no UI or original assets.
[[nodiscard]] BoardDefinition make_us_board();
[[nodiscard]] BoardDefinition make_uk_board();

} // namespace property_game
