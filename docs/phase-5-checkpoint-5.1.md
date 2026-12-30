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
- `property-game-gui` owns the SDL lifetime, event polling, rendering and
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

Run `property-game-gui` (or the build-tree binary). Confirm:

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
