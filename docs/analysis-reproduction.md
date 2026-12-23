# Reproducing analysis

Install Ghidra 12.2 on Arch Linux (pacman -S ghidra). Create ~/Dev/Monopoly-Ghidra and import a locally owned copy:
```sh
ghidra-analyzeHeadless ~/Dev/Monopoly-Ghidra Monopoly -import ~/DOS/MONOPOLY/monopoly.exe -processor 'x86:LE:16:Real Mode' -analysisTimeoutPerFile 1800 -log ~/Dev/Monopoly-Ghidra/initial-analysis.log
```
Import and save succeeded; analysis took six seconds. No applicable FID libraries. Load segment 1000h. MZ header 8c70h bytes, 8978 relocations, entry 1000:0000. Ghidra detected 345 functions. Export with Java GhidraScript using FunctionManager.getFunctions(true), entry address, body size, calling convention and reference count; use Listing.getInstructions(body,true) and DecompInterface.decompileFunction(f,60,monitor) for local assembly and pseudocode. Run scripts with -process monopoly.exe -noanalysis -readOnly -scriptPath ~/Dev/Monopoly-Ghidra/scripts -postScript SCRIPT.java OUTPUT. Preserve local project and exports; do not commit raw outputs.

## Historical research leads (not reverified)
- Jail compulsory payment branch at file 130dbh, compare counter with 5. Corrected mode should allow third doubles attempt then require payment on failure.
- Anti-stalemate: documented 150-move intervention; reported 10000-move wealth reset check a172h, cash reset 1bc1fh, potentially applies to solo play. Verify mortgages, player count and exact effects.
- Random AI reportedly generates personalities instead of selecting fixed files; Stupid candidate at 40c91h (1%); luck candidate at 40d4fh (Random(20), quota and sign). These are leads, not validated distributions. Check dice path and independence from Allow Cheating.
- AI configuration fields reported: Name, Property Order, Cheat, Observant, Sell, Luck, Stupid, Unmortgage. Preserve original format and semantics; verify all against actual files and parser.
- Hidden Cheat Menu leads retained in development-roadmap.md.
- Original executable player cash and move count reported signed 32-bit, player record 525 bytes; verify layout.
- No native implementation or runtime validation yet. See Phase 1 checkpoint for runtime candidates.
