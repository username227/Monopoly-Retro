# Phase 1 checkpoint 6 — economic strategy evidence

Original executable SHA-256 independently checked: e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316. Original monopoly.txt lines 496–522, 545–550, 596–627 and version.txt R1.3–R1.4 reopened. Static objdump i8086 file offsets below.

## Negotiation
- Documentation: no outright sale when cash not needed, but exchanges possible; protection of sole non-brown complete group; normally avoids giving rival a set when seller has none, except reciprocal set exchange; completion premiums (Mayfair >1000, fourth station 800 are examples, not fixed prices); seller-initiated offers can attract lower bids. Sell=100 does not override strategic evaluation. Stupid overrides normal sale reluctance. Omitted preference groups are not actively pursued. R1.3c revised valuation; R1.3b changed wanted-property selection and cash-short willingness; R1.4 improved AI with no valuable holdings. R1.3 introduced mortgaging to finance construction.
- 0x1d04a–1d060 restricts a probability check to response codes 1,11,15,6. 0x1d062–1d086 calls Random(101) and compares signed Sell word DS:[player*525+3d22] against draw; when Sell < draw, 0x1d088–1d0ad remaps codes 1→17,15→16,11→12,6→5. Otherwise preserves code at this stage. Thus probability of preserving response is (Sell+1)/101 for 0–100; this is not unconditional sale probability. Exact response labels and later transaction handling pending.
- 0x1d0b1–1d0e0 draws Random(100)+50 and compares signed 32-bit player cash; below threshold enters alternate branch. This establishes a stochastic cash-short threshold 50–149, but effects of branch not fully traced.
- 0x1d27c–1d2a0 checks Never Sell byte 3d19 and cash below 20000, sets response code 3. Do not infer final sale acceptance above 20000 without decoding response codes.
- 0x1d2a0–1d2b9 checks Stupid byte 3e7e; if current response is not 1, changes it to 26. Response returned in AL. Exact text/transaction mapping pending.

## Mortgage candidates
- Documentation lines 621–624: Unmortgage=No restricts incomplete-group redemption, not complete-group redemption.
- 0x24096–240f2 tests inverse Unmortgage byte 3e7f in a mode selected by argument bp+8, clears candidate flag and scans board slots 1–39 for owner match and both board flags 27c4 and 27c1. 0x24312–24366 builds candidate list for groups below 9 with owner and both flags; 0x24368–243c8 conditionally performs another scan when inverse flag is zero. These establish distinct candidate paths. Exact flag meanings and duplicate handling require tracing; do not infer a complete redemption order from these blocks alone.

## Acceptance criteria
Test reciprocal group completion, protection of sole valuable set, fourth railroad premium, initiator-sensitive offers, low cash vs comfortable cash, Sell boundary draws 0/100 and equal threshold, Never Sell independent of probability, Stupid response override, omitted group preferences, mortgage personality with complete/incomplete groups, and financing construction by mortgaging. Exact native valuation formula not selected. No runtime tests performed. No C++ code added.
