#!/usr/bin/env bash
set -euo pipefail
configuration="${1:-Release}"
case "$configuration" in
  Debug|Release) ;;
  *) echo "Unsupported configuration: $configuration" >&2; exit 1 ;;
esac
pacman -Syu --needed --noconfirm cmake ninja git sdl3 libgcc libstdc++
if [[ "$configuration" == Debug ]]; then
  pacman -S --needed --noconfirm catch2
  cmake -S /src -B /tmp/monopoly-debug -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DPROPERTY_GAME_BUILD_GUI=ON \
    -DPROPERTY_GAME_FETCH_SDL3=OFF -DPROPERTY_GAME_FETCH_CATCH2=OFF \
    -DPROPERTY_GAME_WARNINGS_AS_ERRORS=ON
  cmake --build /tmp/monopoly-debug --parallel 2
  ctest --test-dir /tmp/monopoly-debug --output-on-failure --no-tests=error
  exit 0
fi

# Verify the consumer opt-out, then build and test the full release package.
# Keep the source/build directories for the second invocation.
useradd -m builder
mkdir -p /home/builder/package
cp arch-input/* /home/builder/package/
chown -R builder:builder /home/builder/package
cd /home/builder/package
if pacman -Q catch2; then
  echo "Expected a clean Arch release environment without Catch2" >&2
  exit 1
fi
runuser -u builder -- makepkg --noconfirm --cleanbuild --nocheck --noarchive
grep -Fx 'BUILD_TESTING:BOOL=OFF' src/build/CMakeCache.txt
test ! -e src/build/property_game_tests
test -x src/build/monopoly-gui
pacman -S --needed --noconfirm catch2
runuser -u builder -- makepkg --noconfirm --noextract --check --clean
packages=(*.pkg.tar.zst)
test "${#packages[@]}" -eq 1
pacman -U --noconfirm "${packages[0]}"
monopoly --version
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy monopoly-gui --smoke-test
monopoly-simulate 1 42 1000 timed
cp "${packages[0]}" /src/artifacts/
