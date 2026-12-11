# Claude Clock (SDC2 port) - installer for Windows.
#
#   irm https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.ps1 | iex
#
# Installs `claude-clock`, the companion program that sends Claude Code events to the clock. It runs on
# YOUR computer; nothing is installed on the clock itself.
#
# Adapted from install/install.ps1 in github.com/BolgarMaxym97/claude-code-desk-clock (MIT, Copyright (c)
# 2026 BolgarMaxym97). Changes: it downloads from this project's own release, which re-hosts upstream's
# v1.3.2 binaries unmodified; the sha256 of every binary is written into this script; setup is called with
# --lang en. See NOTICE-claude-clock.md in that release for the hashes, licence and attribution.
# To move to a newer upstream release: re-host its binaries, then change $Tag and the hashes in one commit.
$ErrorActionPreference = 'Stop'
$Repo = 'andrewng77/sdc2-desk-clock'
$Tag  = 'claude-clock-v1.3.2'
$Dir  = if ($env:CLAUDE_CLOCK_BIN_DIR) { $env:CLAUDE_CLOCK_BIN_DIR } else { "$env:LOCALAPPDATA\Programs\claude-clock" }

$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'amd64' }
$name = "claude-clock-windows-$arch.exe"
$hashes = @{
  'claude-clock-windows-amd64.exe' = '4F14900A0FD882F6F8E35EFF27A6EA965810302798931D74CC630EF8262FD307'
  'claude-clock-windows-arm64.exe' = '424531E34AC2A95F6C62575435F5E69AA3890BAB217FBEA9A8816315B2DFA8CE'
}
$want = $hashes[$name]
if (-not $want) { Write-Error "No pinned hash for $name"; exit 1 }

$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ([System.IO.Path]::GetRandomFileName())
New-Item -ItemType Directory -Path $tmp | Out-Null
try {
  Write-Host "Downloading $name ($Tag)..."
  $file = Join-Path $tmp $name
  Invoke-WebRequest -Uri "https://github.com/$Repo/releases/download/$Tag/$name" -OutFile $file -UseBasicParsing
  $have = (Get-FileHash -Algorithm SHA256 -Path $file).Hash
  if ($have -ne $want) { Write-Error "Checksum mismatch, not installing. Expected $want, got $have."; exit 1 }

  New-Item -ItemType Directory -Force -Path $Dir | Out-Null
  Copy-Item $file (Join-Path $Dir 'claude-clock.exe') -Force
  Write-Host "Installed $Dir\claude-clock.exe"
  $userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
  if ($userPath -notlike "*$Dir*") { Write-Host "Tip: add $Dir to your PATH to type 'claude-clock' anywhere." }
} finally {
  Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
}

# This clock publishes no mDNS name, so the finder cannot see it: pass --ip <clock-ip> (your router's
# device list has it, as "claude-clock"). --lang en skips the language question; this firmware is English only.
Write-Host ""
Write-Host "Next:  claude-clock setup --lang en --ip <clock-ip>"
Write-Host "then type the 6-character code the clock shows."
