# Known issues and unusual behavior

Research date: 2026-12-22. Distinguish reported gameplay behavior, documented design, and hypotheses from static inspection.

## 1. Compulsory jail payment too early

**Reported:** After two unsuccessful jail rolls, the game requires payment or use of a Get Out of Jail Free card before permitting a third attempt.

**Expected under the commonly used classic rule:** A player may try for doubles on three turns. If the third attempt fails, the player pays the fine and moves according to that third roll.

**Status:** Reproduced by the player's experience, with a candidate branch identified in static disassembly; not dynamically traced or patched.

**Care needed:** An apparent comparison threshold is not necessarily a safe one-byte correction. Preserve correct payment timing, doubles logic, and handling of a release card.

## 2. Typos

Observed strings in the executable include `Ammount`, `initally`, `Inital amount of cash`, `Trade whist in jail`, and `offered up for action` (likely `auction`).

**Status:** Strings identified statically; individual display locations and safe patch lengths require verification.

## 3. Automatic anti-stalemate measures

**Documented 150-move intervention:** In a particular no-progress / insufficient-property-ownership state, the game reportedly takes 90% of players' cash and returns property to the bank. This is described by the original game's documentation; it should **not** be treated as an accidental bug.

**Undocumented candidate 10,000-move intervention:** Static investigation suggests a separate routine that, if the remaining players satisfy a cash-related condition, resets active players' cash to the amount awarded for passing GO and clears houses and hotels. It is not yet established whether the routine intentionally runs in a one-survivor game.

**Reported observation:** After winning, a player left the game running at very high speed, with a $5,000 Free Parking rule and unlimited houses/hotels, and eventually became bankrupt despite owning the board.

**Working hypothesis, not proof:** A recurring wealth reset could explain how a player with extensive property holdings later fails to meet repeated cash obligations. The original cause has **not** been dynamically confirmed. House/hotel clearing, mortgages, bankruptcy timing, and the interaction with continued solo play must all be tested.

## Scope

The project aims for narrowly targeted corrections, ideally leaving historical intentional rules unchanged by default or providing explicit configuration when a change is warranted. No correction has been released.
