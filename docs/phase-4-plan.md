# Phase 4 — Rule-based computer players

This phase implements the AI requirements in the [Phase 1 functional specification](functional-specification.md), after [Phase 3 verification](phase-3-verification.md). It does not build a new simulation or a GUI. AI and human commands use the same validated engine transactions. Difficulty will change decision thresholds and valuation, not rules or random outcomes.

| Checkpoint | Scope |
|---|---|
| 4.1 | Personality model, seed-isolated generation, decision routing and policy interface |
| 4.2 | Purchasing, auctions, risk and cash reserves |
| 4.3 | Building, mortgages, redemption and debt recovery |
| 4.4 | Bounded multi-asset trades and negotiation |
| 4.5 | Difficulty and Stupid strategy refinement |
| 4.6 | Configurable luck selection, independent of ordinary random draws |
| 4.7 | Optional cheating and observation, including human decision opportunities |
| 4.8 | Full autonomous play, mixed-controller integration, long games and performance |

## Checkpoint 4.1 — personality and decision foundation

- A computer seat has a resolved `AiPersonality` (display name, Easy/Normal/Hard difficulty, ordered group interests), and the existing `AdvancedPlayerSettings` is its single authoritative live policy. Seat display names and profile identities are separate. Profiles may be explicitly supplied as `AiProfile` snapshots for a predefined/custom seat; lists can be empty, but must not contain duplicate/unknown groups. Unknown nonblank predefined IDs from the existing API are preserved as named neutral fallback profiles, not interpreted as imported strategies. Built-in IDs are `easy`, `normal`, `hard` and `stupid`; Stupid is a trait, not a fourth difficulty.
- Random profiles use a seat-specific deterministic seed derived from game seed and seat ID, independent of movement, decks, interventions, starting distribution and Speed Die. Random Stupid probability is exactly 1/100 per generation; 1/5 shuffle the group order, otherwise use the agreed default order. Stupid has no interests and zero default observation/cheating. Other trial defaults: 1/15 Never Sell else uniform 0–100 willingness (zero implies Never Sell), 1/10 restrict incomplete-group redemption, 1/20 draw a luck magnitude 0–19 with equally likely signs for nonzero magnitudes, ordinary observation 80–99 and cheating 0–9. A random seat's difficulty can be selected at setup, default Normal. Named built-ins start with neutral policy; eventual difficulty-specific strategies are later checkpoints. Explicit custom profiles preserve their supplied settings except zero willingness normalizes Never Sell.
- The live policy is initialized at setup without enabling Advanced Game Controls. Probability/quota fields are data only; no luck, cheating, rent evasion or strategic behavior is executed in this checkpoint. Their enabling conditions and game-integrity checks are later work. At an existing authorized safe controller switch, resolve the selected profile, initialize its policy, and audit controller and all changed policy fields. Switching back to human clears the AI identity and resets policy settings to neutral to avoid carrying generated luck/cheating into human play. No-op switches preserve the existing profile and history. Assets, position and ordinary RNG are untouched.
- `decisions.hpp` identifies the actual acting seat for every existing phase, including auction bidders, trade recipients, off-turn debtors, and mortgage recipients. The finite baseline action enumeration uses existing engine queries/previews; debt mortgages are probed on isolated copies. It covers mandatory movement/landing choices, minimum bids, trade response, debt liquidation/funding or bankruptcy, speed destinations and intervention decisions. It does not enumerate the combinatorial set of optional trades or all possible bid amounts, nor does it execute commands. A read-only `AiPolicy` interface receives identity, current settings, decision context and offered actions, not hidden deck order or RNG. `choose_ai_action` refuses human seats and rejects unoffered choices. Rich valuation inputs, actual strategies, approved transaction dispatch, negotiation and autonomous play are subsequent checkpoints.
- Native session saves advance to v7, appending resolved identity to the prior v6 payload without changing its existing fields. Older versions retain their stored live policy and gain derived neutral metadata; old random seats never had generated traits and do not acquire them retroactively. A predefined legacy label resolves to its corresponding identity with the saved settings retained. Previous portable v1 checksum is still tested. Rule configuration files remain v1: personalities belong to player setup/session, not global rule presets. No dependency on an external profile file at restore; file import is scheduled for Phase 6.

