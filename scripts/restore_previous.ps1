[CmdletBinding(SupportsShouldProcess)]
param(
  [string] $Backup,
  [string] $Documents = [Environment]::GetFolderPath('MyDocuments')
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (!$Backup) { $Backup = $PSScriptRoot }
function Read-OriginalHash([string] $Path) {
  $stream = [IO.File]::OpenRead($Path)
  $sha = [Security.Cryptography.SHA256]::Create()
  try {
    return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '')
  } finally {
    $sha.Dispose()
    $stream.Dispose()
  }
}
$manifest = Get-Content -LiteralPath (Join-Path $Backup 'SHA256SUMS.txt') -Encoding UTF8
$files = @('ra2_trainer_backend.dll', 'ra2_trainer_backend.toml', 'Mental Omega Local Assist.exe')
$plan = foreach ($name in 'Mental Omega', 'Mental Omega safe') {
  $dir = Join-Path $Documents $name
  if (!(Test-Path -LiteralPath (Join-Path $dir 'gamemd.exe') -PathType Leaf)) {
    throw "Game directory missing: $dir"
  }
  foreach ($file in $files) {
    $relative = Join-Path $name $file
    # In-game versions have no desktop EXE at the game root. A missing
    # artifact listed in the manifest must still fail verification.
    if ($file -eq 'Mental Omega Local Assist.exe' -and
        !($manifest -match ('^[0-9A-F]{64}  ' + [regex]::Escape($relative) + '$'))) { continue }
    $src = Join-Path $Backup $relative
    $dst = Join-Path $dir $file
    $hash = Read-OriginalHash $src
    if ($manifest -notcontains "$hash  $relative") { throw "Invalid backup: $relative" }
    if (Test-Path -LiteralPath "$dst.pending") { throw "Pending update: $dst" }
    [pscustomobject]@{ Source = $src; Destination = $dst; Hash = $hash }
  }
}
if (!$WhatIfPreference) {
  $active = Get-Process -Name 'gamemd','Mental Omega Local Assist' -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -and ((Split-Path -Parent $_.Path) -in @(
      (Join-Path $Documents 'Mental Omega'), (Join-Path $Documents 'Mental Omega safe'))) }
  if ($active) { throw 'Exit the game and desktop client before restoring.' }
}
$stamp = [guid]::NewGuid().ToString('N')
foreach ($item in $plan) {
  $dst = $item.Destination
  if (!$PSCmdlet.ShouldProcess($dst, 'Restore verified pre-release file')) { continue }
  if (Test-Path -LiteralPath $dst) {
    $dir = Join-Path (Split-Path -Parent $dst) "Local Assist Backup\before-rollback-$stamp"
    [void][IO.Directory]::CreateDirectory($dir)
    Copy-Item -LiteralPath $dst -Destination $dir
  }
  Copy-Item -LiteralPath $item.Source -Destination $dst -Force
  if ((Get-FileHash -LiteralPath $dst).Hash -ne $item.Hash) { throw "Restore failed: $dst" }
  Write-Output "[OK] $dst $($item.Hash)"
}
