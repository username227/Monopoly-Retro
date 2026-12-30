# Checkpoint 5.7 — Trading and AI negotiation

- All trade dialogs are confined to the white board interior, leaving every perimeter space visible.
- Two-sided trade editor with a legal acting seat and partner selector, multiple deeds and held jail-release cards per side, and separate direct cash fields.
- Select a row and Add/remove selected (or double-click). Mortgage markers are retained, with per-deed retain/redeem elections for the historical mode. Fixed redemption/deferral modes are calculated automatically by the engine.
- Review both sides before submission: the upper section shows only the proposed deeds, jail-release cards and cash each player gives. A separate lower financial-details section displays before/after balances, mortgage fees, exact elections and payable amounts, building refunds and development changes. Each section scrolls independently in both columns; the layout applies equally to incoming offers, outgoing reviews and counteroffers.
- Incoming offers open a review dialog at the human recipient's decision. Accept (Y), Reject (N), or Counter (C). Closing leaves the same offer pending; Review reopens it. Counter reverses the existing bundles and carries over mortgage elections; cancelling returns to the unchanged original offer. Sending validates the offer ID, role and exact preview; only accepting transfers assets.
- AI negotiation uses the same calibrated candidate search and scoring. Coarse policy result categories (acceptable, complete group, debt funding, building capital, unacceptable or unavailable) feed short difficulty-dependent text in the log and incoming counteroffer review. No valuation scores, thresholds or private settings are exposed; no additional RNG is consumed.
- Debt and auction-specific financial dialogs remain 5.8.

## Verification

The application test exercises multi-deed and jail-card exchange, mortgage elections, stale preview and offer ID rejection, wrong actor rejection, and atomic settlement after a counter. The SDL smoke scenario checks trade-dialog containment at four canvas sizes, selects multiple assets from both columns, reviews the transfer costs, sends, reviews the incoming offer, cancels and resubmits a counter, and accepts via Y. An AI counter regression compares the decision and serialized state with and without presentation reasons.

Manual acceptance: assemble a trade with multiple deeds, cash and cards; review a mortgage transfer and change its election; reject, counter and accept offers; verify cash, deed ownership and card counts change only upon acceptance. Confirm long offer lists scroll and the board returns to the original phase.
