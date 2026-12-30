#include "property_game/board.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace property_game {
namespace {

bool nonnegative(const auto& values) {
    return std::all_of(values.begin(), values.end(), [](auto amount) { return amount >= 0; });
}

void validate_deed(const SpaceDefinition& space) {
    const bool ownable = space.kind == SpaceKind::street ||
                         space.kind == SpaceKind::railroad ||
                         space.kind == SpaceKind::utility;
    if (ownable != space.deed.has_value()) {
        throw std::invalid_argument("Deed must appear only on ownable spaces");
    }
    if (!space.deed) {
        return;
    }
    const auto& deed = *space.deed;
    if (static_cast<std::uint16_t>(deed.group) == 0 ||
        deed.price < 0 || deed.mortgage_value < 0 || deed.mortgage_value > deed.price) {
        throw std::invalid_argument("Invalid deed group, price or mortgage value");
    }
    switch (space.kind) {
    case SpaceKind::street: {
        const auto* rents = std::get_if<StreetRents>(&deed.rents);
        if (!rents || rents->house_cost < 0 || rents->hotel_cost < 0 ||
            !nonnegative(rents->by_level)) {
            throw std::invalid_argument("Invalid street rent or improvement costs");
        }
        break;
    }
    case SpaceKind::railroad: {
        const auto* rents = std::get_if<RailroadRents>(&deed.rents);
        if (!rents || !nonnegative(rents->by_count)) {
            throw std::invalid_argument("Invalid railroad rent schedule");
        }
        break;
    }
    case SpaceKind::utility:
        if (!std::holds_alternative<UtilityRents>(deed.rents)) {
            throw std::invalid_argument("Invalid utility rent schedule");
        }
        break;
    default:
        throw std::invalid_argument("Invalid deed type");
    }
}

SpaceDefinition special(unsigned id, SpaceKind kind, std::string name) {
    return {static_cast<SpaceId>(id), kind, std::move(name), std::nullopt};
}

SpaceDefinition street(unsigned id, std::string name, GroupId group, Money price,
                       Money cost, std::array<Money, 6> rents) {
    return {static_cast<SpaceId>(id), SpaceKind::street, std::move(name),
            DeedDefinition{group, price, price / 2, StreetRents{cost, cost, rents}}};
}

SpaceDefinition railroad(unsigned id, std::string name) {
    return {static_cast<SpaceId>(id), SpaceKind::railroad, std::move(name),
            DeedDefinition{GroupId::railroad, 200, 100, RailroadRents{{25, 50, 100, 200}}}};
}

SpaceDefinition utility(unsigned id, std::string name) {
    return {static_cast<SpaceId>(id), SpaceKind::utility, std::move(name),
            DeedDefinition{GroupId::utility, 150, 75, UtilityRents{{4, 10}}}};
}

} // namespace

BoardDefinition::BoardDefinition(std::string profile_id, std::uint32_t version,
                                 std::string currency, Spaces spaces, TaxDefaults taxes)
    : profile_id_(std::move(profile_id)), version_(version), currency_(std::move(currency)),
      spaces_(std::move(spaces)), taxes_(taxes) {
    if (profile_id_.empty() || version_ == 0 || currency_.empty() ||
        spaces_.front().kind != SpaceKind::go) {
        throw std::invalid_argument("Invalid board profile or starting space");
    }
    if (taxes_.income_flat < 0 || taxes_.historical_income_percent > 100 ||
        taxes_.historical_luxury < 0 || taxes_.modern_luxury < 0) {
        throw std::invalid_argument("Invalid regional tax defaults");
    }
    std::set<SpaceId> ids;
    std::map<SpaceKind, std::size_t> counts;
    std::map<GroupId, std::pair<SpaceKind, std::size_t>> groups;
    for (const auto& space : spaces_) {
        if (space.name.empty() || !ids.insert(space.id).second) {
            throw std::invalid_argument("Empty name or duplicate space ID");
        }
        ++counts[space.kind];
        validate_deed(space);
        if (space.deed) {
            auto [it, inserted] = groups.try_emplace(space.deed->group, space.kind, 0U);
            if (!inserted && it->second.first != space.kind) {
                throw std::invalid_argument("A property group cannot mix space types");
            }
            ++it->second.second;
        }
    }
    // This checkpoint supports the conventional 40-space composition. Positions
    // beyond the start are data, not fixed assumptions in the validation code.
    if (counts[SpaceKind::go] != 1 || counts[SpaceKind::jail] != 1 ||
        counts[SpaceKind::free_parking] != 1 || counts[SpaceKind::go_to_jail] != 1 ||
        counts[SpaceKind::community_chest] != 3 || counts[SpaceKind::chance] != 3 ||
        counts[SpaceKind::income_tax] != 1 || counts[SpaceKind::luxury_tax] != 1 ||
        counts[SpaceKind::street] != 22 || counts[SpaceKind::railroad] != 4 ||
        counts[SpaceKind::utility] != 2) {
        throw std::invalid_argument("Unsupported board composition");
    }
    for (const auto& [group, composition] : groups) {
        (void)group;
        const auto [kind, count] = composition;
        if ((kind == SpaceKind::railroad && count > 4) ||
            (kind == SpaceKind::utility && count > 2)) {
            throw std::invalid_argument("Property group exceeds rent schedule capacity");
        }
    }
}

