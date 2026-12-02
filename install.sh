#!/bin/sh
# Installs the latest Swimlane release on Arch-based systems (Omarchy included):
#
#   curl -fsSL https://raw.githubusercontent.com/plasticparticle/swimlane/main/install.sh | sh
#
# It downloads the package from the GitHub release, checks it against the
# published SHA-256 sum, and hands it to pacman, which pulls in Qt as needed.
# Set SWIMLANE_VERSION=v0.2.0 to install a particular release.
set -eu

REPO="plasticparticle/swimlane"

fail() {
  printf 'swimlane: %s\n' "$1" >&2
  exit 1
}

# Everything runs from one function, so a download that breaks off halfway
# leaves the shell with an incomplete function instead of half a script.
main() {
  command -v pacman >/dev/null 2>&1 || fail "this installer needs pacman (Arch, Omarchy, and relatives).
On other distributions, build from source: https://github.com/$REPO#quick-install"
  command -v curl >/dev/null 2>&1 || fail "curl is missing."
  command -v sha256sum >/dev/null 2>&1 || fail "sha256sum is missing."

  arch="$(uname -m)"
  [ "$arch" = "x86_64" ] || fail "releases are built for x86_64 only, and this machine is $arch.
Build from source instead: https://github.com/$REPO#quick-install"

  if [ -n "${SWIMLANE_VERSION:-}" ]; then
    base="https://github.com/$REPO/releases/download/$SWIMLANE_VERSION"
  else
    base="https://github.com/$REPO/releases/latest/download"
  fi

  dir="$(mktemp -d)"
  trap 'rm -rf "$dir"' EXIT INT TERM
  cd "$dir"

  curl -fsSL -o SHA256SUMS "$base/SHA256SUMS" || fail "could not find a release at $base."

  # The sums file names the package, which saves asking the GitHub API.
  package="$(awk '$2 ~ /^swimlane-[0-9A-Za-z._-]+-x86_64\.pkg\.tar\.zst$/ { print $2; exit }' SHA256SUMS)"
  [ -n "$package" ] || fail "the release carries no x86_64 package."

  printf 'Downloading %s\n' "$package"
  curl -fL --progress-bar -o "$package" "$base/$package" || fail "the download failed."
  sha256sum -c --quiet SHA256SUMS || fail "the package does not match its published checksum. Nothing was installed."

  if [ "$(id -u)" -eq 0 ]; then
    as_root=""
  else
    command -v sudo >/dev/null 2>&1 || fail "sudo is missing; run this as root instead."
    as_root="sudo"
  fi

  # Piped into a shell, stdin is this script, so pacman asks its question on
  # the terminal. Without a terminal there is nobody to ask.
  if [ -t 0 ]; then
    $as_root pacman -U "$dir/$package"
  elif (: </dev/tty) 2>/dev/null; then
    $as_root pacman -U "$dir/$package" </dev/tty
  else
    $as_root pacman -U --noconfirm "$dir/$package"
  fi

  printf '\nSwimlane is installed. Find it in the launcher, or run: swimlane\n'
}

main "$@"
