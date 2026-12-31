#!/usr/bin/env bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
. /etc/os-release
case "$ID" in
  ubuntu|debian) ;;
  *) echo "Unsupported DEB build distribution: $ID" >&2; exit 1 ;;
esac
apt-get update
apt-get install -y --no-install-recommends build-essential cmake ninja-build git ca-certificates pkg-config dpkg-dev \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev \
  libwayland-dev libxkbcommon-dev libegl-dev wayland-protocols libasound2-dev libpulse-dev
if [[ "$ID" == ubuntu && "$VERSION_ID" == 22.04 ]]; then
  apt-get install -y --no-install-recommends g++-12
  export CXX=g++-12 CC=gcc-12
fi
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DPROPERTY_GAME_BUILD_GUI=ON -DPROPERTY_GAME_WARNINGS_AS_ERRORS=ON
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --no-tests=error
stage="$PWD/package-root"
DESTDIR="$stage" cmake --install build --prefix /usr
version="$("$stage/usr/bin/monopoly" --version | awk '{print $2}' | sed 's/-beta/~beta/')+git${GITHUB_SHA:0:8}"
mkdir -p "$stage/DEBIAN" build/debian artifacts
printf 'Source: monopoly-retro\nSection: games\nPriority: optional\nMaintainer: Monopoly-Retro project\n\nPackage: monopoly-retro\nArchitecture: any\nDescription: Retro property trading game\n' > build/debian/control
depends="$(cd build && dpkg-shlibdeps -O -e"$stage/usr/bin/monopoly" -e"$stage/usr/bin/monopoly-gui" -e"$stage/usr/bin/monopoly-simulate" | sed -n 's/^shlibs:Depends=//p')"
test -n "$depends"
printf 'Package: monopoly-retro\nVersion: %s\nArchitecture: amd64\nMaintainer: Monopoly-Retro project\nSection: games\nPriority: optional\nDepends: %s\nRecommends: libx11-6, libxext6, libxrandr2, libxcursor1, libxi6, libxfixes3, libxss1, libwayland-client0, libwayland-cursor0, libxkbcommon0, libegl1, libasound2t64 | libasound2, libpulse0\nDescription: Retro property trading game with SDL3 GUI and command-line engine\n' "$version" "$depends" > "$stage/DEBIAN/control"
dpkg-deb --root-owner-group --build "$stage" "artifacts/monopoly-retro_${version}_${ID}${VERSION_ID}_amd64.deb"
dpkg-deb --info artifacts/*.deb
"$stage/usr/bin/monopoly" --version
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$stage/usr/bin/monopoly-gui" --smoke-test
