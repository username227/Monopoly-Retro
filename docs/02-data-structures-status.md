# Phase 2 — data structures, initial checkpoint
2026-12-23. Static review of local Ghidra decompiled.c, not runtime verified. Phase incomplete.
## Player storage
Address formula DS:(index*0x20d + displacement), stride 525 bytes. Initialization at export lines 30835–30853 loops index 1 through 6. Treat 0x3c74 as name-field anchor, not proven record start.
| Displacement | Relative to name | Width | Meaning |
|---|---:|---:|---|
| 3c74 | 0 | 81 | Pascal name, capacity 80 (line 25042 bounded assignment) |
| 3cc9 | 55h | 4 | signed cash, low/high words at 3cc9/3ccb; initialized from signed word DS:5e86 |
| 3ccd | 59h | 2 | counter, candidate jail-card count, transfer at 20980; pending |
| 3ccf | 5bh | 2 | jail state/counter, increment at 2592 |
| 3d0f | 9bh | 1 | eliminated flag candidate; set at 20968, cleared on initialization |
| 3d16 | a2h | 1 | computer-controlled flag candidate; selection at 25008–25042 |
Other initialization clears words 3cc5,3cc7,3d12,3d14,3e7c and bytes 3cd1,3cd2,3d1a. Meanings not yet established.
## Other arrays
Board indexed 0..39 (lines 30860–30868), stride 0x86 (134); name field displacement 2784, bounded capacity 30 (30070,30159). Two card arrays use 0xa7 (167) byte records; one-based addresses index*167-0x47 and index*167+0x134b, counts DS:5d10 and 5d12 respectively. Whole-record swaps observed at 30817–30831. Which deck is which remains unverified.
## External formats
Inspected adam.ai, property.usa and monopoly.usa in original archive. AI fields Name, Property Order, Cheat, Observant, Sell, Luck, Stupid, Unmortgage. Property rows have group, ordinal, three quoted names/abbreviations, seven numeric fields (purchase price and six rent-like values; tax rows use different semantics). Default config uses section header and key/value currency. Preserve original bytes locally; do not commit original assets.
## Pending
Verify field offsets against assembly, identify all player fields, exact array boundaries, property/card layouts, settings, save format and function cross references. No C++ struct ABI or parser claimed complete. This is a partial Phase 2 checkpoint.

## 2026-12-23 — structural evidence continuation

See [02-data-structure-evidence.md](02-data-structure-evidence.md) for the verified static geometry, typed save-file record framing and reproducible function inventory. The save/load-style whole-record copies establish the record starts, sizes, bounds and stored slot counts. The 18,615-byte saved record has a 53-byte header followed by contiguous player, board, two card and auxiliary regions. The nominal ten-record file size of 186,150 bytes remains a prediction until tested on an actual generated save. The paired exports and inventory agree on all 345 function entries, and the new index flags 126 distinct non-runtime-segment functions with at least one literal stride hint. Five synthetic indexer tests passed.

**Status: advanced static storage analysis, not complete Phase 2.** This checkpoint does not resolve all field semantics, exact file grammar, settings, or DOS execution behavior. It contains no game implementation or original game assets.
