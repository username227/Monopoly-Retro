# Phase 2 — static data layout and archival save framing

2026-12-23. Research continuation from `912b50fbb43b8cce6dc14ad259ceeb47306d27f0`. This document describes storage geometry and evidence, not game implementation. No original executable, decompiler body, game text or asset is included.

## Inputs and method

| Local input | SHA-256 |
|---|---|
| monopoly.zip | 5da2568f78a1d642b496b16891dc45549e6b2e69c75fc33546f11ea3c2819f9a |
| monopoly.exe | e4c569b08985949327b0740565d8e62977e58d5da765a99c32dfbfd9d297a316 |
| functions.txt | 068f1bffd2573027a6562b6898225a40a5573e96ba9df83c963201bfec5b6286 |
| code-export.tar.gz | 11b0478d47f82a7a9c27cb21373ee73a3384eac498416bfba3a696c6a9d1203a |
| decompiled.c | 03acf03f3f9feecbce9202f12f007085836275e3c09a7d35b83e9a813203519d |
| disassembly.txt | 57487f757bedd745da82cd71b300b724179ea2232da36f723cdd40c27210ba68 |

Ghidra's displayed segment:offset is an export label; the disassembly also contains alternate segmented spellings of linear addresses. Do not treat them as separate code or use DS displacements as executable file offsets. Line numbers refer to the exact hashes above. Whole-object data structure copies offer stronger boundary evidence than an isolated multiply or decompiler-derived type.

The static index in [phase2-function-index.tsv](../research/phase2-function-index.tsv) reconciles function addresses and names across the three exports. It records header line numbers, warning-line counts and literal multiplication hints, not source bodies.

| Literal stride | Functions with matching C lines | Matching C lines |
|---|---:|---:|
| 525 (0x20d) | 105 | 1209 |
| 134 (0x86) | 75 | 1101 |
| 167 (0xa7) | 10 | 35 |

126 distinct non-4976 functions contain at least one of these three hints. There are 58 warning lines in 17 detected functions. All three exports agree on the 345 detected function addresses and names, 99 of them at segment label 4976 and 246 elsewhere. Counts are not distinct field references, unique operations, or proof that no routines were missed. Literal matching misses register-derived or strength-reduced accesses and can include unrelated arithmetic.

Reproduce using local exports:

```sh
python3 research/audit_ghidra_exports.py functions.txt decompiled.c disassembly.txt \
  --stride 0x20d --stride 0x86 --stride 0xa7 > phase2-function-index.tsv
python3 research/test_audit_ghidra_exports.py
```

Tests on invented inputs cover matching address/name lists, line counts, mismatched addresses and names, duplicate headers and invalid stride. Five tests passed; the real input produced 345 rows.

## DS ranges: whole-object copy evidence

At disassembly labels 300a:7c5a–7c81, 7c94–7cbb, 7cce–7cf5, and 7d08–7d2f the program copies objects of fixed size. These correspond to export C lines 26582–26601. Corresponding copies in the other direction are shown at lines 26855–26873. This gives evidence for the base of each object in memory rather than only a name-field anchor.

| Region | Index | DS half-open range | Bytes per entry | Entries copied |
|---|---|---|---:|---:|
| First card region | 1–30 | 0060–13f2 | 167 | 30 |
| Second card region | 1–30 | 13f2–2784 | 167 | 30 |
| Board region | 0–39 | 2784–3c74 | 134 | 40 |
| Player region (saved entries) | 1–6 | 3e81–4acf | 525 | 6 |
| Auxiliary table | 1–8 | 4ad0–4af0 | 4 | 8 |

Card-region starts also occur directly at assembly labels 1b60:0c2d and 1b60:0c43. The player name-field anchor 3c74 is additionally used without an index in decompiled lines 25051–25052; this supports an index-zero storage slot in the address range 3c74–3e81. The save copy excludes it. The seven-slot address geometry ends at 4acf (exclusive), leaving one byte before the auxiliary table. Its meaning is unverified.

This supersedes the earlier tentative statement that the board and player name anchors might not be record starts. The copies begin there (with the appropriate index term). The earlier board loop citation should be 30879–30883; stronger evidence is the copy described above. The 6 active player slots are copied even when actual player count is smaller; the 30-entry deck capacities are distinct from current counts. No meaning is assigned to unused entries or padding.

Additional static cross-checks:

- Player signed cash initialization is corroborated by assembly 300a:ed33–ed47: two word writes following signed extension of a word. The following initialization writes confirm widths (not semantics) of the other offsets from the initial checkpoint.
- The board name and two auxiliary text fields are assigned bounded Pascal strings in assembly 300a:d192–d1e9 and C lines 30070–30072. The first has capacity 30; the other two each have capacity 6. A length prefix is separate from the characters. This does not establish the encoding of arbitrary external files.
- A stored index-zero player name and another two-byte field are evident at C lines 25051–25052. Do not infer that index zero is a normal active player.

## Saved-data container framing

Static typed-file open/creation passes record size 0x48b7 at 300a:7826, 783e, 7927, 7bfa, 7c0e, 8085 and 84e9 (C lines 26431–26841). Phase 1 identifies the applicable runtime routines as typed-file open/reset and rewrite, read-one-record and write-one-record. Loops in C lines 26433–26471 initialize or read ten records. The copy loop's stack destination starts provide independently matching internal offsets for the four regions and the auxiliary table. All ranges in the following table are relative to the saved record, not DS.

| Block | Offset (hex) | End exclusive (hex) | Bytes |
|---|---|---|---:|
| Header / non-array fields | 0000 | 0035 | 53 |
| Six player objects | 0035 | 0c83 | 3150 |
| Forty board objects | 0c83 | 2173 | 5360 |
| First thirty card objects | 2173 | 3505 | 5010 |
| Second thirty card objects | 3505 | 4897 | 5010 |
| Eight auxiliary entries | 4897 | 48b7 | 32 |

Arithmetic closes exactly: 53 + 3150 + 5360 + 5010 + 5010 + 32 = 18615 (0x48b7). Ten such records give a predicted nominal data-file size of 186150 bytes, subject to verification against an original save produced by the executable. Header length and block boundaries are static findings; the file itself has not been captured, and no serialization implementation or save-file writer is provided.

## Associated text files: archival properties

The supplied archive contains four AI profiles, four card text files, two property text files and two small regional configuration files. All inspected examples use CRLF line endings. The UK configuration contains one non-ASCII byte; the remaining inspected data files contain ASCII bytes only. Preserve original bytes rather than converting encoding or newlines automatically. Line counts (including comments and empty lines) vary by file; they are not a record count. No original configuration values, card text, or board content are embedded here.

## Confidence and remaining gaps

- **Statically corroborated:** export inventory; major region bases, stride, capacity and whole-object copy bounds; save record framing.
- **Provisional:** nominal on-disk container size until a real file is captured; whether every layout field is present in all saved game versions; original meanings of candidate fields listed in the initial checkpoint.
- **Unverified:** every individual field's semantic type; all settings and their interactions; interpretation of reserved bytes; complete external grammar; round-trip or DOS execution tests.

This is a structural research checkpoint, not a complete recovery of every data field or a runnable game. No function implementation, game-specific code conversion or original asset has been added.
