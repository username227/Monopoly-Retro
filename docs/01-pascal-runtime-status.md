# Phase 1 — Pascal runtime status

2026-12-23, cumulative checkpoint. **Static study of the original 99 detected generic Pascal runtime entries is complete; full original-runtime execution equivalence is not established.** This document supersedes the initial checkpoint, not the preserved evidence.

## Deliverables and coverage

| Checkpoint | Distinct entries | Content |
|---|---:|---|
| [First](runtime-recovered-logic.md) | 16 | RNG, strings, error checks, memory helpers |
| [Second](runtime-recovered-logic-02.md) | 20 | Insert/Delete, integer multiplication, diagnostics, text-file operations |
| [Third](runtime-recovered-logic-03.md) | 63 | Startup/termination, text and binary I/O, command-line handling, Real48 math and numeric text conversions |
| Total | 99 | Exact unique address inventory coverage verified |

The earlier 37/99 figure was an arithmetic error (16+20=36). Coverage script verifies that the three sets are disjoint and exactly equal to the 99 entries in functions.txt, rather than just counting lines. The third checkpoint also identifies additional alternate entries, internal callbacks, and shared tails outside the initial inventory. A number of contracts, notably Real48 rounding/overflow, remain provisional. Labels are descriptive candidates, not original symbols.

## Reproducible tests and code

- [Portable generic C++17 runtime reference](../research/pascal_runtime_reference.hpp): bounded LCG, byte-string operations, Real48 encoding and mathematical integer conversions, not a complete runtime.
- [Host-side test](../research/pascal_runtime_reference_test.cpp): compiled with strict warnings and undefined-behavior sanitizer. Passed 70,000 bounded RNG comparisons using an independent 16-bit-limb model, fixed seed and zero bound, string edge cases and Real48 encode/decode/integer conversion cases. No sanitizer diagnostics.
- [Coverage check](../research/check_runtime_coverage.py): passed against the user's pinned Ghidra inventory.
- [Analysis and test reproduction](../research/README.md), including generic Ghidra function inventory exporter.
- Previous commits: ede4e3f (first logic checkpoint), d1cf963 (second checkpoint). New phase checkpoint adds the remaining contracts and portable test code; original asset/code exports remain local.

## Inputs
Archive SHA256: 5da2568f78a1d642b496b16891dc45549e6b2e69c75fc33546f11ea3c2819f9a
Executable SHA256: e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316
Export archive SHA256 (reverified): 11b0478d47f82a7a9c27cb21373ee73a3384eac498416bfba3a696c6a9d1203a

Ghidra 12.2, project ~/Dev/Monopoly-Ghidra/Monopoly, x86:LE:16:Real Mode. 345 detected functions, 99 in 4976. File offset = 0x8c70 + (segment - 0x1000)*16 + offset. Equivalent segmented addresses possible. Local exports functions.txt, export/disassembly.txt, export/decompiled.c. No raw exports committed.

## Findings
DS initialized to 4b47h; DS:003c I/O error, DS:003e/0040 RNG low/high words, DS:004c CPU class. Short strings length-prefixed, maximum 255. Real48 six-byte floating point. DOS file operations INT 21h.
RNG static result: state = state * 0x08088405 + 1 modulo 2^32; bounded result high 32 bits of unsigned state times 16-bit bound. Low multiplier 8405h reverified at file offset 43bcdh; upper word 0808h established by the word-arithmetic decomposition. The portable reference and independent limb test agree; no DOS execution comparison. Randomize uses INT 21h AH=2Ch CX/DX. Verify exact sequence, zero bound, seed semantics before implementation.

