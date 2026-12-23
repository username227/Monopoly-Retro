# Development roadmap and design decisions

Revised 2026-12-23. Supersedes the standalone DOS patcher roadmap. Reconstruct the original game in C++ before optional fixes. Python remains useful for analysis and temporary experiments, not a separate deliverable.

## Analysis stages
1. Pascal runtime: identify routines, calling conventions, strings, arithmetic, RNG, I/O.
2. Data structures: players, properties, settings, global state.
3. Initialization: board/configuration loading, AI generation.
4. Game engine: turns, dice, movement, rent, jail, taxes, bankruptcy, auctions.
5. AI: purchasing, trading, building, luck and cheating.
6. Interface: faithful board, menus, dialogs and controls.
7. Remaining features: saves, statistics, developer tools and special modes.

Reconstruct and test subsystems in C++; compare against the original DOS executable, including deterministic state and dice tests. Target native Linux and Windows. Preserve Pascal arithmetic, rounding, overflow, RNG and configuration semantics where relevant.

## Compatibility and interface
Original Adam Stevens Mode restores original gameplay, AI distributions, luck, cheating, both anti-stalemate mechanisms, default financial settings, original jail bug, wording and typos. Both anti-stalemate mechanisms independently configurable, originally enabled. Corrected behavior is optional; verify precise original behavior before changing it. Preserve original visual identity, board layout, proportions, colors, typography, tokens, menus and dialogs. Native resize/fullscreen and file picker are acceptable; no mandatory animations or artificial delays. Board selection: USA (Atlantic City), UK (London), custom user-provided data file; remember last selection. Preserve original external configuration formats where feasible.

## Research preservation
Commit meaningful checkpoints to main, including cumulative Markdown status, function registries, analysis scripts, evidence and uncertainties. Keep original binaries, assets, raw decompiler/disassembly exports and Ghidra database outside GitHub. Private personal-use repository; no open-source license. No original source is available. No functional reconstruction yet.

## Hidden Cheat Menu — preliminary research

A subsequent investigation reported a password-protected Cheat Menu with a player-state editor. The reported password is `egg&chips`, with candidate Pascal string at file offset `0x99A9`, password variable `DS:0x5D86`, and comparison at file offset `0xD10C`. These findings have not been independently reverified for this documentation commit or confirmed by entering the password in DOSBox.

Reported controls include Money, Out, Location, AutoPlay, Next Throw, Never Sell / Sell, Chance / Luck Quota, Observant / Cheat, Cheats Left, Stupid, Unmortgage, Show User Stat, Keep Going, and Write Log File. Exact semantics remain unverified.

Next Throw, player-state editing, and Write Log File may be particularly useful for deterministic regression tests and comparing the native reconstruction against the original. Preserve the original menu behavior; no decision has been made to change its access mechanism.

