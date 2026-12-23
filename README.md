# Native property-trading game

A standalone C++20 game project with an independent rules engine and a planned retro graphical interface. The current executable is a board inspection and setup tool, **not yet a playable game**.

See the [development roadmap](docs/development-roadmap.md), [functional specification](docs/functional-specification.md), and [acceptance plan](docs/phase-1-acceptance.md).

## Build and test

Requirements: CMake 3.21+, a C++20 compiler, and Git if Catch2 must be fetched. On Arch Linux, the `base-devel`, `cmake`, `git` and `catch2` packages provide the standard tools. On Windows, use Visual Studio 2022 C++ Build Tools and CMake.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure --no-tests=error
```

Run `./build/property-game --version` on Linux (default single-config generator), or `build\Debug\property-game.exe --version` on Windows (Visual Studio generator).

Inspect the US board and initialize a game:

```sh
./build/property-game --board
./build/property-game --new-game Alice Bob
./build/property-game --start-game 42 Alice Bob
```

The setup command stops before starting-order rolls. The seeded start command rolls for order, including tied highest rerolls, and announces the first player. Neither command plays a complete game.

Tests use Catch2 v3.8.1 or a compatible newer v3 installation. If unavailable, CMake fetches the pinned v3.8.1 commit. Use `-DPROPERTY_GAME_FETCH_CATCH2=OFF` to require an existing installation or `-DBUILD_TESTING=OFF` to build only the engine and CLI without a test dependency. CI exercises Linux and Windows Debug and Release builds with warnings treated as errors in first-party targets.

## Structure

- `include/property_game/` — public, presentation-independent engine interfaces.
- `src/engine/` — native engine library, board/profile definitions, initial game state and checked money primitives.
- `src/cli/` — command-line front end.
- `tests/` — Catch2 unit tests; CLI smoke tests via CTest.
- `docs/` — Phase 1 specification and research history (unchanged).

The initial version number, 0.1.0, is a development identifier, not a release. No original code, executable or artwork is required. Checkpoint 2.2 adds the 40-space US geographic/economic profile, typed deed rent schedules, regional tax metadata, stable player/space/group IDs, initial ownership and configurable bank/building inventories. Player controller selections are recorded, not executed. Data is internally structured for later regional/custom import; no import UI or persistence is implemented yet. A finite money supply must fund every starting balance and aggregate starting cash must fit signed 64-bit arithmetic even when the bank is unlimited. Checkpoint 2.3 implements seeded SplitMix64 dice (with rejection sampling, two independently sampled faces, and a controlled-roll test hook), starting-order tie rounds, forward movement, GO salary and jail/turn rules. Explicit turn phases keep unresolved property/tax/card landings pending; only GO, Just Visiting and inactive Free Parking can be settled by the no-action resolver. An unfunded mandatory jail fine preserves its roll and pauses for debt resolution (financing will be implemented in checkpoint 2.7). Get Out of Jail cards are checkpoint 2.8. Salary shortages in finite-bank mode are returned explicitly; no currency is minted. Turn commands currently stage a copy of game state before committing, ensuring invalid commands or overflow leave cash, turn, position and RNG unchanged. The next checkpoint implements ordinary property transactions and taxes.

The economic values were cross-checked against [classic property reference data](https://en.wikibooks.org/wiki/Monopoly/Properties_reference): Baltic Avenue one-house rent 20, Marvin Gardens base rent 24 (older editions used 22), Connecticut Avenue spelling corrected. No original code or assets are bundled.