## Registry (99 entries)
| Address | Bytes | References | Candidate purpose | Static confidence |
|---|---:|---:|---|---|
| 4976:0000 | 177 | 1 | Runtime startup | high |
| 4976:00b1 | 37 | 1 | CPU generation detection | high |
| 4976:010f | 4 | 6 | Error/termination trampoline | medium |
| 4976:0116 | 218 | 2 | Runtime termination and cleanup | high |
| 4976:01f0 | 14 | 4 | Print zero-terminated diagnostic string | high |
| 4976:01fe | 12 | 1 | Print decimal byte | high |
| 4976:020a | 14 | 2 | Print decimal digit and return remainder | high |
| 4976:0218 | 7 | 2 | Print hexadecimal word entry | medium |
| 4976:021f | 11 | 1 | Print hexadecimal byte | high |
| 4976:022a | 8 | 1 | Print hexadecimal digit | high |
| 4976:0232 | 7 | 4 | DOS direct console output | high |
| 4976:028a | 7 | 13 | IOResult read and clear | high |
| 4976:0291 | 14 | 906 | I/O error check | high |
| 4976:02cd | 24 | 205 | Stack overflow check | high |
| 4976:02e6 | 83 | 10 | Assign text file | high |
| 4976:0364 | 5 | 8 | Reset text file | high |
| 4976:0369 | 5 | 4 | Rewrite text file | high |
| 4976:036e | 76 | 1 | Append/common open | high |
| 4976:03be | 60 | 10 | Close text file | high |
| 4976:03fa | 17 | 3 | Invoke text callback and store error | high |
| 4976:0499 | 94 | 5 | Buffered text input | high |
| 4976:04f7 | 79 | 4 | Write padding spaces | high |
| 4976:0546 | 87 | 4 | Write buffered bytes | high |
| 4976:059d | 30 | 7 | ReadLn candidate | medium |
| 4976:05dd | 33 | 140 | WriteLn CR/LF | high |
| 4976:05fe | 27 | 720 | Text output completion/flush | high |
| 4976:0619 | 14 | 5 | Text buffer callback +14h | high |
| 4976:0627 | 14 | 3 | Text buffer callback +18h | high |
| 4976:0635 | 70 | 0 | Read character | high |
| 4976:067b | 75 | 121 | Write character with width | high |
| 4976:06c6 | 35 | 6 | Read short string | medium |
| 4976:0701 | 44 | 739 | Write short string with width | high |
| 4976:072d | 55 | 0 | Read signed integer | high |
| 4976:0789 | 52 | 158 | Write signed integer with width | high |
| 4976:07bd | 57 | 0 | Read Real48 text | medium |
| 4976:081b | 75 | 3 | Write Real48 formatting | medium |
| 4976:0875 | 23 | 6 | Text input predicate unresolved | medium |
| 4976:08b1 | 59 | 8 | Assign binary file | high |
| 4976:08ec | 9 | 6 | Reset binary file | high |
| 4976:08f5 | 92 | 4 | Rewrite/common open | high |
| 4976:096d | 37 | 9 | Close binary file | high |
| 4976:0992 | 15 | 3 | Check binary open mode | high |
| 4976:09a1 | 7 | 6 | Read binary record | high |
| 4976:09a8 | 47 | 4 | Write binary record/common transfer | high |
| 4976:0a3f | 48 | 0 | Seek binary record | high |
| 4976:0a6f | 23 | 1 | Erase file | high |
| 4976:0a87 | 92 | 2 | Rename file | high |
| 4976:0ae3 | 79 | 2 | ParamStr | high |
| 4976:0b32 | 7 | 4 | ParamCount | high |
| 4976:0b39 | 50 | 2 | Command-line token scanner | high |
| 4976:0b6b | 24 | 55 | Forward memory copy | high |
| 4976:0b83 | 61 | 8 | 32-bit multiplication | high |
| 4976:0c98 | 26 | 1554 | Short-string assignment | high |
| 4976:0cb2 | 36 | 432 | Bounded short-string assignment | high |
| 4976:0cd6 | 65 | 5 | Copy substring | high |
| 4976:0d17 | 44 | 660 | Concatenate short strings cap 255 | high |
| 4976:0d43 | 70 | 14 | Pos substring search | high |
| 4976:0d89 | 43 | 97 | Lexicographic string comparison | high |
| 4976:0db4 | 18 | 162 | Char to short string | high |
| 4976:0de1 | 95 | 10 | Insert substring | high |
| 4976:0e40 | 111 | 31 | Delete substring | high |
| 4976:0f96 | 4 | 2 | Real48 subtraction entry | high |
| 4976:0f9a | 195 | 3 | Real48 addition core | high |
| 4976:105d | 258 | 2 | Real48 multiplication core | high |
| 4976:1160 | 119 | 3 | Real48 division core | high |
| 4976:11d7 | 23 | 1 | Real48 comparison helper | medium |
| 4976:11ee | 19 | 2 | Real48 magnitude comparison | medium |
| 4976:1201 | 60 | 2 | Signed long to Real48 | high |
| 4976:123d | 110 | 2 | Real48 to signed long core | high |
| 4976:12ab | 6 | 12 | Real48 add wrapper | high |
| 4976:12b1 | 6 | 1 | Real48 subtract wrapper | high |
| 4976:12bd | 6 | 17 | Real48 multiply wrapper | high |
| 4976:12c3 | 22 | 100 | Real48 divide wrapper | high |
| 4976:12cd | 4 | 1 | Real48 compare wrapper | medium |
| 4976:12d1 | 4 | 114 | Signed long to Real48 wrapper | high |
| 4976:12d5 | 8 | 5 | Trunc Real48 candidate | high |
| 4976:12dd | 14 | 67 | Round Real48 candidate | high |
| 4976:12f7 | 10 | 1 | Real48 add preserving registers | medium |
| 4976:1315 | 10 | 1 | Real48 divide preserving registers | medium |
| 4976:1384 | 95 | 1 | Real48 square root candidate | medium |
| 4976:176a | 29 | 111 | Random bounded integer | high |
| 4976:17c7 | 54 | 1 | Advance 32-bit RNG | high |
| 4976:17ff | 13 | 2 | Randomize DOS time | high |
| 4976:180c | 28 | 2 | Signed long decimal formatting | high |
| 4976:1828 | 32 | 3 | Unsigned integer radix formatting | high |
| 4976:1848 | 167 | 3 | Parse signed decimal/hex integer | high |
| 4976:18ef | 236 | 1 | Real48 text formatting | high |
| 4976:19db | 12 | 4 | Fetch decimal digit or zero | high |
| 4976:19e7 | 139 | 1 | Real48 to decimal digits | high |
| 4976:1a72 | 172 | 1 | Parse Real48 text | high |
| 4976:1b1e | 62 | 2 | Accumulate decimal digits | high |
| 4976:1b5c | 80 | 3 | Scale Real48 power of ten | high |
| 4976:1be8 | 78 | 3 | Real48 multiply by ten | high |
| 4976:1c36 | 75 | 59 | Str integer to Pascal string | high |
| 4976:1c81 | 49 | 13 | Val Pascal string to integer | high |
| 4976:1cb2 | 36 | 2 | Move overlap-aware | high |
| 4976:1cd6 | 20 | 1 | FillChar | high |
| 4976:1cea | 19 | 48 | UpCase ASCII | high |
| 4976:1cfd | 18 | 1 | Zero global data at startup | high |


## Remaining verification and scope

- The 99-row initial inventory now has behavioral contracts, not 99 complete C++ implementations. Exact arithmetic edge cases, complete ABI/caller annotations, DOS interrupt/file-device behavior, and unlisted runtime functions (including other CRT/math library segments) remain unverified. Tests run on the native portable reference, not the original DOS executable.
- Ghidra 12.2 automatic decompilation previously completed for 345 detected functions; no Ghidra modification or re-export performed here. Original binary, raw decompilation and assets are not in these additions. Local analysis inputs: Ghidra project and code-export.tar.gz (hash above), functions.txt, initial-analysis.log.
- The current work is generic Pascal runtime research and interoperability documentation, not a complete recreation of the original proprietary game or its interface. Any original game built on the general runtime ideas must be independently designed.
- This records the completed static inventory milestone without falsely calling the earlier full-fidelity/runtime-validation success criterion satisfied. Earlier historical gameplay leads have not been revalidated or implemented in this checkpoint.
