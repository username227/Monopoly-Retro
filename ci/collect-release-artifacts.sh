#!/usr/bin/env bash
# Collect exactly the release-ready files. Never include CI logs or loose binaries.
set -euo pipefail
shopt -s nullglob
input="${1:?artifact download directory required}"
output="${2:?release staging directory required}"
mkdir -p "$output"
if [[ -n "$(ls -A "$output")" ]]; then
  echo "Release staging directory must be empty" >&2
  exit 1
fi
copy_one() {
  if [[ "$#" -ne 1 || ! -f "$1" ]]; then
    echo "Expected exactly one release file, found $#: $*" >&2
    exit 1
  fi
  local name="${1##*/}"
  if [[ -e "$output/$name" ]]; then
    echo "Duplicate release filename: $name" >&2
    exit 1
  fi
  cp -- "$1" "$output/$name"
}
installer_dir="$input/Monopoly-Retro-windows-x64-installer"
(cd "$installer_dir" && sha256sum --check --strict SHA256SUMS)
copy_one "$installer_dir"/Monopoly-Retro-*-Setup-x64.exe
copy_one "$installer_dir/Monopoly-Retro-Setup-x64.exe"
installers=("$installer_dir"/Monopoly-Retro-*-Setup-x64.exe)
version="${installers[0]##*/Monopoly-Retro-}"
version="${version%-Setup-x64.exe}"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-beta(\.[1-9][0-9]*)?)?$ ]]
cmp -- "${installers[0]}" "$installer_dir/Monopoly-Retro-Setup-x64.exe"
copy_one "$input/Monopoly-Retro-windows-x64-portable/Monopoly-Retro-$version-Windows-Portable-x64.zip"
copy_one "$input/Monopoly-Retro-arch-linux-x86_64/monopoly-retro-$version.tar.gz"
gzip -t "$output/monopoly-retro-$version.tar.gz"
for version in 22.04 24.04 26.04; do
  copy_one "$input/Monopoly-Retro-ubuntu-$version-amd64"/*_ubuntu"$version"_amd64.deb
done
copy_one "$input/Monopoly-Retro-debian-12-amd64"/*_debian12_amd64.deb
copy_one "$input/Monopoly-Retro-arch-linux-x86_64"/*.pkg.tar.zst
(
  cd "$output"
  files=(*)
  test "${#files[@]}" -eq 9
  sha256sum -- "${files[@]}" > SHA256SUMS
  sha256sum --check --strict SHA256SUMS
)
