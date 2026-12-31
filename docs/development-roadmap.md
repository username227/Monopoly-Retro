# Revised development roadmap

## Objective
Develop a complete standalone native C++ property-trading game preserving Adam Stevens' Monopoly R1.4 as the minimum functional standard. Preserve original US property names, all identifiable official and unofficial rules, personality-driven AI, developer functionality, customization and minimalist DOS visual character. Correct defects and add modern options. Independently implement code and graphics; no DOSBox or original executable required. Linux and Windows support.

## Phase 1 — Functional specification — COMPLETE (2026-12-23)
The [consolidated functional specification](functional-specification.md) is the authoritative native design baseline, with trial defaults and explicit out-of-scope items. [Acceptance plan and final review](phase-1-acceptance.md) maps features to planned tests, defines invariants and documents critical corrections. Earlier research and decisions remain available in Git history and the pinned archive. Gate met for requirements/design only; no C++ implementation or acceptance tests have been executed. Exact original algorithm recovery and DOS save import are not prerequisites.

## Phase 2 — Native engine
Implement up to six human or computer players, dice, movement, jail, ownership, rent, taxation, building restrictions, mortgages, trading, auctions, bankruptcy, cards, bank and building inventories, base statistics, saves and developer functions; reserve both anti-stalemate mechanisms for Phase 3. Use checked wide integer financial arithmetic, deterministic random seeds and controlled dice for testing. Gate: complete headless games, with deterministic turn/debt state machine and checked arithmetic; implement normal 2d6 rules first, then exercise jail, property, cards, trades, mortgages/auctions, bankruptcy, native persistence and developer test hooks. Build initial engine against the consolidated contract; advanced variants follow in Phase 3 rather than delaying the first playable core.

## Phase 3 — Rules and customization
Support every original option independently plus new variants. Income tax: historical choice of $200 or 10% of gross taxable worth (including mortgaged deed face values) before calculation; modern flat $200; automatic minimum; custom. Luxury tax: $75, $100 or custom. Configurable starting money, GO payment and landing bonus, Free Parking (official, fixed jackpot or accumulated payments), auctions, house/hotel limits (official/custom/unlimited), finite or unlimited bank, initial circuit, trading in jail, mortgage transfer fees, rent on mortgaged groups, jail variants, bankruptcy auctions, independently switchable anti-stalemate mechanisms and AI cheating. Include independently configurable complete-group/even-building rules with transactional acquisition redistribution, the mortgaged-property exception and minimal liquidation with advance warnings; validated midgame rule edits, finite bank, exact-GO and snake-eyes bonuses, both independent anti-stalemates, and quick/short/timed/Speed Die modes. Presets: Historical, Modern, Adam R1.4-inspired, Popular House Rules, Short Game, Speed Die and Custom. Gate: all Phase 3 variants independently selectable where compatible, saved and tested; defer the extended contract/victory modes below.

## Phase 4 — AI
Implement lightweight rule-based Easy/Normal/Hard policies with configurable personalities, random Stupid probability 1%, original personality format import in Phase 6, purchasing, negotiation, auctions, risk, mortgages, unmortgaging, building decisions, observation, luck and optional cheating. Use shared engine legal actions; no sophisticated simulation or hidden difficulty advantages. Accelerated or instantaneous AI-only play. Gate: distinct personalities make legal decisions and complete games under configured termination conditions in extensive automated testing; intentional stalemates may remain when interventions are disabled.

## Phase 5 — Retro graphical interface
Use the user-supplied screenshot as a broad DOS-era aesthetic reference, with an original independently designed layout, typography, indicators and visuals, not Adam's exact artwork or Hasbro commercial artwork. Black or nearly black perimeter and a white information/setup center; high-contrast board boundaries; simple colored property-group indicators; original US property names without unnecessary truncation; crisp retro monospaced typography; traditional perimeter board; center dedicated to transactions, messages, dice and financial information; visible balances and ownership; simple independently designed player markers, building indicators and interface elements. Scalable sharp 2D rendering, widescreen and resizable windows, keyboard and mouse. No elaborate illustrations, full 3D rendering engine or unnecessary effects; original shaded upright tokens and shaded house/hotel pieces provide depth within the 2D interface. USA/UK selector with remembered choice, adjustable speed, optional animations and no mandatory delays. Gate: all game functions accessible through the minimalist GUI, followed by visual refinement in 5.16 and comprehensive acceptance in 5.17 in the [Phase 5 plan](phase-5-plan.md).

## Phase 6 — Extensibility
USA board with original property names; UK board; importable/editable custom boards, property definitions, cards, personalities, rule presets and replaceable visual themes. Legacy configuration import wherever practical. Versioned native saves; DOS save compatibility is an investigation objective, not a guarantee.

## Later extensions (after playable core, separate deliverables)
1. Extended victory conditions: all properties acquired and configurable target net worth.
2. Advanced financial rules: explicit player loans, maturity/interest/repayment and bankruptcy priority.
3. Advanced trading rules: negotiated rent immunity, scope and duration; optional manual historical/modern rent claim deadlines.
Each extension is independently configurable, must preserve existing saves or use versioned migration, and requires AI, rule interaction and acceptance tests. They are not required for first playable core; detailed contracts in the respective milestone.

## Phase 7 — Verification and release
Rule and regression tests, long AI-only games, overflow, bankruptcy and stalemate stress tests, save/restore, observable R1.4 comparison, graphical usability and resolution testing, native Linux/Windows packaging, GitHub Actions and player/developer documentation.

## Proposed architecture
C++20, CMake, SDL3, scalable 2D graphics, JSON plus legacy importers, Catch2, GitHub Actions. Separate engine, application controller, AI, rules, data, persistence, statistics, developer tools and GUI. Technology selections remain proposals. Use separate authoritative state machine and deterministic RNG, transactional validation and a versioned ledger. Native save format captures complete pending decision state, board and rule snapshots. PBM/network excluded by owner decision. Public distribution rights for branding and board content remain a separate unresolved question.

## Reset
Preserve existing reverse-engineering history and implementation on `dead-because-ChatGPT-refused-to-help-me` (Git forbids spaces in ref names). Start the new implementation with this roadmap and a clean structure. Legacy Python patcher is not a prerequisite. No wrapper or reduced-functionality clone.

## Checkpoint 2.10 implementation refinement

The term **Advanced Game Controls** replaces the earlier developer-menu terminology. Access is a setup-only opt-in, disabled by default, immutable during play, with no password. Every accepted control change and intervention decision creates a mandatory embedded, ordered audit record; the game interface cannot disable, delete or rewrite that history. The access setting, audit history, queued dice, pending intervention and its counters/RNG are required fields in native saves (checkpoint 2.11). The interface must visibly disclose the selected mode and subsequent edits (Phase 5). This is protection against undisclosed in-game changes, not a guarantee against external executable or save tampering.

Both independent anti-stalemate routines are implemented in checkpoint 2.10 rather than waiting for Phase 3, using the consolidated Phase 1 specification schedules and safe-boundary confirmation semantics. Further rule editing and presets remain Phase 3; actual luck, AI and cheating policy behavior remains Phase 4. The earlier research and functional specification remain historical records; this refinement governs the access policy.
