# Checkpoint 5.1 — SDL3 application foundation

This checkpoint establishes an independently implemented graphical **diagnostic
application**, not the final user interface or a complete playable GUI. No
original executables, images, fonts, sounds or other original assets are used.

## Architecture

- `property_game::engine` remains authoritative for rules, state, RNG, decisions
  and save formats; no SDL dependency.
- `property_game::application` is a platform-neutral controller owning one
  `GameState`. It validates the current acting seat and offered actions before
  dispatching human choices, and takes at most one AI action per update.
  Interactive hosts enable existing transaction windows at new-game creation.
- `monopoly-gui` owns the SDL lifetime, event polling, rendering and
  monotonic clock. A plain diagnostic surface uses SDL debug text, with no
  external fonts or art. It is disposable as visual scaffolding, but the
  controller is reusable.
- Every dispatched decision produces an ordered presentation event containing
  public before/after snapshots and actual dice/movement results where returned
  by the engine. AI step reporting is optional and does not change strategy,
  RNG or serialization. Clock-driven changes also produce events.
- The engine receives actual elapsed milliseconds independent of animation
  preferences. The controller never sleeps or runs an unbounded AI loop.
  Consuming an event and expiring its presentation delay unlocks the next
  action. Frame pacing is separate from game time.
- Five presentation speeds default to Normal; their initial delays are 0,
  100, 300, 600 and 1200 ms respectively. Auctions use a one-second interval.
  Preferences are not part of the authoritative game/save. Preference storage
  and the full options dialog belong to subsequent interface work.
- Game replacement clears presentation events and timing. The UI does not
  announce pending rent evasion; full challenge timing, disclosure and
  interaction changes remain subsequent engine/UI integration work.
- No game/card definitions, save format, rule defaults, CLI or simulator
  behavior are changed. The original archive branch is untouched.

## Build

The default CMake configuration remains headless. Enable the GUI explicitly:

```sh
cmake -S . -B build -DPROPERTY_GAME_BUILD_GUI=ON -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

An installed SDL3 >= 3.2 is preferred; otherwise CMake fetches the selected
3.2.10 release and builds SDL statically. Set
`PROPERTY_GAME_FETCH_SDL3=OFF` to require the system dependency. The Arch
development PKGBUILD uses system SDL3 and Catch2, enables GUI/tests, and
installs the existing CLI and simulator as well as the new graphical binary.
The repository is private, so package source retrieval requires the user's
existing GitHub credentials. It has a branch variable for development testing.

## Manual acceptance (pending owner test)

Run `monopoly-gui` (or the build-tree binary). Confirm:

1. Window opens, redraws, resizes and closes without hanging.
2. SPACE rolls for order; the actual dice are displayed. AI rolls proceed
   automatically; the application stops for the local player's next decision.
3. Balances and locations update as the engine progresses. UP/DOWN selects an
   offered action, ENTER confirms it. SPACE performs safe ordinary progress
   when offered; it does not purchase or declare bankruptcy automatically.
4. F1–F5 changes presentation speed; restarting with R clears the old demo
   state and preserves the in-memory preferences. ESC closes.
5. Headless CLI and simulator remain executable.
6. Verify operation on the user's actual desktop renderer; the automated SDL
   smoke test uses the dummy video driver and a software renderer.

The diagnostic screen has no final board, mouse-driven menus, complete setup
or trade UI, saving controls, persistent preferences, sound or production
typography. These are not claimed as completed in checkpoint 5.1. The new
controller tests cover per-action routing, exact state/RNG equivalence,
once-only event consumption, legal-action filtering, replacement, clock and
auction pacing. The four native CI configurations enable SDL3 and run the
complete existing suite plus these tests and the SDL smoke test.

## Manual acceptance follow-up — trade initiative and executable names

The owner successfully built the Arch package and ran the graphical application.
Manual testing revealed three unsolicited offers in four moves. One offer per
approximately five completed moves is a calibration target, not a cooldown,
probability, maximum offer count or engine rule.

Voluntary initiative now requires completion, meaningful progress in an already
held property group, or material relief of an actual liquidity shortage. Both
parties must have positive strategic surplus proportional to the assets being
exchanged. Thresholds are lower for group completion (especially reciprocal
completion), higher for speculative partial progress, and intermediate for
liquidity relief. Receiving an unsolicited offer and genuine debt rescue retain
their existing decision paths; human trade legality is unchanged.

The latest rejected unsolicited asset offer for each directed seat pair and
strategic objective is remembered in native saves (v13, with migration of
v1–v12). The objective prioritizes actual group completion and existing group
progress rather than incidental deeds in a compensation bundle. Reopening it
requires a changed target group, a material change in recipient liquidity, a
substantially better price, or a new reciprocal completion. Simply cycling
different compensation bundles is not a sufficient reason. Genuine debt
emergencies and valid counters are not blocked. No elapsed-move threshold
or random lottery was added.

Reproducible aggregate four-AI comparison, historical preset, seed 101–112,
30,000 action ceiling, native transaction windows enabled:

| Version | Completed/capped | Moves | Initiated offers | Offers / 100 moves |
|---|---:|---:|---:|---:|
| Before | 12/0 | 1,777 | 1,516 | 85.31 |
| Strategic initiative + objective-aware rejection memory | 12/0 | 1,564 | 233 | 14.90 |

This is one proposal per 6.71 completed moves across the table, including
emergency offers. In a second manual-controller simulation, twelve two-seat
games (seeds 101–112, first 30 completed moves, one Normal AI, one scripted
human prioritizing purchases and rejecting every trade) produced 75 unsolicited
proposals over 360 moves: one per 4.80 moves. Across the first four moves of each
game, there were just two proposals in total and no game had more than one.
Reproduce using:

```sh
monopoly-simulate 12 101 30000 natural
monopoly-simulate 12 101 30000 mixed-human
```

In `mixed-human` mode, the action limit still applies and each run stops
after 30 completed moves (or earlier if the game ends). Results are aggregate, not per-seat guarantees; game paths
change with policy. The small seeded run is not a new difficulty calibration
or a substitute for mixed human/AI manual testing. Counteroffers are counted
separately. Baseline and revised engine were compiled locally using GCC 14.2
and optimization; the normal CMake/SDL3/Catch2 matrix is verified separately.

Final executable names: `monopoly`, `monopoly-gui`, `monopoly-simulate`.
The Arch package is `monopoly-git` and conflicts with the old development
package to prevent keeping obsolete executables installed. The development
PKGBUILD defaults to the 5.1 branch and SSH authentication for this private
repository.

### Early-game acquisition opportunity cost

Voluntary AI trade initiation now requires additional surplus while the bank
still holds many unpurchased deeds. The premium scales with the square of the
unowned deed fraction, tapering toward zero as the market fills; partial group
progress requires the highest extra surplus, unilateral completion less, and
liquidity relief less still. Reciprocal group completions and funded debt
rescues retain their existing thresholds. Responses to incoming trades and
counters are unchanged. No turn limit, cooldown or random gate is used.

With the same mixed-human test above, the revised policy produced 67 offers
over 360 moves (one per 5.37 moves), and zero offers in the first four moves
across all twelve games, down from two. A regression test verifies that a
marginal deal with five deeds owned is declined but becomes eligible when
bank supply is lower, holding the transaction itself constant.
