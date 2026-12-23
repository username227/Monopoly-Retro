# Executable analysis — preliminary

Research date: 2026-12-22. Source: static inspection of the original DOS game package, without source code. These notes have not been validated with a DOS debugger or a patched build.

## Identity and format

- Game identifies itself as **Monopoly for DOS, version 1.4**, by **Adam Stevens**, dated **January 1998**.
- The DOS executable is approximately **278,848 bytes**.
- Executable format: 16-bit x86 DOS MZ; no obvious executable packing or obfuscation found in the initial inspection.
- Approximately **8,978 relocation entries** were observed in the MZ header.
- The game's own documentation reportedly describes an implementation in **Pascal**, with more than 20,000 lines of original source. The binary contains signs consistent with the Borland Pascal runtime family. Exact compiler version is **not confirmed**.
- Computer opponent personality configurations, property values, and Chance / Community Chest data are held in external files. Do not assume the game logic is implemented in those files.

## Tentative internal structures

- Player-record size observed: **525 bytes**.
- Player cash appears to use a **signed 32-bit** integer rather than a 16-bit counter.
- A principal move/turn counter appears to be **32-bit**.
- All field mappings remain tentative until dynamically checked.

## Identified text in executable

The following **file offsets** were recorded during static inspection (hexadecimal). These are not DOS runtime addresses and are only meaningful for the inspected executable:

| File offset | Text / context |
| --- | --- |
| `0x2AD14` | `Trade whist in jail` |
| `0x2B8FC` | `Ammount` |
| `0x3EFA8` | `initally` |
| `0x3EDFA` | `Inital amount of cash` |
| `0x27C96` | `offered up for action` (auction typo; verify exact surrounding UI context) |

The executable appears to use Pascal-style length-prefixed strings in some locations. **Do not blindly overwrite text**: longer replacements can corrupt adjacent data or require relocating strings and modifying references.

## Candidate logic sites

The following offsets were identified by static disassembly but **are not ready-to-apply patch instructions**:

| File offset | Preliminary observation |
| --- | --- |
| `0x130DB` | Compares a jail-related word at `[di+0x3ccf]` with `5`; conditional branch to `0x130E5` leads toward a compulsory-payment / card-use path before another dice roll. Requires control-flow verification. |
| `0xA172` | Candidate check associated with an undocumented 10,000-move anti-stalemate action. |
| `0x1BC1F` | Candidate cash reset in the same 10,000-move routine. |

The jail counter's meaning and timing must be traced before modifying its threshold. In particular, allowing an additional roll must still enforce payment after an unsuccessful third roll.

## Limits of the analysis

These findings do **not** establish a tested fix, byte-level patch, accurate source reconstruction, or a definitive explanation for the observed long-running-game bankruptcy. No original binary is included in this repository.
