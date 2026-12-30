# Checkpoint 5.6 — Construction, mortgages and property management

## Implementation

- Separate Buy Houses / Hotels, Sell Houses / Hotels, Mortgage and Unmortgage modes; mode selection never alternates automatically.
- Owned deeds are assigned A–Z then 1–2 in board order when the window opens (or the acting seat changes). Ineligible rows remain visible and muted. A deliberate keypress, double-click, or Apply selected executes one legal action; invalid attempts explain why. Held keys do not repeat transactions.
- Cash, bank house/hotel inventory, actual transaction prices and current development/mortgage state update in the same dialog. The application stages and validates actions through the existing engine; no construction or finance rules were reimplemented in the GUI.
- A pending human deed purchase permits only mortgages by the engine-authorized financing player. Closing the dialog restores the same purchase decision, with its affordability recalculated; no automatic purchase or auction. Debt and auction financing remain scheduled for 5.8.
- Original shaded green house and red hotel silhouettes occupy widened street color bands. Railroad and utility bands match the street-band thickness while retaining their existing colors; they do not display buildings. Names, horizontal prices and standing token areas retain fixed positions; piece packing adapts to the number of houses. Final visual proportions remain part of 5.16.
- Arch package branch and repository URL now point to the renamed Monopoly-Retro project; consumer warning policy and installed executable names remain unchanged.

## Verification

Application tests cover unauthorized actors and operations, mortgage funding of an otherwise unaffordable purchase, holding the pending decision across dialog closure, and final explicit purchase. GUI smoke covers keyboard financing, stable assignments, held keys, explicit construction versus sale mode, even-building restrictions, and crowded developed properties at supported logical sizes.

## Manual acceptance

- Build and sell houses on a complete group using alternating property shortcuts. Confirm even-building restrictions, stable letters, disabled rows and immediate bank/cash updates.
- Mortgage and redeem from the ordinary mortgage window. During an unaffordable acquisition, mortgage eligible holdings and close; verify Yes becomes available only if the purchase is affordable.
- Inspect developed properties at windowed and fullscreen scales, including four houses, a hotel, and multiple standing tokens. Verify color-band contrast and name/price readability.
