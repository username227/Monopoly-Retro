# Phase 1 functional research — checkpoint 2

2026-12-23. Supplements [functional-specification.md](functional-specification.md) and its archived evidence. Original executable SHA-256 e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316 verified locally. Static x86 analysis with objdump -D -b binary -m i8086 -M intel; addresses below are executable file offsets unless marked DS. No DOS execution or implementation tests performed.

## Second anti-stalemate mechanism (DEV-06 / RE-20)

New static findings:
- A136–A150: after a non-eliminated player's move, increment both DS:5D5A and DS:5D5C as 16-bit words. These are distinct from the general move statistic. A153–A16C: first counter checks 150 and resets to 75 after calling first routine.
- A172–A1EB: second counter checks signed >=10000. Iterate player indices 1 through DS:5D14, skipping records whose eliminated flag is nonzero. Every remaining player's signed 32-bit cash must be >= the sign-extended low word of 50 * DS:5E88 (GO salary). At ordinary salary 200 the threshold is 10000. Legacy 16-bit multiplication can wrap at large salaries; native implementation should use checked wide arithmetic, not reproduce this accidental overflow.
- A1ED–A1FD: call second intervention only if all qualify, then reset second counter to zero regardless of qualification or cancellation. No minimum active-player count is checked in this block. Whether the caller continues after victory depends on Keep Going and surrounding game loop.
- 1B798–1B876: embedded warning and cancellation strings establish ten-second cancellation and cash/building reset intent. 1BA75–1BBC0: key polling and countdown cancellation paths.
- 1BBE4–1BC2F: set each non-eliminated player's signed cash to sign-extended GO salary.
- 1BC31–1BCA7: iterate board indices 1–39; for groups 1–8, add one hotel to inventory if improvement count is 5, otherwise add improvement count to house inventory; zero improvement count and invoke board-update helper. No direct ownership or mortgage writes in this loop; helper side effects not independently traced.
- Original trigger block does not test an independent enable flag for second intervention. Native independent toggle is a previously approved enhancement.

Native acceptance tests (not run): 9999 vs 10000 active moves; eliminated slots do not increment or qualify; cash just below and equal to 50*salary; one low-cash active player prevents reset; failed qualification and cancellation restart interval; active cash reset to salary; houses/hotels restored to inventory; ownership and mortgage state preserved (native requirement, original helper pending); single survivor with Keep Going; independent disable; salary large enough to overflow original word arithmetic; finite/unlimited building supply. Reported solo bankruptcy is consistent with this reset but not proven caused by it.

## Random personality initialization (AI-01–08 / RE-21)

Original documentation lines 496–628 plus static code:
- 40AC7–40B83: one in five branch initializes all ten group IDs then performs 100 swaps of independently randomly selected positions. Other four in five use fixed group order (40B86–40C12): pink, yellow, green, railroads, utilities, dark blue, orange, red, light blue, brown. This is an observed initialization path; exact use of order in valuation still pending.
- 40C3F–40C68: 1/15 branch sets player byte DS:3D19; 40D19–40D4B sets associated word DS:3D22 to zero or Random(101). Strong candidate for Never Sell / Sell based on docs; 40DED–40E18 derives flag from zero value on existing-profile path. Do not claim confirmed semantic mapping until parser cross-reference.
- 40C68–40C91: 1/10 branch sets DS:3E7F, likely unmortgage-related flag; polarity pending parser.
- 40C91–40CF0: 1/100 branch sets DS:3E7E and clears all ten preference entries. Corroborates previously identified Stupid candidate.
- 40C12–40C2D, 40D4F–40D8D: initialize quota zero and sign byte one; 1/20 branch assigns Random(20) (0–19), then 1/2 branch sets sign byte zero. This differs from documentation's broad description of random luck up to 50%. Actual dice usage and sign interpretation pending. Explicit AI file accepts -100 to +100 per docs.
- 40D8D–40DEB: stupid branch clears two words; normal branch writes Random(20)+80 and Random(10) respectively. Strong Observant (80–99) and Cheat (0–9) candidates based on documented ranges; parser confirmation pending.
- 40AAF–40AC4: conditional existing-profile bypass; do not overwrite loaded profiles with generated defaults.

Native tests: deterministic seeded generation, fixed-order vs shuffled branch, valid permutation, zero preference list in stupid mode, distribution checks, preserve explicitly loaded profiles, verify omission of group suppresses active pursuit, independent luck and cheating controls. No statistical tests run.

## Documented trading and UI requirements

monopoly.txt lines 187–303, 377–404, 496–628; version.txt R1.3/R1.4:
- Property list shows mortgage proceeds, or redemption cost for mortgaged property; distinguish complete set, available-to-complete set, improvements and mortgage state.
- Insufficient cash on purchase opens financing options; debt permits negotiation with other players.
- AI can refuse all outright sales yet exchange; sole valuable set protected; no-set AI generally refuses to give opponent a set unless exchange gives both a set. Initiator affects valuation. AI can mortgage to finance buildings. Sell percentage is not unconditional acceptance.
- Human has five seconds to detect AI rent evasion; successful detection requires rent payment. Human attempt count is configurable. Stupid mode persists throughout game. Explicit Unmortgage flag controls incomplete groups; complete sets still redeemed.
- Combined jail-trading option controls rent, dealing and construction. Mortgage percentage is configurable. Transfer rule selects immediate redemption or interest payment.
- Original quick distribution allocates equal random numbers of properties; remainder remains for normal sale.
- Midgame toggle from AI to human warns user; property file can change midgame.

## Regional board and card semantics

Direct inspection of all four decks and two property files:
- 16 cards per supplied deck. Move 10 represents direct jail in supplied decks, Move 0 GO, Move -3 backward. UK chest Move 1 text indicates backward movement; direction cannot be inferred solely from positive operand without tracing dispatch. Native typed actions should distinguish forward, backward, direct jail and salary policy.
- US Station operand 2 is rent multiplier; Utility operand 10 is multiplier on a new throw; unowned destination can be bought. Payall operand is amount per opponent. UK PickChance offers payment or draw. Birthday collects per opponent. Houses uses two operands for house/hotel assessments; docs spell House. Support both as import aliases subject to parser verification. GetPercent/Percent documented but absent from supplied decks.
- Card display tokens include @CASH@, @PASSGO@, @SR1@, @SR2@ and zero-padded board indices such as @05@. Native renderer must resolve tokens from actual configured values, not hardcode currency or salary.
- Tax rows use price as fixed amount and first rent field as percentage: US income 200/10, luxury 75/0; UK income 200/0, super tax 100/0. Utility rent fields 4/10 are multipliers, railroad 25/50/100/200 are ownership-count rents. These are not ordinary house rent tables.
- Supplied US Connecticut Avenue is misspelled; UK Angel Islington also misspelled. Correct names in native built-ins. US Marvin Gardens unimproved rent 22 is a candidate discrepancy (same value as UK Piccadilly); classic value 24 should be verified against rule/deed source before changing. UK Whitechapel and Piccadilly corrections already documented in version.txt.
- Bob profile explicitly sets Luck=0; Cheat and Observant commented out, Unmortgage absent. Missing defaults remain unresolved.

## Remaining

Second intervention trigger and direct effects substantially resolved statically; helper effects, exact timing in continued solo play and dynamic verification remain. AI parser field mapping, luck/dice selection, full valuation and decision algorithms, developer menu semantics, PBM and statistics remain open. Original PBM filename MONOPOLY.PBM confirmed by strings at 0x99CC; no format or workflow inferred from filename. Complete acceptance-test mapping and historical/modern rule verification remain pending. No native code or original assets committed.
