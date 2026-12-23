# Native property-trading game

A standalone C++20 game project with an independent rules engine and a planned retro graphical interface. The current executable is a foundation smoke test, **not yet a playable game**.

See the [development roadmap](docs/development-roadmap.md), [functional specification](docs/functional-specification.md), and [acceptance plan](docs/phase-1-acceptance.md).

## Build and test

Requirements: CMake 3.21+, a C++20 compiler, and Git if Catch2 must be fetched. On Arch Linux, the `base-devel`, `cmake`, `git` and `catch2` packages provide the standard tools. On Windows, use Visual Studio 2022 C++ Build Tools and CMake.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure --no-tests=error
```

Run `./build/property-game --version` on Linux (default single-config generator), or `build\Debug\property-game.exe --version` on Windows (Visual Studio generator).

Tests use Catch2 v3.8.1 or a compatible newer v3 installation. If unavailable, CMake fetches the pinned v3.8.1 commit. Use `-DPROPERTY_GAME_FETCH_CATCH2=OFF` to require an existing installation or `-DBUILD_TESTING=OFF` to build only the engine and CLI without a test dependency. CI exercises Linux and Windows Debug and Release builds with warnings treated as errors in first-party targets.

## Structure

- `include/property_game/` — public, presentation-independent engine interfaces.
- `src/engine/` — native engine library and checked money primitives.
- `src/cli/` — command-line front end.
- `tests/` — Catch2 unit tests; CLI smoke tests via CTest.
- `docs/` — Phase 1 specification and research history (unchanged).

The initial version number, 0.1.0, is a development identifier, not a release. No original code, executable or artwork is required. Board data and gameplay will be introduced in subsequent checkpoints.
