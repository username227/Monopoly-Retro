# Functional specification — Phase 1 draft

## Scope
Standalone C++20 property trading game, Linux/Windows, original US names, minimalist DOS-inspired independently designed graphics. R1.4 is the minimum functional reference. Requirements below are proposed acceptance criteria, not completed tests.

## Core requirements
- GAME-01–04: up to six players, human/random AI/predefined AI, mixed or all-AI sessions, dice-based playing order.
- GAME-05–15: movement, doubles, buying, auctions, rent, building, mortgages, trading, AI negotiation, debt liquidation, bankruptcy, cards and jail.
- GAME-16–20: random equal property distribution quick start, toggle human/AI midgame, change rules midgame, save/load and statistics.
- AI-01–08: name, property order, cheat, observant, sell, luck, stupid, unmortgage. Preserve strategic exchanges, cash adjustments, initiator-dependent valuations, set protection, debt negotiation. Random AI generates personality parameters procedurally rather than loading bob.ai; prior analysis identified a candidate 1% stupid-mode probability (file offset 0x40C91). Bob is a predefined stupid personality, not the random AI template. Verify missing-field defaults and other random distributions.
- UI-01–18: AI delay, pause between AI turns, pause on doubles, pause on trades, cash animation, movement speed, dice animation, dice sides, conversation speed, bankruptcy pause, background color, ownership coloring, property list, mortgage/building indicators, liquidatable assets, jackpot display, persistent settings, USA/UK/custom boards. Black background, high contrast, simple color strips, full names, monospaced text, perimeter board, central activity and dice, visible balances, scalable widescreen, keyboard/mouse, optional animations, no mandatory delays. Sound toggle and fast mode from version.txt.

## Rules matrix
| ID | Rule | Historical/modern official | R1.4 / proposed options |
|---|---|---|---|
| RULE-01 | Starting cash | 1500 | configurable |
| RULE-02 | GO salary | 200 | configurable |
| RULE-03 | Income tax | historical 200 or 10% before calculation; modern flat 200 | both, automatic minimum, custom; original behavior verify |
| RULE-04 | Luxury tax | historical 75, modern 100 | configurable |
| RULE-05–06 | Free Parking | no reward | accumulated bills, replenishment default 50, fixed jackpot, off |
| RULE-07 | Auctions | required | toggle; historical arbitrary opening bid, modern 10 opening/1 increment |
| RULE-08–09 | Buildings | 32 houses/12 hotels | configurable, zero unlimited |
| RULE-10 | Initial circuit | not required | toggle |
| RULE-11–12 | Jail transactions | allowed | original combined toggle plus separate rent/trade/build/auction/mortgage controls |
| RULE-13 | Group rent | bonus on unmortgaged members even if others mortgaged | toggle; verify original railroad/utility handling |
| RULE-14–15 | Mortgage | historical immediate interest or release; 2025 transfer permits deferral | selectable transfer modes and interest rate |
| RULE-16 | Bank bankruptcy | auction assets | toggle |
| RULE-17 | Bank | unlimited | unlimited default; optional finite bank semantics TBD |
| RULE-18 | Victory | last solvent player | alternate endings and optional stalemate mechanisms |
| RULE-19 | Cheating | disallowed | toggle, human attempt limit, AI observation and detection |
| RULE-20 | Dice | 2d6 | configurable sides |

## Prominent variants
2014 Hasbro fan-selected five: jackpot, exact GO double salary, no rent in jail, first circuit restriction, snake-eyes bonus (500 default). Three already covered by R1.4. Additional candidates: no auctions, jackpot floor, player loans, negotiated rent immunity, building without full set, independent jail restrictions. Last three are proposed, not approved; building without set was a finalist, not a winner. No claim these originated after 1998.

## Accelerated modes
FAST-01 Adam quick distribution; FAST-02 official historical short game (three free deeds, three houses before hotel, one-turn jail, flat tax, first bankruptcy); FAST-03 timed net-worth game (historical variant starts with two paid deeds); FAST-04 Speed Die (2500 start, activate after first GO salary, numeric bonus, bus choice, advance to unowned or rent-bearing property, triples destination choice, jail and utility exceptions); FAST-05 first bankruptcy; FAST-06 all properties acquired; FAST-07 wealth target (proposed). Presets Classic, Modern, R1.4, Popular House Rules, Speed Die, Short Game, Custom; editable and persistent.

## Developer and original special modes
DEV-01–10: cheat menu, password-protected editing, player inspection, manual stalemate, first automatic stalemate, second automatic stalemate, statistics, resignation, numbered save slots, play-by-mail. Executable strings and archived research provide evidence of these features, not exact semantics. First stalemate documented at 150 moves then every 75, no qualifying set (brown alone excluded), remove one random property per player and 90% cash, cancellable warning. Second has a 10,000-move threshold (previously established and confirmed by the project owner) with a candidate cash reset to GO salary and clearing of houses/hotels; remaining conditions, recurrence, mortgage effects and solo-play applicability unresolved. Preserve original thresholds as defaults and expose independent configuration. First warning defaults to 10 seconds. Both independently switchable, disabled in official presets. Human rent avoidance limited by configuration; AI detection and human detection window; signed luck and random personalities.

