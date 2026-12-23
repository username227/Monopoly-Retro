# Research log

## 2026-12-22 — Initial static inspection

- Inspected a historical `monopoly.zip` distribution of Adam Stevens' Monopoly for DOS v1.4 (January 1998).
- Recorded archive SHA-256: `5da2568f78a1d642b496b16891dc45549e6b2e69c75fc33546f11ea3c2819f9a`.
- Identified DOS MZ executable, Borland Pascal-family indicators, external AI/personality data, probable 32-bit cash fields and a move counter.
- Located several typographical errors, a candidate jail-payment control-flow site, and candidate anti-stalemate routines.
- Documented the 150-move rule separately from the possible 10,000-move intervention.
- **No binary modification or DOSBox dynamic verification completed.**

## Future verification checklist

1. Record the executable's own cryptographic hash and precise archive member path.
2. Trace the jail counter through incarceration, each roll, doubles, card usage, and forced release. Test the third attempt.
3. Confirm the 10,000-move routine, its qualifying conditions, recurrence, effects on property mortgages and improvements, and behavior after all opponents are eliminated.
4. Validate typo locations and bounds before designing a patch script.
5. If a patcher is developed, require an exact executable hash match and provide an undo path or retain the original unmodified binary.
6. Never commit original game binaries, proprietary data files, or other third-party assets.

## Project policy

Personal use, preservation, no redistribution of original game assets, no open-source license granted. The research remains preliminary until independently verified against the executable and behavior in DOSBox.
