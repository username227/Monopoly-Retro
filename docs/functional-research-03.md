# Phase 1 functional research — checkpoint 3

2026-12-23. Continues [checkpoint 2](functional-research-02.md). Verified original executable SHA-256 e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316. New evidence from original documentation, strings and 16-bit x86 disassembly using objdump. Addresses are file offsets unless DS specified. No DOS execution.

## PBM-01 — correspondence mode (DEV-10)

Help at 0x8faa describes /MASTER, /SLAVE and /PBM as future-version features. Nevertheless /PBM is recognized at 0x9b52–9b69, setting DS:5d62. Startup at 0x9c8c–9d87 attempts loading the PBM file, prints success or offers creation when absent; declining exits that path. At 0x9d8d onward initializes 20 additional records with EMPTY name and zero words. At 0xa200–a233 the next player index advances/wraps; in PBM mode when next player is not computer-controlled, calls the PBM writer with that index and sets DS:5d51 (loop exit flag). This establishes a handoff at a human-player boundary, not a verified network protocol. /MASTER and /SLAVE must not be represented as completed network multiplayer.

### PBM-02 — binary record

Writer entry 0x3147f; 0x3151a opens existing file with record length 0x5ad7; reads one existing record if open succeeds, then rewrites/truncates at 0x3155b–3155f. Writes one record at 0x31719–3172d and closes. Reader 0x317f4 vicinity, typed open/read at 0x31826–3184f, restores data at 0x31869–319ee. The filename MONOPOLY.PBM appears at 0x317ac. Record size 23255 bytes, not ordinary 18615-byte save record. Exact file length remains a static prediction.

| Block | Start hex | End exclusive hex | Capacity |
|---|---|---|---|
| Header | 0000 | 0035 | 53 bytes |
| Players | 0035 | 0c83 | 6 x 525 |
| Board | 0c83 | 2173 | 40 x 134 |
| Deck 1 | 2173 | 3505 | 30 x 167 |
| Deck 2 | 3505 | 4897 | 30 x 167 |
| Auxiliary | 4897 | 48b7 | 8 x 4 |
| Additional PBM records | 48b7 | 5ad7 | 20 x 232 |

Offsets derived from BP-relative source/destination addresses with record base BP-0x5b5e. Writer loops 0x31564–315d6 copy six players and 40 board slots. Deck loops 0x315d8–3164a copy only 16 entries per deck despite allocating space for 30. Reader loops 0x318dd–3193a also copy only 16. The remaining 14 slots per deck are not refreshed by these loops; do not infer they are zero or meaningful. Additional records copied at 0x316df–31717 and restored in reverse index order at 0x319f7–31a25. They include a short-string field initialized to EMPTY; reader displays nonempty entries. Full entry semantics remain pending.

Header offsets from writer 0x3167f–316c1 and reader 0x3196f–319de: 0x21/23/25/27 map DS:5d6c/5d6e/5eaa/5eac; 0x29 is next-player argument, 0x2b is low word of move counter DS:5d24 (sign-extended on load), 0x2d player count DS:5d14, 0x2f DS:5d18, 0x31/33 deck counts DS:5d10/5d12. This establishes a legacy truncation risk for large move counts. Header offsets 0x0b–0x1f hold a bounded Pascal short string (capacity 20); byte 0x20 explicitly cleared by writer; offsets 0x00–0x0a and other header semantics not fully mapped. Native saves must retain full-width counters and all configured cards.

Native PBM requirement: optional file-based asynchronous handoff, resume the designated next human, run AI turns locally, preserve rules, RNG, full deck and game state, reject corrupt or incompatible files, do not require networking. These are proposed native semantics consistent with the observed handoff, not a claim that all existed in DOS. Legacy import remains conditional. Tests: create/decline absent file, next-human boundary after AI turns, resume exactly once, no duplicated transactions, full custom deck >16, counters >32767, malformed/truncated file, stale handoff detection (native enhancement), no PBM effect on normal games.

## STAT-01–04 — statistics and property information

- Statistics screen strings at 0xeca7–ed2f identify player status, eliminated state, assets, leading player and top ten properties by landings with earnings.
- Board field DS:[index*134+27e9] is a 16-bit landing counter: initialized at 0x9ef7, incremented for current player location at 0x13f45–13f5d, read at 0xf197. This also corroborates player location word DS:[player*525+3cc5].
- 0xf179–f265 constructs 40 index/count pairs, sorts descending by signed-extended count, swaps only on strictly greater counts. This preserves order on ties in that sort. 0xf2b1 onward filters candidates for display; exact inclusion of special squares and zero counts needs further tracing. Native stats should use wide counters and deterministic tie ordering.
- 0xedbd–ee3a and 0xe99b–ea32 calculate a wealth-like value using cash plus two signed word fields at player displacements 3d0b and 3d0d. Exact valuation of those fields remains to be verified. The latter routine truncates its running maximum to a word, so do not duplicate legacy ranking overflow. Define native ranking explicitly from cash and asset valuation, with eliminated players excluded.
- Property detail strings at 0x3a9b2–3ace2 establish owner, mortgage status, rent schedule by improvements or utility/station count, earnings, amount paid, building cost and profit including building costs. Track transaction totals and show them in property detail; exact legacy profit formula remains open.
- Native acceptance tests: known landing sequence, equal counts, zero counts, direct jail and card movement accounting, property earnings before/after transfer, mortgage/building status, net worth and eliminated player status, ranking at balances beyond 32767, save/load preserves stats. All proposed; none executed.

## DEV-11 — diagnostic log

MONOPOLY.LOG string at 0x3dcea; 0x3dd18 routine copies a message argument, checks DS:5d64 at 0x3dd3e, skips logging if false. Date/time routines at 0x3dd60 and 0x3dd7d, numeric formatting follows. At 0x3dfb6 text rewrite path; output at 0x3dff3–3e0ca includes game/move labels and full DS:5d24/26 move count, message and line termination, then closes. Exact existing-file append path and full caller inventory pending. Native requirement: optional diagnostic event log with timestamp, game identifier, move number and message, deterministic event order; no output when disabled. Tests for disabled/enabled, existing log, file failure and long move counters.

## DEV-01–03 — menu evidence

Reverified archived password initialization at 0x9c5b–9c69 and string comparison at 0xd107–d113. Exact archived password bytes match embedded Pascal string. This is local game developer functionality, not an external account credential. Menu labels at 0xd2b0–d4da establish A Player, B Money, C Out, D Location, E AutoPlay, F Next Throw, G Never Sell, H Sell, I Chance, J Luck Quota, K Observant, L Cheat, M Cheats Left, N Colour, O Stupid, P Unmortgage, X Show User Stat, Y Keep Going, Z Write Log File. Chance display includes NORMAL/LUCKY/UNLUCKY. This corrects the earlier inventory's omission of Player and Colour. Exact edit ranges, permission lifecycle, next-throw semantics and all handlers still pending. Native controls should expose equivalent state and validated editing; preserve ordinary gameplay isolation.

## Status

PBM mode and its distinct storage framing now statically corroborated; statistics and logging requirements expanded. No legacy file generated or original runtime executed. Remaining: AI parser/valuation/decision and luck selection, precise developer handlers, detailed PBM record semantics and original behavior, exact statistics calculations, final rule choices and complete acceptance mapping. No C++ implementation or original assets committed.
