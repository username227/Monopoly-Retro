# Revised development roadmap

## Objective
Develop a complete standalone native C++ property-trading game preserving Adam Stevens' Monopoly R1.4 as the minimum functional standard. Preserve original US property names, all identifiable official and unofficial rules, personality-driven AI, developer functionality, customization and minimalist DOS visual character. Correct defects and add modern options. Independently implement code and graphics; no DOSBox or original executable required. Linux and Windows support.

## Phase 1 — Functional specification
Inventory all original rules, options (including hidden developer options), AI behavior, trades, auctions, mortgages, bankruptcy, both anti-stalemate mechanisms, board/card/property/personality formats, saves, statistics and known bugs. Retain existing investigation as reference. Establish regression cases. Gate: every identifiable feature has a corresponding requirement.

## Phase 2 — Native engine
Implement up to six human or computer players, dice, movement, jail, ownership, rent, taxation, building restrictions, mortgages, trading, auctions, bankruptcy, cards, bank and building inventories, both anti-stalemate mechanisms, statistics, saves and developer functions. Use checked wide integer financial arithmetic, deterministic random seeds and controlled dice for testing. Gate: complete headless games.

## Phase 3 — Rules and customization
Support every original option independently plus new variants. Income tax: historical choice of $200 or 10% of total worth before calculation; modern flat $200; automatic minimum; custom. Luxury tax: $75, $100 or custom. Configurable starting money, GO payment and landing bonus, Free Parking (official, fixed jackpot or accumulated payments), auctions, house/hotel limits (official/custom/unlimited), finite or unlimited bank, initial circuit, trading in jail, mortgage transfer fees, rent on mortgaged groups, jail variants, bankruptcy auctions, independently switchable anti-stalemate mechanisms and AI cheating. Presets: Classic, Modern, R1.4 and Custom; editable and persistent. This inventory is not exhaustive. Gate: all specified variants independently selectable and tested.

## Phase 4 — AI
Support original personality formats and preferences, purchasing, negotiation, auctions, risk, mortgages, unmortgaging, building decisions, observation, luck and optional cheating. Accelerated or instantaneous AI-only play. Gate: distinct personalities complete games reliably in extensive automated testing.

## Phase 5 — Retro graphical interface
Use Adam's December 23, 2026 screenshot as visual reference, not Hasbro commercial artwork. Black or nearly black background; high-contrast board boundaries; simple colored property-group indicators; original US property names without unnecessary truncation; crisp retro monospaced typography; traditional perimeter board; center dedicated to transactions, messages, dice and financial information; visible balances and ownership; simple independently designed player markers, building indicators and interface elements. Scalable sharp 2D rendering, widescreen and resizable windows, keyboard and mouse. No elaborate illustrations, 3D graphics or unnecessary effects. USA/UK selector with remembered choice, adjustable speed, optional animations and no mandatory delays. Gate: all game functions accessible through the minimalist GUI.

## Phase 6 — Extensibility
USA board with original property names; UK board; importable/editable custom boards, property definitions, cards, personalities, rule presets and replaceable visual themes. Legacy configuration import wherever practical. Versioned native saves; DOS save compatibility is an investigation objective, not a guarantee.

## Phase 7 — Verification and release
Rule and regression tests, long AI-only games, overflow, bankruptcy and stalemate stress tests, save/restore, observable R1.4 comparison, graphical usability and resolution testing, native Linux/Windows packaging, GitHub Actions and player/developer documentation.

## Proposed architecture
C++20, CMake, SDL3, scalable 2D graphics, JSON plus legacy importers, Catch2, GitHub Actions. Separate engine, application controller, AI, rules, data, persistence, statistics, developer tools and GUI. Technology selections remain proposals. Public distribution rights for branding and board content remain a separate unresolved question.

## Reset
Preserve existing reverse-engineering history and implementation on `dead-because-ChatGPT-refused-to-help-me` (Git forbids spaces in ref names). Start the new implementation with this roadmap and a clean structure. Legacy Python patcher is not a prerequisite. No wrapper or reduced-functionality clone.