Verification includes 10,000 fixed seeds for trial distribution and exact reproducibility, profile validation and custom interests, setup and lock behavior, ordinary RNG/deck isolation, versioned migration and erroneous preference rejection, actual actor routing and policy result validation. The Phase 2/3 integration cases remain intact. Complete production AI and balance/performance testing are not yet implemented.

Local verification: all 250 CTest cases passed in Debug (17.77 s) and Release (2.19 s), with warnings treated as errors.

## Checkpoint 4.2 — purchasing, auctions, risk and cash reserves

The acquisition policy uses only public deed, ownership, development, location, cash and rule information plus the engine's legal acquisition preview. It neither inspects the next random outcome nor changes the rules, luck, or ordinary random streams. The same policy handles a direct purchase and the actual acting bidder in a property auction; humans are never dispatched automatically. `step_ai_acquisition` performs one synchronous decision through the existing confirmed purchase/bid, decline or pass commands. Other phases remain unautomated.

The following trial weights are percentages, not probabilities or rule settings; calibration is deferred to the difficulty and full-game checkpoints.

| Parameter | Easy | Normal | Hard |
|---|---:|---:|---:|
| Preferred deed base (% list price) | 105 | 100 | 100 |
| Omitted group base (% list price) | 85 | 75 | 70 |
| Per owned deed in group (up to three, % list) | 5 | 10 | 15 |
| Complete own group (% list) | 25 | 50 | 70 |
| Block opponent completion (% list) | 10 | 20 | 35 |
| Salary and fixed expense reserve factor | 25 | 50 | 75 |
| Peak opposing rent reserve factor | 25 | 50 | 75 |
| Next-roll expected rent reserve factor | 50 | 100 | 150 |
| Standalone rent valuation factor | 100 | 200 | 300 |

- A listed preference adds 20 percentage points for first choice, decreasing by two per rank (minimum two). Omitted groups can still be valuable bargains or defensive acquisitions, not absolute prohibitions. The Stupid trait has no preference premium or omission discount in this checkpoint; its distinctive strategy is refined in 4.5. Ownership counts include mortgaged titles, railroads and utilities. Standalone rent uplift is capped at 20% of price.
- Reserve the maximum of the weighted GO salary, the largest fixed expense (luxury tax, jail fine, and flat income tax when available), maximum public opposing rent and weighted expected next-roll opposing rent. For percentage-only income tax the reserve is a proxy rather than a wealth-based tax prediction. A read-only ordinary rent quote uses the actual engine rent rules, including mortgages, jail, grouped holdings and development. Peak utility rent accounts for eligible numeric Speed Die bonuses under the movement-dice setting. The expected rent uses exact regular-dice sum weights from the public current square, rounded down, with the mean fresh roll for fresh utility rent. This is not a multi-turn simulation: card movement, jail timing, Speed Die destination/follow-up choices and potential future improvements are not predicted.
- Maximum acquisition price is the smaller of nonnegative strategic value less net forced development loss and cash above the reserve. Lost improvement cost counts only removed units (serial identity distinguishes redistribution), less any actual refund. The engine preview must be legal and its resulting cash must preserve the reserve; a free deed may be accepted without worsening an existing shortfall. The policy does not borrow, mortgage other property, or rely on speculative refunds to raise an acquisition budget. Valuation arithmetic saturates on extreme custom values; engine transactions retain their checked accounting.
- Both purchase and auction use the same valuation and reserve model; a bid is the currently offered legal minimum only, otherwise pass. No automatic jump bids or speculative bidding are introduced. Engine settlement and confirmation remain unchanged. Existing AI policy implementations can use the original decision interface; the richer acquisition opportunity is optional. No save-format changes or card edits are needed.
- Regression tests exercise priorities, strategic ownership, low cash, varying difficulty, auction actor routing, bank conservation, redistribution loss, developed/mortgaged/jailed rent, utility modes, extreme values, human handoff and deterministic save continuation. Full game integration and strategy balancing remain later checkpoints.

Local verification: all 263 CTest cases passed in Debug (16.11 s) and Release (2.12 s), with warnings treated as errors. The 13 acquisition cases contain 523 assertions.
