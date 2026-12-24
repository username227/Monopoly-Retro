# Phase 3 — Rules and customization

This plan builds on the completed [Phase 2 engine](phase-2-verification.md) and the [Phase 1 functional specification](functional-specification.md). The baseline remains intact; the explicit latest decisions below supersede earlier conflicting proposals. The game remains headless until Phase 5.

| Checkpoint | Work |
|---|---|
| 3.1 | Rule configuration model, validation, stable catalog and change classification |
| 3.2 | Free Parking fixed reward and accumulated tax jackpot; GO landing and snake-eyes bonuses |
| 3.3 | Remaining economic, banking, property and jail rule options |
| 3.4 | Starting property distribution, short and timed games, victory and ties |
| 3.5 | Optional Speed Die, including pending choices and saved state |
| 3.6 | Presets, editable persistent configurations and validated mid-game rule transactions |
| 3.7 | Integration, regression testing and milestone verification |

## Latest design decisions

### Free Parking (3.2)

Official no-payment behavior remains default. Two independent options:
- Fixed payment on arrival, disabled by default, with configurable nonnegative amount.
- Accumulated tax jackpot, disabled by default. Only paid income and property/luxury taxes contribute; no jail fines, card penalties, ordinary rents, property purchases or other payments contribute.

Either, both or neither may be enabled. If both are enabled, a landing collects both. The accumulated amount resets to zero on collection; no compulsory seed/refill. This supersedes the earlier mutually exclusive mode and automatic refill proposal. The finite bank must conserve currency, including escrow, and follow the established mandatory-payout/shortfall policy. Enabling/disabling tax accumulation must not silently create or destroy escrow. Exact payout event handling, tax debt partial settlements and save migration are part of 3.2.

### Speed Die (3.5)

Off by default, a separate Game Rules submenu in Phase 5. Setup-only selection, requires two regular six-sided dice; configurable extra starting cash, default 1,000 when enabled. Apply the established special-die movement rules, individual activation after the first salary lap, regular dice for doubles/jail release, triple-number location selection, and numeric third-die value for utility rent where applicable. Other enabled house rules continue to operate normally. Do not include the special die in jail-release throws. Store pending choices, random state and activation in native saves. AI choices, luck and special controlled throws are Phase 4 work. This supersedes the earlier fixed-extra-cash assumption.

## Checkpoint 3.1 implementation

`property_game/rules.hpp` is the independent configuration interface. Existing `SetupRules` fields, defaults and serialized order are unchanged. The public preflight API separates scalar/deck-option validation, checked initial funding and board-aware deck definition validation. The same funding logic initializes the engine; save validation checks the actual rule values without incorrectly demanding that a reduced mid-game budget fund the original starting cash again.

The catalog identifies each of the 37 existing settings with a stable key and typed ID. Its policy categories are setup-only, prospective, state-validated and advanced-only. A deterministic field diff reports changes without applying anything; custom deck contents are compared as part of their setting. Policy classification describes the planned editor, not current authority. In particular the setup-only opt-in to Advanced Game Controls remains locked, diagnostic logging remains gated, and existing access requirements for intervention and solo-continuation commands are unchanged. Runtime rule transactions, preset application, configuration persistence and new gameplay fields are subsequent checkpoints.

This checkpoint deliberately maintains version-one native save bytes and existing default behavior. Future fields that affect games will need explicit versioned persistence and migration, not appended silently to the v1 format. No artwork, UI, legacy data import or AI is introduced.
