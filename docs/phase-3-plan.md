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

## Checkpoint 3.2 implementation

- Free Parking fixed reward is an optional nonnegative cash amount (unset is off); the separate tax jackpot flag defaults off. Settled income and luxury/property tax obligations divert actual paid funds into escrow rather than the bank's spendable reserve. Partial bankruptcy contributes only the recovery; an outstanding obligation contributes nothing until settled. A landing collects the funded jackpot in full and clears it, then pays the independent fixed reward subject to available bank reserve. Other cash transfers never seed the pot.
- The exact-GO reward is one additional configured GO salary, off by default. It applies to eligible forward movement and forward card advances with salary enabled, not backward movement, relocation or direct jail. Normal salary is accounted for first and separately.
- Snake-eyes is an optional configurable nonnegative reward, unset by default. Ordinary movement with two primary ones earns it (including a movement that actually lands on Go To Jail); starting-order rolls, fresh utility dice, jailed release rolls and a third consecutive doubles roll that sends a player directly to jail do not. If enabled, a suggested UI amount is 500. Actual bank awards are capped and report paid amount and shortfall, with separate player statistics. All mutations are atomic.
- The rule catalog now contains 41 settings. Jackpot changes are state-validated: the future live editor must reject disabling a funded jackpot until it is collected, or offer an explicit audited settlement. No runtime rule editor exists yet.
- Native saves use format 2: the v1 payload layout is retained and the new rules, reward statistics and last card GO bonus are appended. Version-one saves load with all new rewards off and zero new statistics. Escrow is conserved in finite-bank mode and rejected if the jackpot is disabled. A regression fixture verifies the exact previous v1 payload length and checksum and migration to v2.

## Checkpoint 3.3 implementation

Reviewed the Phase 1 rule contract and acceptance cases against the engine. The existing rule fields already implement the configurable economic, property and jail variants: no new persisted setting or default change is needed for those rules.

| Area | Engine coverage |
|---|---|
| Bank and financing | Unlimited default; finite total including player cash and parking escrow; capped mandatory awards; reject unfundable ordinary advances, sales and acquisitions; capped forced liquidation; financing during optional acquisitions and mandatory debts. |
| Auctions and acquisition | Configurable minimum/increment, decline/unaffordable purchase, first-circuit eligibility (including trades), independent bank-bankruptcy auctions, limited-piece building auctions and confirmed acquisition previews. |
| Development and rent | Independent full-group/even rules, independent finite/unlimited caps, 3/4-house hotel threshold, mortgaged-group bonus option, fresh/movement utility dice, automatic redistribution and inventory-safe resale. |
| Taxes and mortgages | Historical/flat/percentage/lower income tax, historical/modern/custom luxury tax, custom rates and locked mortgage interest, three transfer policies. |
| Jail and bankruptcy | Five individual jail permissions, configurable fine and attempt limit, emergency debt exceptions, retained release cards, bankruptcy auctions and solo continuation. |

The setup-rule API now provides a derived three-state jail-permission summary (all allowed, all denied, mixed) and an explicit bulk setter for the five existing fields. The five rule IDs remain independent, with no competing stored master flag. A shared effective-tax resolver supplies the configured or board-specific amounts without looking at player wealth; the actual engine tax settlement uses it. Historical tax choice still requires choosing the basis before calculation. Restore now rejects auction contexts incompatible with their saved permission, first-circuit or auction settings.

Ordinary self-resignation, an outstanding Phase 1 acceptance requirement, is now available at a confirmed pre-roll boundary. It requires neither Advanced Game Controls nor insolvency, cannot eliminate another player, and cannot interrupt a pending transaction. It uses the established bank-elimination path: return cash, improvements, deeds, mortgages and held cards; observe independent bankruptcy auctions; resolve them before victory or the next turn. It does not invent a roll or completed move. Advanced elimination remains separately gated and audited. Canceling a queued advanced throw on resignation is audited. Native save format 3 adds a distinct resignation marker only when a bankruptcy context exists; v1 and v2 saves still load, including pending advanced-elimination auctions.

Regression cases cover all 32 jail-permission combinations, regional tax defaults and explicit zero overrides, ordinary resignation and restoration during its auctions, retained cards/inventory/cash reconciliation, solo continuation, first-circuit trade eligibility, tax escrow protection from mortgage advances, old saves and inconsistent auction-rule data. Presets, actual mid-game rule edits, initial deed distributions and short/timed/Speed Die options remain in their scheduled checkpoints. Cheating and luck behavior remain Phase 4; manual rent claims, loans and rent immunity remain deferred as specified. No card wording, Phase 1 document, artwork, packaging or archived history is modified.

## Checkpoint 3.4 implementation

Four setup-only settings independently select the equal starting-deed count, whether deeds must be purchased, the victory mode, and the active-time limit. Defaults remain zero deeds and last-survivor victory. Deeds are selected without replacement from all purchasable spaces, including utilities and railroads, with a separate deterministic seeded stream. Paid dealing charges each deed's purchase price; preflight requires enough cash for even the most expensive possible hand, so an unaffordable random deal cannot occur. Free deals do not transfer cash. Both use the normal ownership ledger and deliberately bypass the first-lap purchase requirement only at setup.

The short-game helper sets three free deeds per player, one jail-release attempt, three houses before a hotel, flat income tax and first-bankruptcy victory. The timed-game helper sets two paid deeds per player and a caller-specified positive time limit. These helpers are independent of the full preset editor in 3.6.