## Data compatibility
DATA-01–07: MONOPOLY.CFG, PROPERTY.CFG, CHANCE.CFG, CHEST.CFG, *.AI, *.USA, *.UK. Property record 12 fields: group, index, full name, two short labels, price, six rents. Single-quoted labels with doubled apostrophes. Card record five fields: two text fields, action, two numeric operands. Support Move, Collect, Pay, Jail, Birthday, PickChance, Houses/House, GetPercent, Percent, Station, Utility, Payall; verify exact spellings and semantics. Support midgame property file changes with validation, versioned native saves, legacy saves investigation only. Original card text need not be bundled; preserve action semantics. Correct UK Whitechapel one-house rent 20 and Piccadilly base rent 24 (supplied file retains old values).

## Acceptance tests (not executed)
TEST-01 third consecutive doubles sends directly to jail; TEST-02 third failed jail roll pays fine and moves same roll; TEST-03 doubles release no extra roll; TEST-04 pre-roll payment normal turn; TEST-05 mortgaged property no rent; TEST-06 group bonus on unmortgaged members; TEST-07 even build/sell; TEST-08 scarce building auction; TEST-09 bankruptcy and mortgage transfer; TEST-10 direct jail no GO salary; TEST-11 historical tax choice before calculation; TEST-12 card railroad/utility special rent; TEST-13 retain/transfer/return jail cards; TEST-14 hotel upgrade returns houses; TEST-15 unlimited bank. Additional tests required for every requirement, configuration combinations, AI behavior, save roundtrip, overflow, custom boards, all developer modes. Official historical vs modern rent claim deadline and transaction timing need explicit verification. 

## Sources
- User supplied monopoly.zip: monopoly.txt, version.txt, configuration files and executable strings; screenshot 2026-12-23; revised-development-roadmap.md.
- https://www.hasbro.com/common/instruct/Monopoly_%281999%29.pdf
- https://www.hasbro.com/common/instruct/00009.pdf
- https://instructions.hasbro.com/en-us/instruction/monopoly-board-game-for-ages-8-for-2-6-players-includes-8-tokens-tokens-may-vary
- https://device.report/m/91e4e4548cda68d1d58b4f813605c3821dc75a5e3e679502d4fded6039fb5ca5 (2025 rulebook mirror)
- https://investor.hasbro.com/news-releases/news-release-details/hasbro-unveils-worlds-favorite-house-rules-be-included-future
- https://newsroom.hasbro.com/news-releases/news-release-details/facebook-fans-determine-worlds-favorite-house-rules-be-included
- https://www.ubisoft.com/en-us/help/new-monopoly/gameplay/article/game-modes-in-monopoly/000109736
- https://instructions.hasbro.com/en-us/instruction/monopoly-free-parking-jackpot
- https://en.wikipedia.org/wiki/Monopoly_(game) (secondary evidence for common variants)

## Carried-forward reverse-engineering evidence
Prior Phase 2 report for archived commit `d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f` identified the following. Reconciled against the archived GitHub documentation at the pinned commit below. Static evidence is not a DOS runtime test.

| Evidence ID | Finding | Native implementation implication |
|---|---|---|
| RE-01 | Six player records, 525 bytes each | Support six players; do not impose legacy memory layout on native engine. |
| RE-02 | Forty board records, 134 bytes each | Preserve standard board ordering; native model may be extensible. |
| RE-03 | Two deck arrays, 30 records of 167 bytes each | Distinguish legacy capacity from actual active deck size. |
| RE-04 | Auxiliary table, eight records of four bytes | Preserve as legacy format research; semantics unresolved. |
| RE-05 | Fixed save record size 18,615 bytes | Use as legacy import validation evidence, not native save size. |
| RE-06 | 345 function addresses reconciled | Reuse archived function index instead of rediscovering it. |
| RE-07 | Random AI generation and candidate 1% stupid-mode probability | Add deterministic seeded generation test and statistical distribution test. |
| RE-08 | Second stalemate threshold 10,000 moves | Test threshold boundary and independent enable/disable controls. |

Executable identity: DOS MZ/Borland, 278,848 bytes, 8,978 relocations. Prior string anchors (file offsets, not function entry points): developer settings 0xD418, manual stalemate 0x11325, cheat menu 0x113BA, second stalemate 0x1B798, first stalemate 0x1BCDE, mortgage 0x231EF, acquisition 0x24EE7, auction 0x27C8B, rules 0x2ACA6, saves 0x30446, AI unmortgage 0x33078.

## Additional acceptance criteria
- TEST-16: first stalemate check at 150 moves and every 75 thereafter; brown alone does not qualify; warning can be cancelled; qualifying set prevents intervention.
- TEST-17: second mechanism uses 10,000-move threshold; verify boundary and cash reset against recovered logic before finalizing trigger semantics.
- TEST-18: each stalemate mechanism can be disabled independently; both disabled in official presets.
- TEST-19: random AI uses procedural generation, not Bob's predefined file; verify 1% stupid-mode branch with controlled RNG.
- TEST-20: native save roundtrip preserves all six player slots, board state, deck state and configuration; legacy import size check if importer is implemented.

