# Development roadmap and design decisions

Agreed 2026-12-22, following the initial research commit.

## Phase 1: DOS binary patches

Develop an independently written Python patcher for the original v1.4 executable, with small 16-bit x86 assembly changes where needed. Require exact executable identification before modifying bytes, preserve the original, and test in DOSBox with the project owner. Correct spelling and the premature compulsory jail payment while preserving correct third-roll behavior.

Preserve both original anti-stalemate mechanisms and provide independent on/off options for the 150-move intervention and the 10,000-move wealth reset. Both default to enabled, retaining original behavior. Verify their precise conditions and effects before implementation.

Once the patches are stable and tested, the owner may make the repository public, subject to copyright considerations. Do not distribute original binaries or assets. Personal use only; no open-source license.

## Phase 2: Native reconstruction

Inspired by the Space Cadet Pinball reverse-engineering project, reconstruct the original game in C++ on a separate development branch, while maintaining the Python patcher. No original Pascal source is available; the reported 20,000+ lines describe the historical implementation, not available source code.

Reconstruct one subsystem at a time. Preserve gameplay, AI personalities, external configuration formats, customization, and intentional quirks. Separate gameplay logic from presentation where practical. Use the original executable as the behavioral reference, with deterministic game-state and dice comparisons where possible and automated regression tests for rules, trading, rent, mortgages, taxes, jail and bankruptcy.

## Phase 3: Native release

Once sufficiently complete and validated, make the native C++ implementation primary, targeting Linux and Windows without DOSBox. Retain the original DOS patcher for users who prefer it. Avoid unnecessary changes to gameplay and assess copyright implications before publication of reconstructed code.

## Hidden Cheat Menu — preliminary research

A subsequent investigation reported a password-protected Cheat Menu with a player-state editor. The reported password is `egg&chips`, with candidate Pascal string at file offset `0x99A9`, password variable `DS:0x5D86`, and comparison at file offset `0xD10C`. These findings have not been independently reverified for this documentation commit or confirmed by entering the password in DOSBox.

Reported controls include Money, Out, Location, AutoPlay, Next Throw, Never Sell / Sell, Chance / Luck Quota, Observant / Cheat, Cheats Left, Stupid, Unmortgage, Show User Stat, Keep Going, and Write Log File. Exact semantics remain unverified.

Next Throw, player-state editing, and Write Log File may be particularly useful for deterministic regression tests and comparing the native reconstruction against the original. Preserve the original menu behavior; no decision has been made to change its access mechanism.

## Status

These are design decisions and preliminary research notes, not implemented features. No functional patches or native reconstruction have yet been committed. No original game files are included.
