#!/usr/bin/env bash
set -euo pipefail
pacman -Syu --needed --noconfirm cmake ninja git catch2 sdl3 libgcc libstdc++
useradd -m builder
mkdir -p /home/builder/package
cp arch-input/* /home/builder/package/
chown -R builder:builder /home/builder/package
cd /home/builder/package
runuser -u builder -- makepkg --noconfirm --cleanbuild --clean
packages=(*.pkg.tar.zst)
test "${#packages[@]}" -eq 1
pacman -U --noconfirm "${packages[0]}"
monopoly --version
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy monopoly-gui --smoke-test
monopoly-simulate 1 42 1000 timed
cp "${packages[0]}" /src/artifacts/
