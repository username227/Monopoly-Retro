# Monopoly-DOS-RE

Unofficial reverse-engineering and preservation research for **Monopoly for DOS v1.4** (January 1998), originally developed by **Adam Stevens**.

## Purpose

Document the original game's behavior and investigate narrowly scoped corrections to longstanding bugs while preserving its distinctive gameplay, flexible rules, customizable data files, and DOS interface.

This is a **non-commercial project intended for personal use only**. It is not affiliated with, endorsed by, or authorized by the original developer or any Monopoly rights holder.

**No original game executables, source code, configuration data, artwork, or other copyrighted game assets are distributed here.** Users must supply their own lawfully obtained copy of the original game. All rights to the original game and Monopoly intellectual property remain with their respective owners.

No open-source license has been granted for this repository. The absence of a license should not be interpreted as permission to copy, redistribute, modify, or reuse repository content except as permitted by applicable law and GitHub's terms.

## Status

**Research only — no functional patches released or runtime-verified.** The notes in `docs/` record preliminary static reverse-engineering findings. Offsets refer to a particular inspected executable and **must not be applied to another build without verification**.

## Research notes

- [Executable identification and structure](docs/executable-analysis.md)
- [Known bugs and behavior](docs/known-issues.md)
- [Research status and next steps](docs/research-log.md)

## Original game identification

- Title: Monopoly for DOS
- Developer: Adam Stevens
- Reported version: 1.4
- Reported date: January 1998
- Original distribution archive inspected: `monopoly.zip`
- Archive SHA-256: `5da2568f78a1d642b496b16891dc45549e6b2e69c75fc33546f11ea3c2819f9a`
- DOS executable examined: 278,848 bytes (see [research notes](docs/executable-analysis.md)); the exact executable hash has not yet been recorded.

These identifiers describe the locally inspected copy, not every historical release.