const SpaceDefinition& BoardDefinition::at_position(std::size_t position) const {
    return spaces_.at(position);
}

const SpaceDefinition& BoardDefinition::by_id(SpaceId id) const {
    return spaces_[position_of(id)];
}

std::size_t BoardDefinition::position_of(SpaceId id) const {
    for (std::size_t position = 0; position < spaces_.size(); ++position) {
        if (spaces_[position].id == id) {
            return position;
        }
    }
    throw std::out_of_range("Unknown board space ID");
}

BoardDefinition make_us_board() {
    using K = SpaceKind;
    using G = GroupId;
    return BoardDefinition{"us-classic", 1, "$", {{
        special(0, K::go, "GO"),
        street(1, "Mediterranean Avenue", G::brown, 60, 50, {2,10,30,90,160,250}),
        special(2, K::community_chest, "Community Chest"),
        street(3, "Baltic Avenue", G::brown, 60, 50, {4,20,60,180,320,450}),
        special(4, K::income_tax, "Income Tax"),
        railroad(5, "Reading Railroad"),
        street(6, "Oriental Avenue", G::light_blue, 100, 50, {6,30,90,270,400,550}),
        special(7, K::chance, "Chance"),
        street(8, "Vermont Avenue", G::light_blue, 100, 50, {6,30,90,270,400,550}),
        street(9, "Connecticut Avenue", G::light_blue, 120, 50, {8,40,100,300,450,600}),
        special(10, K::jail, "Jail / Just Visiting"),
        street(11, "St. Charles Place", G::pink, 140, 100, {10,50,150,450,625,750}),
        utility(12, "Electric Company"),
        street(13, "States Avenue", G::pink, 140, 100, {10,50,150,450,625,750}),
        street(14, "Virginia Avenue", G::pink, 160, 100, {12,60,180,500,700,900}),
        railroad(15, "Pennsylvania Railroad"),
        street(16, "St. James Place", G::orange, 180, 100, {14,70,200,550,750,950}),
        special(17, K::community_chest, "Community Chest"),
        street(18, "Tennessee Avenue", G::orange, 180, 100, {14,70,200,550,750,950}),
        street(19, "New York Avenue", G::orange, 200, 100, {16,80,220,600,800,1000}),
        special(20, K::free_parking, "Free Parking"),
        street(21, "Kentucky Avenue", G::red, 220, 150, {18,90,250,700,875,1050}),
        special(22, K::chance, "Chance"),
        street(23, "Indiana Avenue", G::red, 220, 150, {18,90,250,700,875,1050}),
        street(24, "Illinois Avenue", G::red, 240, 150, {20,100,300,750,925,1100}),
        railroad(25, "B&O Railroad"),
        street(26, "Atlantic Avenue", G::yellow, 260, 150, {22,110,330,800,975,1150}),
        street(27, "Ventnor Avenue", G::yellow, 260, 150, {22,110,330,800,975,1150}),
        utility(28, "Water Works"),
        street(29, "Marvin Gardens", G::yellow, 280, 150, {24,120,360,850,1025,1200}),
        special(30, K::go_to_jail, "Go to Jail"),
        street(31, "Pacific Avenue", G::green, 300, 200, {26,130,390,900,1100,1275}),
        street(32, "North Carolina Avenue", G::green, 300, 200, {26,130,390,900,1100,1275}),
        special(33, K::community_chest, "Community Chest"),
        street(34, "Pennsylvania Avenue", G::green, 320, 200, {28,150,450,1000,1200,1400}),
        railroad(35, "Short Line Railroad"),
        special(36, K::chance, "Chance"),
        street(37, "Park Place", G::dark_blue, 350, 200, {35,175,500,1100,1300,1500}),
        special(38, K::luxury_tax, "Luxury Tax"),
        street(39, "Boardwalk", G::dark_blue, 400, 200, {50,200,600,1400,1700,2000})
    }}};
}

BoardDefinition make_uk_board() {
    auto spaces=make_us_board().spaces();
    const std::array<std::pair<std::size_t,const char*>,28> names{{
        {1,"Old Kent Road"},{3,"Whitechapel Road"},{5,"King's Cross Station"},
        {6,"The Angel Islington"},{8,"Euston Road"},{9,"Pentonville Road"},
        {11,"Pall Mall"},{12,"Electric Company"},{13,"Whitehall"},{14,"Northumberland Avenue"},
        {15,"Marylebone Station"},{16,"Bow Street"},{18,"Marlborough Street"},{19,"Vine Street"},
        {21,"Strand"},{23,"Fleet Street"},{24,"Trafalgar Square"},{25,"Fenchurch Street Station"},
        {26,"Leicester Square"},{27,"Coventry Street"},{28,"Water Works"},{29,"Piccadilly"},
        {31,"Regent Street"},{32,"Oxford Street"},{34,"Bond Street"},{35,"Liverpool Street Station"},
        {37,"Park Lane"},{39,"Mayfair"}
    }};
    for(const auto& [position,name]:names) spaces[position].name=name;
    spaces[38].name="Super Tax";
    return BoardDefinition{"uk-classic",1,"GBP ",std::move(spaces),{200,10,100,100}};
}

} // namespace property_game
