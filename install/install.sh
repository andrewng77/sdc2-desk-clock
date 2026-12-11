#!/bin/sh
# Claude Clock (SDC2 port) - installer for macOS and Linux.
#
#   curl -fsSL https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.sh | sh
#
# Installs `claude-clock`, the companion program that sends Claude Code events to the clock. It runs on
# YOUR computer; nothing is installed on the clock itself.
#
# Adapted from install/install.sh in github.com/BolgarMaxym97/claude-code-desk-clock (MIT, Copyright (c)
# 2026 BolgarMaxym97). Changes: it downloads from this project's own release, which re-hosts upstream's
# v1.3.2 binaries unmodified; the sha256 of every binary is written into this script instead of being read
# from a checksums file beside it; `setup` is called with --lang en.
#
# Why: upstream's one-liner takes its script from `main` and its binary from `releases/latest`, so what it
# installs is whatever has been published by the time you run it -- which cannot be reviewed in advance.
# Here the binary is fixed and its hash is committed, so a swapped file is refused. A hash in git is also
# harder to change unnoticed than a checksum sitting next to the file it describes.
#
# To move to a newer upstream release: re-host its binaries, then change TAG and the hashes in one commit.
set -eu
REPO="andrewng77/sdc2-desk-clock"
TAG="claude-clock-v1.3.2"
DIR="${CLAUDE_CLOCK_BIN_DIR:-$HOME/.local/bin}"

case "$(uname -s)" in
  Darwin) os=darwin ;;
  Linux) os=linux ;;
  *) echo "Unsupported system: $(uname -s). On Windows use install.ps1." >&2; exit 1 ;;
esac
case "$(uname -m)" in
  x86_64|amd64) arch=amd64 ;;
  arm64|aarch64) arch=arm64 ;;
  *) echo "Unsupported CPU: $(uname -m)" >&2; exit 1 ;;
esac

name="claude-clock-${os}-${arch}"
case "${name}" in
  claude-clock-darwin-amd64) want=54969fce7602c390ba664c605795470d4e7dee62223d0d1f57b735fa134c6b41 ;;
  claude-clock-darwin-arm64) want=c59ca29361ea12861515573d12cbd0defb905d103a31462fee31bdff19f98809 ;;
  claude-clock-linux-amd64)  want=ccef9c3a6d94ca6b5a72ce3ac3f5f5c965d26356eda1ac274b5b2500960cb9e4 ;;
  claude-clock-linux-arm64)  want=c95f9449cb08506d8d3b2d84608cb0be4ec51c7b5c8b3b17aa75ea8a63039818 ;;
  *) echo "No pinned hash for ${name}" >&2; exit 1 ;;
esac

tmp="$(mktemp -d)"
trap 'rm -rf "${tmp}"' EXIT

echo "Downloading ${name} (${TAG})..."
curl -fsSL "https://github.com/${REPO}/releases/download/${TAG}/${name}" -o "${tmp}/${name}"
if command -v sha256sum >/dev/null 2>&1; then have="$(sha256sum "${tmp}/${name}" | cut -d' ' -f1)"
else have="$(shasum -a 256 "${tmp}/${name}" | cut -d' ' -f1)"; fi
[ "${want}" = "${have}" ] || { echo "Checksum mismatch, not installing. Expected ${want}, got ${have}." >&2; exit 1; }

mkdir -p "${DIR}"
install -m 755 "${tmp}/${name}" "${DIR}/claude-clock"
echo "Installed ${DIR}/claude-clock"
case ":$PATH:" in *":${DIR}:"*) ;; *) echo "Tip: add ${DIR} to your PATH to type 'claude-clock' anywhere." ;; esac

# This clock publishes no mDNS name, so the finder cannot see it: pass --ip <clock-ip> (your router's
# device list has it, as "claude-clock"). --lang en skips the language question; this firmware is English only.
echo
echo "Next:  ${DIR}/claude-clock setup --lang en --ip <clock-ip>"
echo "then type the 6-character code the clock shows."
