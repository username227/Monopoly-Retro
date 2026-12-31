#pragma once

#include "property_game/board.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace property_game {

enum class PlayerId : std::uint8_t {};

// A separate ledger for board lifetime and each contiguous ownership period.
// All cash categories are nonnegative actual cash flows, not asset valuations.
struct PropertyLedger {
    Money rent_received{};
    Money rent_written_off{};
    Money acquisition_cash{};
    Money disposition_cash{};
    Money construction_cost{};
    Money building_resale{};
    Money forced_building_resale{}; // subset of building_resale
    Money building_basis_removed{};
    Money forced_basis_removed{}; // includes zero-refund forced sales
    Money mortgage_advances{};
    Money mortgage_principal_repaid{};
    Money mortgage_interest_paid{};
    Money mortgage_transfer_fees{};
    Money mortgage_principal_written_off{};
    Money noncash_acquired_face_value{}; // nominal received deed value; not a cash cost
    [[nodiscard]] Money operating_return() const;
    [[nodiscard]] Money acquisition_adjusted_return() const;
    bool operator==(const PropertyLedger&) const = default;
};

struct OwnershipPeriod {
    PlayerId owner{};
    std::uint64_t acquired_at_move{};
    std::optional<std::uint64_t> ended_at_move;
    std::uint64_t arrivals{};
    PropertyLedger ledger;
};

struct SquareStatistics {
    std::uint64_t arrivals{};
    std::vector<std::uint64_t> player_arrivals; // setup-seat order
    PropertyLedger lifetime;
    std::vector<OwnershipPeriod> ownership_periods;
};

struct PlayerFinanceStatistics {
    Money rent_paid{};
    Money rent_received{};
    Money taxes_paid{};
    Money jail_fines_paid{};
    Money card_payments{};
    Money card_receipts{};
    Money salary_received{};
    Money bank_shortfall{};
    std::uint64_t completed_moves{};
    Money go_bonus_received{};
    Money snake_eyes_received{};
    Money parking_fixed_received{};
    Money parking_jackpot_received{};
};

// Movement dice only (including attempts to leave jail), not order/utility rolls.
struct PlayerActivityStatistics {
    std::array<std::uint64_t,39> dice_totals{}; // sums 2 through 40
    std::uint64_t doubles{},jail_entries{},jail_rolls{},turns{},auction_bids{},auctions_won{},trades{};
    bool complete{true}; // older saves lack these counters
    bool operator==(const PlayerActivityStatistics&) const = default;
};

struct LiquidationEstimate {
    Money building_refund{};
    Money mortgage_advances{};
    Money total_cash{};
    // Feasible inventory/cash sequence, not necessarily the maximum or legal
    // during the current turn. Does not include negotiated sales.
    bool exact_maximum{};
};

struct WealthSnapshot {
    PlayerId player{};
    bool active{};
    Money cash{};
    Money deed_face_value{};
    Money building_basis{};
    Money mortgage_principal{};
    Money redemption_interest{};
    Money gross_tax_worth{};
    Money book_net_worth{};
    Money outstanding_debt{};
    std::uint32_t deeds{};
    std::uint32_t houses{};
    std::uint32_t hotels{};
    LiquidationEstimate liquidation;
};

struct RankedWealth {
    PlayerId player{};
    Money book_net_worth{};
    std::size_t rank{}; // shared competition rank, seat-order ties
};

struct RankedLanding {
    SpaceId space{};
    std::uint64_t arrivals{};
};

struct RentOrigin {
    SpaceId space{};
    std::size_t period{};
    bool operator==(const RentOrigin&) const = default;
};

// Checked wide counters, exposed for deterministic boundary tests.
void increment_stat_counter(std::uint64_t& count);

} // namespace property_game
