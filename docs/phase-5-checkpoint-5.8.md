# Checkpoint 5.8 — Auctions, debt resolution and bankruptcy

- Auctions occupy the white board interior: deed (or building target), next bidder, available cash, leading bidder, high bid, minimum valid bid and remaining participants. Enter an arbitrary whole cash bid; Place bid or Enter submits it. B bids the minimum, P permanently withdraws. Engine previews validate affordability, minimum, acting seat and protected acquisition before the bid is accepted.
- Auctions retain the engine's eligibility and automatic conclusion rules. Only the current eligible human bidder can open a funding window; property auctions support mortgages, building sales and trades, subject to the engine's restrictions and reserved leading bid. Building auctions offer numeric bids and withdrawal.
- Property AI initially bids the minimum. Once a rival bids, a legal additional quote can raise by up to a quarter of remaining strategic-price surplus, bounded by a tenth of list price. The existing valuation, reserve, confirmed legal preview and redistribution protections remain authoritative. If a larger quote is infeasible, use the legal minimum or pass. No gameplay RNG or arbitrary bid cap.
- Auction presentation delay is independent of movement speed and saved in Options → Pacing, default 1000 ms; 0 is instant. The headless engine remains synchronous.
- Debt screen shows debtor, creditor, due amount, cash and shortfall. Legal sales, mortgages and trades open for the debtor only. Funding lists update cash and shortfall after each transaction; once adequate funding is available the dialog closes and the controller settles the obligation automatically. Explicit full building liquidation remains available where legal; no automated human fundraising.
- Bankruptcy has an explicit confirmation screen with creditor payment, unpaid balance, lost deeds/cards and building refunds; cancellation leaves the game unchanged. The application rejects a generic bankruptcy action or stale preview. Settlement and ownership changes are logged. Inherited mortgage handling retains the existing engine decision path.
- Auction/debt and their specialized financing dialogs remain within the board perimeter. Final artwork refinement stays in 5.16.

- Contextual jail shortcuts: R (roll for doubles; Space also works), P (pay fine), C (use held release card). Historical income tax: F (fixed amount), P (percentage). Only currently legal choices act, and keys are displayed in the choice list.

## Verification

Application regressions cover arbitrary bids, rejected amounts/actors, zero/default delay, bidder-only asset funding and protected leading bids, debtor-only mortgages, automatic debt payment following a mortgage or accepted trade, and matching bankruptcy confirmation. AI regression compares a contested raise to the engine's minimum and strategic ceiling and checks save/restore determinism. SDL smoke drives actual custom-bid controls, minimum/withdrawal shortcuts, bankruptcy cancellation and confirmation; preference round trip includes auction delay. Jail and tax keyboard smoke checks compare the result with the corresponding engine decision and reject repeating or unavailable choices.

Manual acceptance: decline a property into auction, submit a larger bid, withdraw, inspect AI raises and timing, finance an auction bid, raise money during debt via mortgages/sales/trades, and cancel or confirm bankruptcy. Check board visibility and readability at supported sizes.

### AI trade refinement after manual testing

- Default group preference places orange and light blue first, railroads third and brown fourth. Explicit custom and saved preferences remain intact.
- Remove the railroad-specific 15% completion premium; ordinary completion value and actual group-wide rent still reward four railroads.
- For voluntary proposals, consider affordable bank-owned deeds in the targeted group before negotiating for partial progress. A deed affordable above the reserve is an alternative to giving cash or property to an opponent. The global bank-supply margin still applies; only reciprocal street completions with immediately fundable development bypass it. Funded debt rescues and responses to incoming offers retain their existing treatment. No move count, cooldown, or random trade limiter is introduced.
- Local strict build passed; focused trade and personality assertions passed. Mixed-human calibration (normal AI, seeds 101–130, 30 moves each): 121 unsolicited proposals across 900 moves, zero in the first four moves of any game, no capped runs. This is a sample, not a guaranteed per-game frequency.
