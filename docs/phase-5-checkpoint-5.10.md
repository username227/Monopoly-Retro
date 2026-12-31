# Checkpoint 5.10 — Cheating integration and detection

- Rent evasion stays opt-in with the established one-human maximum and setup-locked quota (five by default). The setup screen requires acknowledgement of the full explanation when starting a cheating-enabled game; Rules and Help retain it.
- After arrival animations, a human with a legal rent-evasion opportunity receives a five-second graphical payment decision. The engine prepares the exact original obligation, including any actual fresh utility roll, before displaying it. Space or the Pay button pays; C or the Attempt button spends one attempt. Expiry pays automatically without spending an attempt. The player's own attempt is visible in the game log, unlike hidden AI attempts.
- The human owner has the entire ten-second AI challenge window, starting immediately, not just its second half. Only the actual owner can challenge in the engine. Space is a blind challenge, consumed without another move; interactive available actions and ordinary turn presentation never expose the challenge. No rent bill, payment sounds or cash movement are emitted until actual payment. AI-to-AI outcomes are synchronous.
- Pause queues at ordinary safe boundaries; pending rent decisions progress even if a GUI menu is open. The generic pending-pause message applies to all unresolved actions. Escape and F11 retain the previously agreed behavior.
- Save format v14 adds the optional staged human rent obligation and elapsed time; v1–v13 migration is preserved. Existing hidden challenge state and audit quota validation remain authoritative. Exact timeout restoration is supported at engine level. GUI save/load remains scheduled for 5.13 and will gate unresolved transactional states generically.
- No changes to AI cheating probability, detection probability, corrected card wording or other economic rules. Existing rules and hidden deterministic random streams remain intact.

Regression coverage includes immediate and late challenge, expiry, wrong owner and stale ID, decisions at exact milliseconds, restored and expired saves, utility rent single calculation, quota exhaustion, pending pause, silent interactive challenge and actual GUI keyboard routing.

## Follow-up: acquisition strategy

- Blocking the last unowned street retains the existing difficulty-specific denial premium. Additional value is based on the rival's incremental group rent and affordable construction (up to three houses, actual cash after purchase/redemption, available bank inventory and construction rules). An ordinary-roll circuit approximation values two circuits on Normal, three on Hard and one on Easy. Stupid and the short timed-game horizon retain their earlier behavior.
- Normal and Hard may exchange discretionary cash reserve for this defensive value; near-term rent exposure, remaining mortgage collateral and a fixed-expense buffer constrain any concession. The same valuation drives atomic mortgage-funded purchases and auction bids. No changes to economic rules, random streams or save format.

- Human rent-evasion outcomes have an untimed, centered acknowledgment dialog with the exact rent amount and whether it was evaded, paid, or remains due. The game and debt controls wait for Space/OK; the AI's hidden attempts remain unannounced.
