# Checkpoint 5.15 — Functional integration

The functional audit identified remaining placeholder menus in Rules, Players
and Help, plus missing ordinary resignation. The GUI now exposes authorized
advanced player edits (cash, location, queued dice, luck, controllers, AI
difficulty and policy settings), confirmed elimination and intervention requests,
and exports recorded diagnostics in the save directory. Advanced edits are gated
by the controller at a safe pre-roll boundary; requests can be queued and
cancelled during play. Ordinary resignation is independent of advanced
authorization, limited to the current human before rolling and confirmed.
The existing engine validates and audits edits; no game rules or native save
format have been replaced.

AI configuration lists seat identities and difficulty without revealing hidden
random policy details in ordinary games. Help routes show current rules and
rent-evasion instructions. Portfolios can switch seats inside the dialog.
Policy changes remain subject to the existing statistical eligibility rules.

The existing setup catalog covers the engine's rule fields, including custom
deck import, advanced authorization and diagnostic recording. Live rule editing,
financial transactions, negotiation, auctions, debt, cards, controller
substitution, solo play, persistence, statistics and Fast Mode retain their
previous implementations. Their prior automated checks are retained. Cosmetic
color/shape selection remains a setup/presentation concern; not an engine RGB
policy edit. Diagnostic export makes a separate snapshot of the recorded events
rather than automatically streaming a log while the game is running.

Targeted tests cover authorization, unsafe boundaries, invalid edit rollback,
queued dice, elimination confirmation, resignation and menu routing. Graphical
manual acceptance is not claimed. Checkpoint 5.16 addresses final visual
implementation (including card colors/illustrations and jail split); 5.17 runs
comprehensive acceptance against the final interface, including extended
simulations and beta readiness.

## Follow-up corrections

Advanced authorization at New Game now opens an initial per-player settings editor
for cash after the initial deed deal, starting location, first movement dice,
signed luck and supported AI/cheating policies. Empty values retain defaults;
these are individual game overrides, not persistent lineup/preset attributes.
Edits precede order selection, are audited, and are preserved in native saves.
Finite-bank setup overrides redistribute existing funds rather than silently
changing the configured budget. Reserved no-op luck quota/candidate settings are
not exposed in either GUI editor.

Construction lists include owned complete street sets under standard rules;
nonstandard incomplete-group construction and existing buildings remain
accessible. Mortgage deeds are ordered by color group, followed by railroads
and utilities, with board order within each group. B/M/T activate the respective
financial windows when legal; earlier decision-specific shortcuts take priority.
The Controls reference uses the board interior, aligned key/description rows,
and spaced navigation, gameplay and configurable-shortcut sections.

The Arch recipe now checks out the public repository into `src/Monopoly-Retro`
and uses a separate build directory to avoid stale CMake cache paths from the old
checkout alias. The current-rule overview groups all fields into the existing
seven setup categories; shared rent-evasion text is split into short, spaced
paragraphs for both the in-game help and the setup disclosure.
