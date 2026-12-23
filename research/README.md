# Generic Pascal runtime study: reference and checks

The C++ header is a small portable, independently written reference for conventional runtime primitives (bounded LCG, Pascal-style byte strings, Real48 encoding and integer conversion). It is not a full Pascal runtime or executable/game reconstruction. It deliberately leaves DOS I/O, Real48 arithmetic and other hardware-specific operations to documented contracts; no claim of bit-exact fidelity beyond the tested mathematical identities. It does not use a game binary or game assets.

Run the host-side tests (C++17):

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -O2 research/pascal_runtime_reference_test.cpp -o /tmp/pascal-runtime-test
/tmp/pascal-runtime-test
```

Result in the analysis environment: PASS, 70,000 bounded RNG arithmetic comparisons against separate 16-bit-limb formulas, fixed seed cases, zero bound, short-string and Real48 encoding/conversion cases. No sanitizer report. These are not DOS instruction execution or DOSBox differential tests.

Check address inventory coverage with an existing local Ghidra export:

```sh
python3 research/check_runtime_coverage.py ~/Dev/Monopoly-Ghidra/functions.txt
```

Result with the uploaded export: PASS, 16 + 20 + 63 = 99 distinct originally detected generic runtime entries. This does not prove completeness of disassembly or exact semantics. The extra callback/helper addresses in the third checkpoint are not counted in those 99.

The generic Ghidra Java function inventory exporter used in the earlier analysis is preserved in ghidra/ExportFunctions.java. Re-run it against your local project with -noanalysis -readOnly, e.g.:

```sh
ghidra-analyzeHeadless ~/Dev/Monopoly-Ghidra Monopoly \
 -process monopoly.exe -noanalysis -readOnly \
 -scriptPath "$PWD/research/ghidra" -postScript ExportFunctions.java \
 "$HOME/Dev/Monopoly-Ghidra/functions.txt"
```

The earlier exporter worked on the user's machine; this preserved version adds UTF-8 and cancellation checks but was not independently compiled in Ghidra here. Keep Ghidra projects, original binaries, and raw code exports local; never commit them as part of these documentation checks.
