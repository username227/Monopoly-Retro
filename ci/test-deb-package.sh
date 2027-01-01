#!/usr/bin/env bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
package="$1"
echo "Testing $package on $(. /etc/os-release; echo "$PRETTY_NAME")"
dpkg-deb --field "$package" Depends Recommends
apt-get update
apt-get install -y "./$package"
monopoly --version
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy monopoly-gui --smoke-test
monopoly-simulate 1 42 1000 timed