Alternative victory modes rank remaining active players by book net worth (cash plus deed and actual development costs, less mortgage principal); equal highest wealth is a shared win. First-bankruptcy mode also treats resignation or advanced elimination as a trigger. All settlement, including cascading debts and estate auctions, finishes before ranking. Timed mode may also end early with one survivor. Solo continuation is incompatible with either alternative victory mode.

The host advances the timer with elapsed active milliseconds; no wall clock is read by the deterministic engine. Initial turn-order selection and paused intervals are excluded. Expiry settles the in-progress action before ranking; the host must supply monotonic elapsed time and stop gameplay while paused. Native saves v4 store the rule settings, accumulated time, paused flag and result including shared winners; v1–v3 remain readable and default to the original victory mode. The catalog now contains 45 stable rule IDs. No artwork, UI or packaging is introduced.

## Checkpoint 3.5 implementation

The optional special die is disabled by default. Both the switch and its extra starting cash (default 1,000, nonnegative) are setup-only settings. Funding and paid-deed distribution account for the extra cash, including finite bank limits. Six-sided regular dice are required. Each active player becomes eligible after completing their first circuit; starting-order rolls and rolls to escape jail never use the special die. A player who pays or uses a pass before rolling may use it normally if eligible.

The independent die stream has equal chances of 1, 2, 3, bus, and two express faces. Numeric faces add to movement and movement-based utility rent; fresh utility rolls and special card utility multipliers use their own regular dice. Bus selects either regular face or their sum, with duplicate destinations removed. Matching triples select any board space, do not grant another roll, and take precedence over ordinary doubles counting. Otherwise regular doubles alone govern additional rolls and three consecutive doubles. All movements use board IDs and normal salary, reward, landing and transaction rules.

Express resolves the ordinary landing completely, including cards, debts and auctions, before scanning forward for an unowned deed. If none is ahead, it scans for an opposing deed on which rent is payable. Own, mortgaged and otherwise rent-ineligible deeds are skipped in that fallback. A jailed or eliminated mover receives no follow-up, and a scan never returns to the same square. The follow-up is part of the same completed roll; snake-eyes payments are not duplicated. Timed-game expiry waits for the full action to settle. UI can inspect the pending roll and legal choices. The independent die stream, rules and in-flight roll are stored in v5 saves; prior versions migrate with this option disabled. Rule catalog: 47 settings. The graphical menu, AI strategy and advanced third-die controls remain later-phase work.

## Checkpoint 3.6 implementation

The rule configuration API provides immutable-by-construction built-in templates (each request produces a fresh editable snapshot): Historical, Modern, Legacy-inspired, Popular House Rules, Short Game, Timed Game and Speed Die. Historical/Modern use the agreed US economic amounts; Legacy-inspired leaves taxes regional and enables both intervention switches. Popular rules enable tax jackpot, exact-GO bonus, first-circuit restriction, no rent in jail and a 500 snake-eyes award. Short/Timed/Speed use the previously implemented options; Timed defaults to one hour and accepts a positive override. Deck editions remain independently selectable and inherit the existing original-deck default. Advanced controls are off in all templates. The engine default `SetupRules{}` is unchanged.

A configuration has a user-selected name and all 47 rule fields. Copy a preset, edit its rule snapshot and give it a custom name; built-in templates are never modified. The separate version-one `.ptrules` binary format has independent magic, length, checksum and explicit field order, including custom deck definitions. It contains no live player data, random state, board or audit history. Atomic replacement shares the existing save-file staging behavior. Name, scalar fields, minimum funding and custom card structure are validated on write and read; the selected board, actual player count, target IDs and paid-deed capacity must pass the existing new-game preflight before use. UI configuration management and file picker are later presentation work; no dependency on the GUI or a platform-specific settings service.

A live edit previews a complete proposed configuration at a pre-roll boundary and is committed only if the recalculated value changes, resulting bank inventory and turn context match the confirmed preview. Setup-only differences and advanced-only changes without the locked opt-in are rejected. No preset can reset an in-progress game. Ordinary prospective and state-validated changes are available without advanced permission. Dice changes require a completed turn (not a doubles continuation), valid queued overrides and six-sided compatibility if Speed Die is enabled. Cash budget changes preserve player cash and escrow and recalculate only the reserve. Physical inventory is recalculated from actual houses/hotels; incompatible limits, developed incomplete groups or uneven owned groups are rejected rather than forcing sales. Funded jackpots cannot be disabled until collected; enabling starts at zero. Existing mortgages retain locked interest. Anti-stalemate counters reset only for changed switches, and disabling continuation with a sole survivor closes the game. No unresolved landing, debt, auction, trade, pending die choice or intervention can be interrupted. All edits stage on a copy; failure, cancellation or stale preview leaves the original session unchanged.

Every accepted changed field has a mandatory, embedded audit event (stable key, before/after, turn player, move and sequence); ordinary rule changes are distinguishable from advanced edits. Session save format v6 retains the v5 payload layout, adding the rule-change audit kind; v1–v5 load without alteration. Existing advanced commands remain gated as before. Full board replacement, AI/cheat execution and presentation settings are not part of this rule transaction.

## Checkpoint 3.7 implementation

Completed the [Phase 3 integration and verification review](phase-3-verification.md). The existing Phase 2 runs and stress fixtures remain intact; twenty-one additional seeded sessions exercise every preset, fourteen mixed configurations, real prospective edits, timed-game clock handling, Speed Die and exact restored continuation. Independent invariants check money, escrow, inventory, ownership and move ledgers. The direct-jail first-circuit defect with configurable larger dice is corrected and has a dedicated regression test. The native save/configuration versions and Phase 1 baseline remain unchanged. The suite now contains 242 CTest cases; Phase 3 is complete at the headless-engine level, not a packaged or graphical release.