## Archived research reconciliation (2026-12-23)

Pinned source: [archive commit d7e5dcd](https://github.com/username227/Monopoly-DOS-RE/tree/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f). The revised roadmap supersedes the old roadmap's exact-interface and original-bug compatibility goals. No native engine implementation is included in this checkpoint.

### Evidence and implementation requirements

| ID | Reconciled finding | Requirement / acceptance criterion |
|---|---|---|
| RE-09 | 345 detected functions, 99 at segment 4976 and 246 elsewhere; 126 non-runtime functions have at least one of three stride hints; 58 warning lines in 17 functions | Reuse the index and prioritize relevant game functions; do not equate automatic detection with exhaustive coverage. |
| RE-10 | All 99 originally detected runtime entries have static behavioral contracts (16+20+63); extra entries exist | Use native standard facilities; retain only relevant compatibility behavior. No need to repeat generic DOS runtime research. |
| RE-11 | RNG: 32-bit state advances by multiplication by 0x08088405 plus 1 modulo 2^32; bounded result is high 32 bits of state times bound; zero bound still advances | Optional legacy deterministic RNG reference; test fixed seeds and zero bound. DOS sequence not dynamically verified. Native RNG must be reproducible and save its state. |
| RE-12 | Host reference tests passed 70,000 bounded RNG comparisons and short-string/Real48 cases; no sanitizer report | Reuse mathematical reference tests; do not label them original-game runtime tests. |
| RE-13 | Player cash signed 32-bit, initialized from signed word; move counter appears 32-bit | Checked wide native money/counter types; test beyond original limits. |
| RE-14 | Original save has 53-byte header, 3150-byte player block, 5360-byte board block, two 5010-byte card blocks, 32-byte auxiliary block | Legacy import investigation: validate boundaries and reject truncated records; native saves versioned independently. |
| RE-15 | Ten typed records initialized/read; nominal container size 186150 bytes predicted, not observed | Capture actual DOS save before claiming file compatibility. |
| RE-16 | Index-zero player storage exists but is excluded from six saved slots; deck capacity 30 each distinct from active count | Do not treat slot zero as an active player; track active deck size separately. |
| RE-17 | Pascal board name capacity 30, two auxiliary labels capacity 6; player name capacity 80 | Legacy parser respects length prefixes; native UI avoids arbitrary truncation. |
| RE-18 | Legacy files use CRLF; UK config has a non-ASCII byte | Import original bytes without destructive normalization; test CRLF and encoding handling. |
| RE-19 | Candidate jail branch at file 0x130DB compares jail word with 5; original reported premature forced payment | Correct third-attempt rule; no need to patch original binary for native game. |
| RE-20 | Candidate second stalemate check 0xA172, cash reset 0x1BC1F | Keep 10000 threshold as established project requirement; verify cash qualification, clearing improvements, mortgages, recurrence and solo behavior before declaring original equivalence. |
| RE-21 | Random AI Stupid candidate 0x40C91; Luck candidate 0x40D4F with Random(20), quota and sign | Preserve procedural personalities; verify distributions, luck effects and independence from cheating. |
| RE-22 | Hidden menu reported password and comparison sites documented in archived roadmap | Preserve developer access and feature inventory; exact access mechanism and semantics pending. |
| RE-23 | Reported solo bankruptcy after winning with 5000 Free Parking and unlimited buildings | Regression scenario: continued solo play, high balances, both stalemate toggles, repeated obligations; original cause unconfirmed. |

### Developer controls carried forward

The archived roadmap lists Money, Out, Location, AutoPlay, Next Throw, Never Sell / Sell, Chance / Luck Quota, Observant / Cheat, Cheats Left, Stupid, Unmortgage, Show User Stat, Keep Going, and Write Log File. Treat each as a separate functional requirement; exact original semantics are not yet verified. Native developer controls must support deterministic dice and state editing, validation, logging, and continued solo play when selected. Test each control independently and verify that ordinary gameplay is unaffected when developer mode is inactive. The old password is a reported lead, not a verified access requirement.

### Legacy save framing

| Block | Start (hex) | End exclusive (hex) |
|---|---|---|
| Header | 0000 | 0035 |
| Players | 0035 | 0c83 |
| Board | 0c83 | 2173 |
| Deck 1 | 2173 | 3505 |
| Deck 2 | 3505 | 4897 |
| Auxiliary | 4897 | 48b7 |

The archived whole-object copies establish these boundaries statically. Individual field meanings and actual disk files remain unverified. Native saves are not constrained by these offsets. Real48 encoding, rounding, Pascal text parsing and DOS file behavior are relevant only if a compatibility feature requires them; exact emulation is not a prerequisite for the new engine.

### Source traceability

All links below refer to the immutable archive commit, not main.

- [docs/known-issues.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/known-issues.md)
- [docs/executable-analysis.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/executable-analysis.md)
- [docs/research-log.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/research-log.md)
- [docs/analysis-reproduction.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/analysis-reproduction.md)
- [docs/development-roadmap.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/development-roadmap.md)
- [docs/02-data-structures-status.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/02-data-structures-status.md)
- [docs/02-data-structure-evidence.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/02-data-structure-evidence.md)
- [docs/01-pascal-runtime-status.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/01-pascal-runtime-status.md)
- [docs/runtime-recovered-logic.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/runtime-recovered-logic.md)
- [docs/runtime-recovered-logic-02.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/runtime-recovered-logic-02.md)
- [docs/runtime-recovered-logic-03.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/docs/runtime-recovered-logic-03.md)
- [research/README.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/research/README.md)
- [research/phase2-function-index.tsv](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/research/phase2-function-index.tsv)
- [README.md](https://github.com/username227/Monopoly-DOS-RE/blob/d7e5dcd315b1d7d29ba2b908b35d1d08dd2bf01f/README.md)

## Remaining Phase 1 gaps

- Verify only unresolved original gameplay semantics: second stalemate qualifying conditions and full effects, developer controls, AI defaults and decisions, luck/cheating, play-by-mail, statistics and saved field semantics. Do not repeat the established storage geometry or generic runtime inventory.
- Verify original tax and card action semantics and historical/modern rule differences against the referenced editions; preserve source distinctions.
- Finalize approval of proposed house rules and accelerated modes, including loans, rent immunity, building without complete sets and wealth-target endings.
- Complete individual requirement-to-test mapping, including all UI and developer controls, custom configuration, overflow and deterministic replay.
- Legacy DOS save import remains an investigation objective, not a release guarantee. Original runtime tests have not been performed in this checkpoint.

Phase 1 remains in progress. This is the consolidated specification checkpoint, not a claim of exhaustive original-game recovery or completed acceptance tests. No implementation begun.


## Phase 1 checkpoint 2 — new static findings

See [functional-research-02.md](functional-research-02.md). This supersedes earlier uncertainty about the second stalemate trigger: every 10000 active moves, all surviving players must have cash at least 50 times GO salary (legacy word arithmetic); the counter resets regardless of outcome. Ten-second cancellation, cash reset and improvement inventory restoration are statically corroborated. No minimum survivor count in trigger. Native implementation should avoid legacy overflow. Ownership/mortgage helper effects and actual solo execution remain unverified. New AI initialization branches and regional card/tax semantics are documented with offsets and proposed acceptance tests. Phase 1 remains in progress.


## Phase 1 checkpoint 3 — persistence, statistics and logging

See [functional-research-03.md](functional-research-03.md) for PBM-01–02, STAT-01–04 and DEV-11. PBM startup and next-human handoff are statically established; distinct 23,255-byte record, 20 additional 232-byte entries, only 16 copied cards per deck and a truncated move counter. Legacy compatibility remains untested. Landing counters, descending ranking, property detail metrics, optional log and complete developer menu labels are documented. Native PBM full-state handoff and wide counters are proposed enhancements; network multiplayer is not established. No runtime tests or implementation yet.


## Phase 1 checkpoint 4 — AI parser and scope decision

Owner decision: play-by-mail is excluded from native requirements, implementation and acceptance tests. Historical checkpoint 3 is retained; PBM-01/02 and DEV-10 are retired, including legacy PBM import. Ordinary saves remain in scope. This supersedes all earlier PBM proposals.

AI parser static evidence (original executable SHA-256 e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316; objdump i8086, file offsets): 398b0–398d9 clears ten preference words; 398db–398fd clears Never Sell, inverse Unmortgage and Stupid flags. 39902–39946 initializes Sell=Random(101), Observant=80+Random(20), Cheat=Random(10); 39966–39970 clears luck quota. 39b06–39b27 maps STUPID to DS:[player*525+3e7e]; 39b31–39b59 maps UNMORTGAGE to inverse boolean at 3e7f. 39b63–39bcd maps signed LUCK to sign byte 3d1f and magnitude word 3d20. 39bd7–39bf8 maps SELL to 3d22; 39c02–39c27 OBSERVANT to 3e78; 39c32–39c57 CHEAT to 3e7a. 39c90–39cd4 sets omitted Observant/Cheat to zero if Stupid is enabled, but preserves explicitly supplied values. 40ded–40e18 derives Never Sell from Sell=0. Thus Bob's omitted Observant/Cheat default to zero, not normal random values; omitted Unmortgage defaults to enabled. Random generation's 10% inverse flag means restrict incomplete-group redemption. These findings resolve the corresponding candidate mappings in checkpoint 2. Native tests: omitted fields with deterministic RNG, stupid omitted vs explicit percentages, inverse Unmortgage mapping, zero Sell and explicit positive Sell, signed Luck, empty/partial preferences. Tests not executed. Exact decision algorithms remain pending; no native code added.


## Phase 1 checkpoint 5 — rent evasion probability

Reopened original monopoly.zip documentation (monopoly.txt lines 498–575) and verified executable SHA-256 e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316. Static objdump i8086: 175a4–175ea initializes local attempt flag false, requires AI byte DS:[player*525+3d16] and global DS:5ebf, calls Random(100) at 175c8, compares signed Cheat word 3e7a strictly greater than draw, sets attempt flag. 18164–181c5 resolves property owner through current location 3cc5 and board owner 27b4, requires AI owner, calls Random(100) at 1818b and compares owner Observant word 3e78 strictly greater than draw. Failure branches to 18470; success to 181c5. This corroborates documented two-stage evasion/detection; full intervening control flow and payment consequences still need tracing. Documentation specifies human owner Space within five seconds, human tenant Escape and configured attempt quota. Independent-draw theoretical success = Cheat/100 * (1-Observant/100); not measured runtime frequency. Tests: global disabled, 0/100 boundaries, draws equal threshold fail, owner rather than tenant observation, successful detection collects rent once, undetected attempt, human response timing and quota (latter paths pending). Explicit clarification: random AI Stupid probability 1% (Random(100)==0, checkpoint 2); imported AI Stupid defaults false unless enabled (checkpoint 4). No change to either finding. No runtime tests or native code.


## Phase 1 checkpoint 6 — economic strategy

See [functional-research-04.md](functional-research-04.md) for negotiation response probability, stochastic low-cash threshold, Never Sell/Stupid response branches and mortgage candidate paths. Exact response mapping and valuation formulas remain pending. Sell check uses Random(101), not Random(100); passing this stage is not sale acceptance. No runtime tests or implementation.


## Phase 1 checkpoint 7 — luck-based dice selection

Original archive reopened; monopoly.exe SHA-256 e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316 verified locally. monopoly.txt lines 530–543 and 618–619 describe favorable destinations and signed luck. Static objdump i8086 file offsets: 159f6–15a05 checks player byte 3d1a (meaning pending), bypasses selection if nonzero. 15a08–15a2c calls Random(101), selects luck path when magnitude word 3d20 strictly exceeds draw (ordinary probability magnitude/101, including 100/101 at magnitude 100). 15a2e–15a5b has an additional conditional path involving argument bp+6, DS:5d65 and player-name comparison; not yet decoded. 15abb–15ac9 calls destination scoring helper 150be with player and array and argument 50. 15acc–15ae8 caps DS:5ea0 at ten and doubles it for candidate upper bound. 15af8–15b28 when DS:5d56==2 scans totals 3 through upper bound minus one; otherwise 2 through upper bound. Exact state meaning and dice constraints pending. 15b28–15b83 finds max/min scores (initial -2/+2); 15b83–15bfc collects all totals tied at each extreme. 15bfc–15c37 sign byte 3d1f nonzero chooses randomly among max-score totals, zero among min-score totals. 15c37–15c4e passes chosen total and output references to helper 1563c. Native acceptance: zero luck ordinary path, strict threshold boundary, positive and negative selection, random tie choice, legal dice totals, special roll restrictions, human and AI luck, configurable dice sides. Full scoring helper, additional override and dice decomposition not yet traced. Do not silently copy legacy cap or probability off-by-one into native rules without decision. No runtime tests or native implementation.


## Phase 1 checkpoint 8 — selected-total dice decomposition

Previously identified static evidence at file offsets 1563c–159df: two deterministic tables indexed by totals 2–20. Boolean argument bp+8 selects table A when nonzero, B otherwise. Ordered pairs in total order 2–20:

- A: (1,1),(2,1),(3,1),(2,3),(4,2),(4,3),(3,5),(5,4),(6,4),(6,5),(6,6),(7,6),(7,7),(7,8),(8,8),(8,9),(9,9),(9,10),(10,10).
- B: (1,1),(2,1),(3,1),(2,3),(4,2),(4,3),(3,5),(5,4),(6,4),(6,5),(5,7),(7,6),(8,6),(7,8),(7,9),(8,9),(8,10),(9,10),(10,10).

Table B avoids doubles except totals 2 and 20. Caller 15c37–15c4e passes local byte bp-4ff; 15c51–15c7c accesses pending-roll candidate fields 3d1a/3d1b/3d1d. Checkpoint 7 restricted candidate range 3..2*sides-1 may prevent illegal endpoint faces; linkage not yet established. User reports never seeing total above 12 with ordinary dice. No confirmed dice bug. Native requirement: legal faces and selected total, honor doubles restrictions where feasible, pending roll consumed once. No runtime tests.


## Native dice design direction

Owner confirms functional fidelity does not require identical legacy algorithms; retain configurable dice with fewer and more than six sides. Six remains standard. Proposed native approach: enumerate legal ordered pairs for configured sides and selected total, filter according to doubles restrictions where feasible, select among remaining pairs using seeded RNG. Preserve luck destination selection and developer next throw. Do not reproduce hardcoded decomposition tables or assume a confirmed legacy bug. Exact supported side range, probability rounding and fallback when no legal pair meets restrictions remain design decisions. Legacy table caller linkage remains unverified; no runtime tests or native implementation.


## Approved native AI direction

Owner approves lightweight rule-based AI, not a sophisticated modern AI engine. Shared decision code with Easy, Normal and Hard difficulty through thresholds and strategic weights. Preserve original property preferences, Sell, Never Sell, Observant, Cheat, signed Luck, Unmortgage and Stupid. Preserve independent 1% random Stupid occurrence and explicit selection. No machine learning, future-turn simulation or hidden difficulty-dependent dice/financial advantages. Normal broadly approximates original opponents. Exact weights remain implementation/tuning decisions. Functional behavior, not exact original formula recovery, is the research target.

### Economic behavior requirements derived from checkpoints 2, 4 and 6

Use existing documented evidence rather than claiming new disassembly: distinguish outright sale from exchange; value completing a group and fourth railroad; protect sole valuable complete group; consider reciprocal group completion and opponent benefit; account for initiator and cash shortage; respect omitted group preferences and personality willingness; support financing construction by mortgaging and incomplete-group redemption restriction. Proposed implementation: legal-action filter followed by simple integer scores for group completion, rent potential, acquisition/development cost, cash reserve and opponent benefit; personality modifies weights, difficulty modifies thresholds, Stupid can bypass strategic reluctance but never legal-action checks. No fixed original dollar premiums assumed. Test each behavior with controlled board states, deterministic seeds, equal-score ties, insufficient cash, and all difficulty levels; compare relative decisions rather than requiring exact original prices. Exact construction priorities, debt liquidation order, luck scoring, cheating consequences and developer/statistics behavior remain research targets. No new executable analysis or native implementation in this checkpoint.


## Phase 1 checkpoint 9 — construction, debt and cheating requirements

Reopened supplied monopoly.zip, monopoly.txt lines 212–303, 456–463, 545–575, and version.txt R1.3/R1.4. Original documented behavior: raise purchase funds by mortgage/sale; configurable auction if purchase declined/unaffordable; full groups and even construction; no mortgage while group improved; debt can be resolved by mortgage, selling improvements or dealing; AI probably attempts deals before bankruptcy; mortgaged assets transfer to creditor, bank bankruptcy returns properties for configurable auction or ordinary purchase. R1.3 added AI mortgaging to finance houses; R1.4 improved AI with no valuable holdings. Exact legacy construction/liquidation priority not documented and not recovered here.

Proposed simple native policy: legal actions first; prioritize construction by incremental rent benefit relative to cost and personality preferences, subject to reserve threshold and available supply; consider mortgaging lower-priority unimproved holdings to fund beneficial construction; during debt resolution evaluate legal mortgage and improvement sale candidates by least strategic loss, and attempt bounded trade negotiations before bankruptcy where feasible. No fixed order claimed for DOS; avoid infinite negotiation and ensure settlement once. Difficulty modifies weights, not legality. Acceptance: even building/selling, scarce inventory, mortgage restrictions, funding construction, purchase funding, cash reserve, debt paid exactly once, trade rescue, no legal rescue bankruptcy, player/bank creditor distinction, configurable auction, deterministic tie and bounded termination. Exact weights and trade attempt limit pending implementation.

Cheating consequences: monopoly.txt 564–571 explicitly says human owner Space within five seconds causes offending AI to pay up; human tenant Escape attempts evasion subject to configured count. No additional monetary penalty specified in manual; do not invent one or assert absence in executable. Proposed native behavior: detected evasion restores normal rent obligation, undetected evasion skips rent, consume human quota on attempt, no double charge; exact legacy quota decrement and other penalties remain unverified. Tests: detected/undetected, timeout, quota exhaustion, global disabled, AI owner observation, insufficient cash after detection. No runtime tests or new disassembly in this checkpoint.


## Phase 1 checkpoint 10 — destination scoring

Original monopoly.exe verified SHA-256 e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316; local objdump i8086 150be–1538b inspected. Manual lines 530–543, 618–619 confirms signed luck and favorable property/card outcomes for humans and AI. 150cc–1512e enumerates totals 2..2*min(sides,10), wraps destination at 40. 15139–1514f board type byte 27a3==1 scores -3 (tax candidate; type mapping not independently confirmed here). Types 2/3 call helper 14e83. 151b0–151f5 indices 0 and 10 score 0, index 30 scores -1. 151f8–1529a index 20 scores 0 when DS:5d1e disabled, otherwise DS:5d18 signed value 0..100 scores 1, 101..300 scores 2, 301..500 scores 3, 501..1000 scores 4, otherwise 5 (consistent with Free Parking jackpot). 1529d–152bd own property scores 0; 152c0–15360 opponent-owned property scores -1,-3,-5,-7,-9,-10 for improvement count 0..5; no mortgage or actual rent check in this branch. 15362–1537a unowned property calls far 13a5:998e and adds one to result. Card and unowned helper details pending. Native proposal: lightweight score based on actual rent, mortgage status, tax, jackpot, acquisition desirability, jail and card outcomes; positive/negative luck choose max/min legal destination, ties seeded random; no exact legacy weights required. Tests for owned/mortgaged property, rent differences, jackpot boundaries, signed luck, configurable dice and legal doubles. No runtime tests or native implementation. Developer handlers remain pending.


## Phase 1 checkpoint 11 — developer controls functional contract

Consolidation of checkpoint 3 menu evidence, checkpoint 4 personality fields and checkpoint 8 pending-roll candidates; no new disassembly claimed. Original menu labels A Player, B Money, C Out, D Location, E AutoPlay, F Next Throw, G Never Sell, H Sell, I Chance, J Luck Quota, K Observant, L Cheat, M Cheats Left, N Colour, O Stupid, P Unmortgage, X Show User Stat, Y Keep Going, Z Write Log File. Original exact handlers and ranges not fully recovered. Proposed native contract:

| Control | Native behavior |
|---|---|
| Player | Select target player for inspection/editing |
| Money | Set cash using checked wide integer; reject invalid input |
| Out | Explicit elimination through consistent game-state transition; restoration not assumed |
| Location | Set board position without implicitly collecting GO or resolving landing; separate explicit landing action if needed |
| AutoPlay | Switch human/AI control at safe decision boundary |
| Next Throw | Queue one legal ordered dice pair for selected player, consumed on next eligible roll |
| Never Sell / Sell | Edit strategic sale refusal and willingness; define precedence explicitly |
| Chance / Luck Quota | Edit luck direction and magnitude; normal means zero effective luck |
| Observant / Cheat | Edit probability 0..100 |
| Cheats Left | Edit nonnegative remaining human attempt count |
| Colour | Edit display color without changing ownership |
| Stupid / Unmortgage | Edit personality booleans |
| Show User Stat | Inspect selected player's state and statistics |
| Keep Going | Allow continued play after ordinary victory; avoid repeated victory transitions |
| Write Log File | Toggle diagnostic logging |

Native proposed safeguards: explicit developer-mode activation, normal game controls isolated, edits transactional and validated, record developer edits in diagnostic log when enabled, save/load pending dice and relevant game state, no hidden changes to normal rules. Original password gate documented historically; native activation mechanism and whether to preserve password not yet approved. Manual anti-stalemate invocation retained as separate existing requirement; do not conflate with automatic toggles. Acceptance: selected player isolation, money boundaries, elimination ownership/debt consistency, position bounds, no implicit salary, human/AI switch, legal dice and one-shot consumption, percentage endpoints, quota exhaustion, display-only color, luck sign, personality edits, solo continuation, logging toggle and save/load. Exact legacy handler side effects remain unknown; these are proposed functional equivalents, not recovered behavior. No runtime tests or native code.


## Phase 1 checkpoint 12 — statistics and financial contract

Consolidates checkpoint 3 static evidence (landing counters, top-ten sorting, property earnings/amount paid/building cost/profit, player assets and leader). No new original disassembly or runtime tests. Exact DOS valuation and profit formulas remain unknown and are not required for functional fidelity. Proposed native metrics: cash; deed assets at configured face purchase price; improvement assets at construction cost basis (hotel includes four prerequisite houses plus hotel upgrade, with actual configured costs tracked); mortgage liabilities at outstanding principal; book net worth = cash + deed assets + improvement assets - mortgage principal. Liquidation value is separate: cash plus legal building resale proceeds and mortgage advances on currently unmortgaged deeds, respecting inventory/legality and excluding hypothetical trade proceeds; if liquidation cannot be completed due to constraints, label estimate accordingly. Mortgage redemption interest is not included in principal-based net worth; show redemption cost separately. Active-player financial ranking by net worth with stable player order for ties; timed-game victory uses selected rules' valuation, not necessarily this display metric. Track per-square landings once per resolved arrival (including card movement and direct jail, not merely passing); distinguish rent receipts, acquisition cash paid, building expenditures, building resale receipts, mortgage advances and redemption payments; property operating profit = rent receipts + building resale receipts - building expenditures; show acquisition-adjusted cash return separately, excluding financing flows and disclosing definition. Keep board lifetime counters distinct from player ownership-period counters; do not reset board landings on transfer. Top ten properties sorted descending by landings, stable board index tie order, exclude non-ownable squares; display earnings and mortgage/building status. These are proposed native definitions, not claims of original exact formulas. Use checked wide integers and persist counters, cost bases and transaction attribution in saves. Acceptance: known ledger, acquisition via auction/trade, mortgage/redeem, hotel conversion without double-counting, sale, transfer, bankruptcy, direct jail/card arrivals, no pass-only count, tied ranking, >32767 balances, save/load, no financing counted as profit. Exact treatment of bundled trade consideration, starting deeds and ownership-period attribution remains to be finalized; no implementation yet.


## Approved house rule — construction without complete group

Owner explicitly approves optional construction on individually owned street properties without complete color-group ownership, disabled by default. Apply even building and selling across the player's owned properties within that group; normal costs and supply limits apply; mortgaged properties cannot be developed; double unimproved rent still requires full group ownership. AI recognizes additional legal construction opportunities. When acquiring another property in a partially developed group, retain existing improvements and require the newly acquired property to catch up before further development elsewhere in that group. Acceptance: disabled rejects incomplete group construction; enabled permits it; even building/selling, mortgage restrictions, inventory, acquisition catch-up, full-group rent bonus, AI and save/load. Exact interaction with group mortgage restrictions and uneven selling during catch-up remains to be specified. Other proposed additional variations are not approved by this decision.


## Approved independent construction options

Owner approves two independent boolean rules: require complete color group for construction (default true), and require even construction and building sales (default true). All four combinations must be selectable, with neither option enabling, disabling or overriding the other. When evenness is disabled, individual eligible streets may develop to hotels independently and sell unevenly; catch-up requirement applies only when evenness is enabled. Costs, supply, mortgage restrictions and legal improvement limits remain applicable. AI uses same eligibility rules. Acceptance tests cover all four combinations, independent UI toggles, uneven sales, hotel conversion, catch-up only when enabled, save/load and AI. Remaining mortgage/catch-up edge cases from previous section still pending.


## Approved eventual rule scope and staged delivery

Owner approves retaining all four previously unchecked additional variations as worthwhile eventual features, without requiring them in the initial playable version: end when all properties acquired, target net worth, player-to-player loans, negotiated rent immunity. Proposed later milestone grouping: extended victory conditions (first two), advanced financial rules (loans), advanced trading rules (rent immunity). Exact milestone numbering, semantics, AI policies and acceptance criteria remain pending. Previously approved independent construction toggles remain in scope. Do not make later variations prerequisites for initial core engine delivery; design extensible victory conditions and transaction/state serialization without prematurely implementing them. Other previously proposed checked variations remain proposed unless separately approved. No implementation yet.


## Approved acquisition redistribution (supersedes catch-up)

When even construction is enabled, acquisition of another street in a partially developed owned group automatically redistributes improvements free of charge to achieve levels differing by at most one, preserving development value where possible. Respect finite bank house/hotel inventory including pieces released by redistribution. If inventory prevents preserving development, liquidate the minimum necessary development at normal 50% resale rate, crediting the player. Warn before voluntary acquisition, including before bidding or accepting trades, showing resulting development and resale credit; allow cancellation before commitment. AI accounts for liquidation losses. Involuntary bankruptcy transfers redistribute automatically without consent. When even construction is disabled, do not redistribute. Complete-group and evenness toggles remain independent. Tests: ordinary redistribution, hotel conversion with sufficient and insufficient inventory, minimum liquidation, refunds, warnings and cancellation, auction/trade and bankruptcy paths, AI, disabled evenness, unlimited supply, conservation of pieces. Exact tie-breaking and mortgage interactions remain to be specified; earlier catch-up provisions are superseded.


## Approved mortgage exception for automatic redistribution

Already mortgaged streets participate in mandatory acquisition redistribution and may receive and retain houses or hotels. No rent is collected while mortgaged; redemption immediately restores rent at the existing development level. Voluntary purchase of improvements on mortgaged streets is prohibited; ordinary voluntary mortgage restrictions remain unchanged. This exception is limited to automatic redistribution and does not change standard presets. Test mortgaged acquisition, inventory and balancing, zero rent, redemption, rejection of voluntary construction, and save/load. Allocation tie-breaking remains pending.


## Approved default redistribution priority

When balanced redistribution leaves indivisible surplus improvement units, default to allocating them to higher-rent streets in the group (e.g. Baltic, Connecticut, Virginia, New York), using the board's configured rent schedule rather than hardcoded street names. Exact equal-rent tie-breaking and whether manual override is offered remain unspecified. Test default allocation on unequal-rent streets and custom boards.


## Provisionally approved Phase 1 defaults

Owner accepts proposed defaults on a trial basis, explicitly reserving the right to revise later. Optional developer mode without password; configurable dice 2–20 sides, default 6; mathematically exact probabilities; bundled trade values allocated proportionally to deed face values; mid-game rule changes with validation, preserving existing investments wherever possible and applying newly selected rules to subsequent actions; accelerated modes Speed Die, starting property distribution, timed games and first-bankruptcy victory; presets Historical, Modern, Adam R1.4, Popular House Rules, Short Game and Custom. Proposed redistribution tie-breaker board order for identical rents is provisional. Specific mid-game transitions (automatic redistribution when evenness is reenabled, grandfathering incomplete groups) require precise acceptance criteria consistent with investment preservation; not yet independently settled. All defaults subject to playtesting and owner revision. Previously approved future milestone scope remains intact.


## Provisionally approved mid-game rule mutability

Owner approves on a trial basis, subject to revision after testing. Freely changeable prospectively: GO salary, income/luxury taxes, Free Parking jackpot, mandatory auctions, jail rent/trading/construction, cheating, both anti-stalemates independently, continue after victory, AI personalities/difficulty. Validated changes: house/hotel supply cannot fall below pieces in use; bank cash limit must accommodate current state; complete-set construction cannot be reenabled with incompatible developments; even building cannot be reenabled with uneven developments; dice sides change only between completed turns; mortgage interest changes prospectively without retroactively altering existing obligations. Locked after start: starting cash, starting property distribution, board layout/regional edition, initial player count, victory conditions, Speed Die mode. All configurable before new game. No forced redistribution solely due to rule changes; acquisition redistribution remains separate. Acceptance tests cover each classification, rejection without mutation, persistence and safe boundaries. Exact validation semantics for bank cash and jackpot transitions remain to be specified. This supersedes earlier open proposals on forced redistribution or grandfathering when enabling construction restrictions.
