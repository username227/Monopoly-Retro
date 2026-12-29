# Phase 3 completion — rules and customization

Checkpoint 3.7 closes the headless Phase 3 milestone. It verifies the rule model, the completed checkpoints in the [Phase 3 plan](phase-3-plan.md), and the applicable requirements of the [Phase 1 functional specification](functional-specification.md). The explicitly revised Phase 3 choices take precedence over the earlier Free Parking proposal: official no-payment behavior by default, independent fixed award and tax-only jackpot, and no automatic seed or refill.

## Coverage review

| Checkpoint | Verification |
|---|---|
| 3.1 — Rule model | Stable 47-field catalog, independent settings, typed differences, scalar and full setup validation; regression protection for original defaults. |
| 3.2 — Rewards | All four fixed/jackpot combinations, partial tax recovery, escrow conservation, bank shortfalls, exact-GO and snake-eyes qualification, card salary permissions, atomic overflow handling. |
| 3.3 — Economic and jail rules | Independent banking and inventory limits, construction, mortgages, tax/auction variants, all 32 jail permission combinations, first-circuit restrictions and ordinary resignation with estate settlement. |
| 3.4 — Starting deeds and victory | Equal seeded free/paid deals, funding validation, book-net-worth ranking, ties, first-bankruptcy settlement, active clock with pause, and expiry during unresolved debt, trades, bidding or interventions. |
| 3.5 — Speed Die | Extra setup cash, individual activation, numeric/bus/triple/express behavior, ordinary doubles and jail interaction, utility rent, choices, follow-up landing/auction and expiry during the full roll; isolated saved RNG. |
| 3.6 — Presets and editing | Seven independent presets; named configuration round trips; setup and advanced-access locks; safe prospective edits; state-dependent cash, escrow, inventory, mortgage and dice checks; stale-command rejection, atomicity and embedded audit records. |
| 3.7 — Combined behavior | Twenty-one additional seeded headless games, exact continuation after restores, independent cash/inventory/move/ownership checks, and direct-jail circuit regression. |

## Combined rule integration

The new `[integration][phase3]` cases augment the Phase 2 mixed-rule and long-running stress tests, which remain in the suite. For each of the seven presets (Historical, Modern, Legacy-inspired, Popular House Rules, Short Game, Timed Game and Speed Die), run three fixed-seed sessions:

- An unedited preset with two players, using a shortened positive limit for the test's timed preset.
- Two customized variants with four and six players. These combine finite banking, independent jackpot/fixed reward, GO/snake-eyes rewards, limited houses/hotels, construction without a complete group and without evenness, Speed Die, both intervention switches, reshuffling and alternative tax/rent settings. The original preset's starting-deed and victory settings remain intact.
- In the customized sessions, confirmed prospective live edits change independent rewards and jail-rent permission without unlocking advanced access. Attempted multi-field edits that would enable advanced access, and edits during an unresolved special-die choice, must be rejected without changing the serialized state. Each committed field must create an audit entry.

Every session starts from a serialized and restored rule configuration. The test-only controller plays through purchases, declining, auctions, cards, rent, taxes, building, mortgage financing, trades, jail, debt, interventions and special-die choices. The host clock advances in deterministic simulated increments; paused time is checked separately including a save/restore while paused.

After every controller iteration, independently reconcile player and bank cash plus escrow in finite mode, physical houses/hotels and available pieces, owner activity and active ownership ledger periods, and each player's moves against the global move count. Compare the game with a second independently stepped instance; periodically replace that instance by a fully validated restore and require identical save bytes, including RNG streams, decks, pending transactions, statistics and audit state. Also restore at pending special-die choices and express follow-ups. Assert that all three timed games end on their time limit and that mixed gameplay exercises speed choices, express movement, jackpot disbursement, purchases, trades, construction, draws, bids, taxes and real live edits. The 600-iteration per-session cap is a test watchdog, not an in-game victory rule; standard games need not finish within the cap.

## Defect corrected

With larger-than-standard dice, a player could wrap past GO directly onto Go To Jail. Although the engine correctly withheld salary, it incremented the completed-circuit counter. This incorrectly allowed acquisition under the first-circuit requirement before a qualifying lap. Direct jail now awards neither salary nor a qualifying circuit, in accordance with RULE-10; the earlier custom-position turn test expected a circuit despite the withheld salary and has been updated to assert the corrected behavior. The new test uses 20-sided dice and a finite bank; it checks the restriction across a native save and verifies that a later legitimate forward crossing unlocks acquisition. A normal game with six-sided dice is unaffected.

## Verification and reproduction

The complete suite contains 242 CTest cases (previously 240), including the two new integration cases. Configure with warnings as errors, build and run the suite:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DPROPERTY_GAME_WARNINGS_AS_ERRORS=ON
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure --no-tests=error

For a Debug build, use a separate build directory and `-DCMAKE_BUILD_TYPE=Debug`. For a multi-configuration generator, select the configuration with `--config` and `-C`. The existing CI matrix builds/tests Linux and Windows in both configurations. The new tests require no external assets or production AI.

## Boundaries

Phase 3 does not change the native save layout/version (v6), named rule configuration format (v1), existing manually corrected card wording, original Phase 1 documents or the archived branch. Previously saved circuit counters cannot be retrospectively distinguished between qualifying laps and the corrected rare case; loaded games retain their recorded values. The headless verification is deterministic and bounded, not a proof of game balance, all possible custom configurations or the integrity of externally edited saves.

The rule engine, statistics, configurable AI policy settings, and advanced access infrastructure are available for later work. Actual AI/luck/cheating strategies are Phase 4; graphical controls and artwork are later milestones. Custom board/deck file interfaces, further house-rule extensions (loans, negotiated rent immunity, manual claims, additional victory modes), and packaging remain as previously scheduled.
