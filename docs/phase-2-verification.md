# Phase 2 completion — integration and verification

The native C++20 engine is complete for the Phase 2 baseline, as scoped by the [roadmap](development-roadmap.md), [functional specification](functional-specification.md) and [acceptance plan](phase-1-acceptance.md). Those Phase 1 documents remain unchanged. This is an engine milestone, not the completed game or a public release.

## Coverage review

| Phase 2 subsystem | Existing coverage and final integration |
|---|---|
| 2–6 seats and stable IDs, starting order, seeds, movement, jail | Setup/turn tests; seeded games with 2–6 seats, dice of 2, 6 and 20 sides; starting order and movement resume without consuming extra RNG |
| Property purchases, auctions, rent and taxes | Transaction tests; generated deed purchases, bids, ordinary and special rent, both utility modes and all four income-tax modes |
| Building inventories, construction, redistribution and mortgages | Development/debt/trade tests; all four independent complete-group/even-building combinations, physical finite/unlimited inventory, construction, proceeds and mortgage finance; independent balance checks throughout generated games |
| Trades, mandatory obligations and insolvency | Multi-asset/counteroffer, liquidation and inherited-mortgage tests; generated trades and bankruptcies; a new multi-party card debt case restores between consecutive insolvencies and checks one settlement per participant |
| Card effects, choices, held passes and deck RNG | Card tests and three built-in deck editions, cycle and reshuffle policies in generated games; original manually corrected wording not edited |
| Statistics, advanced access and stalemate | Statistics/advanced tests, including both 150/75 and 10,000 move rules, coincident checks, cancellation, no hidden unlock, audit persistence and one-shot throws; generated intervention decisions |
| Save/restore and checked money | Existing save tests for pending trade, debt, auctions, jail, cards, bankruptcy, interventions and file corruption; repeated generated save/restore and byte-identical continuation; new real-transaction overflow rollback and long solo finite-bank test |

The acceptance matrix spans later phases too. Not every numbered T-case is a Phase 2 obligation, and this review does not mark those later cases as passing.

## Reproducible headless run

The Catch2 integration test runs 32 fixed seeds (1000–1031), spanning eight combinations of rules, including default-like and low-income configurations that deliberately exercise bankruptcy. A test-only controller uses public engine commands, not a new AI system. It does not inject movement dice in the generated run. Each step checks cash, inventory, ownership periods and move counts; a second deterministic instance is periodically replaced by a validated deserialized snapshot. Both states are compared byte-for-byte at each checkpoint and at the end. The 1,800 iteration cap per game is a test watchdog, not an in-game victory condition.

Observed reference run:

| Metric | Count |
|---|---:|
| Games naturally completed | 28 |
| Games stopped by watchdog (not wins) | 4 |
| Completed moves | 10,960 |
| Test-controller iterations | 26,361 |
| Restore checkpoints | 2,067 |
| Purchases / accepted bids | 413 / 413 |
| Card draws / owned-deed resolutions / taxes | 1,517 / 6,108 / 473 |
| Builds / trades / mortgages | 584 / 334 / 554 |
| Bankruptcies / intervention decisions | 72 / 9 |

The new solo-continuation fixture completes 32,770 actual moves, crosses the signed 16-bit move boundary and signed 32-bit cash boundary ($3,277,001,500), checks finite currency conservation, and restores twice while preserving the original winner. Existing tests separately cover 10,000-move intervention scenarios. The integration cases also verify that a failed salary overflow leaves even RNG and serialized state unchanged, and that a pending advanced throw is cleared and audited on ordinary bankruptcy before another player's card debt is processed.

## Reproduction

Configure with warnings as errors, build and use CTest (for multi-config generators select the configuration with `--config` and `-C`).

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPROPERTY_GAME_WARNINGS_AS_ERRORS=ON
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure --no-tests=error

The complete suite contains 180 CTest cases, including four added integration scenarios. The GitHub workflow exercises Linux and Windows, Debug and Release. The portable version-one save fixture is tested on both platforms.

## Review decisions and remaining work

- Ordinary bankruptcy now cancels an eliminated player's outstanding queued advanced throw and retains the cancellation in the audit history. The native save layout is unchanged. Existing files are not invalidated by adding a stricter inactive-player override check.
- CLI startup accurately identifies a headless engine rather than claiming gameplay is unimplemented. The interactive front end remains future work.
- The test controller is intentionally simple and not production AI or a balance simulation. Watchdog stops do not establish a defect or a guaranteed termination time under ordinary rules. Full AI play and wider statistical testing follow Phase 4 and Phase 7.
- Phase 3 still covers presets, rule-edit policy, GO/snake-eyes bonuses, parking awards/escrow, starting deeds, Speed Die, short and timed victory variants, and other agreed rule options. The existing construction, bank and stalemate switches are retained; no rule setting is silently changed.
- AI strategy and luck/cheating execution, presentation, UK and file-based custom boards/decks/personality imports, optional legacy save investigation and release packaging are deferred to their roadmap milestones. Loans, negotiated immunity, manual rent claims and further victory variants remain later features.
- Native saves use an integrity checksum rather than authentication, and native engine validation is not a proof against every possible custom data, command sequence or future rule combination. No artwork or external original-game assets were added.
