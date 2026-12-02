[CmdletBinding()]
param(
  [Alias('GameDirectory')]
  [string[]] $GameDirectories = @()
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$releaseDirectory = Join-Path $repoRoot 'build\Release'
if ($GameDirectories.Count -eq 0) {
  $documentsDirectory = [Environment]::GetFolderPath('MyDocuments')
  $GameDirectories = @(
    'Mental Omega',
    'Mental Omega safe'
  ) |
    ForEach-Object { Join-Path $documentsDirectory $_ } |
    Where-Object {
      Test-Path -LiteralPath (Join-Path $_ 'gamemd.exe') -PathType Leaf
    }
}
if ($GameDirectories.Count -eq 0) {
  throw @'
No Mental Omega installation was found under the current user's Documents
directory. Pass one or more paths with -GameDirectories.
'@
}
$targets = @(
  $GameDirectories |
    ForEach-Object { [IO.Path]::GetFullPath($_) } |
    Select-Object -Unique
)
$artifacts = @(
  @{
    Source = Join-Path $releaseDirectory 'ra2_trainer_backend.dll'
    Name = 'ra2_trainer_backend.dll'
    Required = $true
  },
  @{
    Source = Join-Path $releaseDirectory 'ra2_trainer_backend.toml'
    Name = 'ra2_trainer_backend.toml'
    Required = $true
  },
  @{
    Source = Join-Path $repoRoot `
      'src\frontend\desktop\src-tauri\target\release\ra2_trainer.exe'
    Name = 'Mental Omega Local Assist.exe'
    Required = $false
  }
)

function Start-PendingReplacement {
  param(
    [Parameter(Mandatory)]
    [string] $Source,

    [Parameter(Mandatory)]
    [string] $Destination
  )

  $pending = "$Destination.pending"
  Copy-Item -LiteralPath $Source -Destination $pending -Force

  $escapedPending = $pending.Replace("'", "''")
  $escapedDestination = $Destination.Replace("'", "''")
  $watcher = @"
`$ErrorActionPreference = 'SilentlyContinue'
`$pending = '$escapedPending'
`$destination = '$escapedDestination'
while (Test-Path -LiteralPath `$pending -PathType Leaf) {
  try {
    Copy-Item -LiteralPath `$pending -Destination `$destination -Force -ErrorAction Stop
    `$pendingHash = (Get-FileHash -LiteralPath `$pending -Algorithm SHA256 -ErrorAction Stop).Hash
    `$destinationHash = (Get-FileHash -LiteralPath `$destination -Algorithm SHA256 -ErrorAction Stop).Hash
    if (`$pendingHash -eq `$destinationHash) {
      Remove-Item -LiteralPath `$pending -Force
      break
    }
  } catch {
  }
  Start-Sleep -Seconds 2
}
"@
  $encodedWatcher = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($watcher))
  Start-Process -FilePath 'powershell.exe' `
    -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-EncodedCommand', $encodedWatcher `
    -WindowStyle Hidden

  $pendingHash = (Get-FileHash -LiteralPath $pending -Algorithm SHA256).Hash
  Write-Warning "$Destination is locked; staged $pending ($pendingHash) for automatic replacement."
}

$gameProcesses = @(Get-Process gamemd -ErrorAction SilentlyContinue)
if ($gameProcesses.Count -gt 0) {
  Write-Warning 'gamemd.exe is running. Files will be replaced on disk, but the running process keeps its already-loaded DLL until the next launch.'
}

foreach ($target in $targets) {
  if (-not (Test-Path -LiteralPath (Join-Path $target 'gamemd.exe') -PathType Leaf)) {
    throw "Invalid Mental Omega deployment target: $target"
  }
  foreach ($artifact in $artifacts) {
    $source = $artifact.Source
    $destination = Join-Path $target $artifact.Name
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
      if ($artifact.Required) {
        throw "Missing Release artifact: $source"
      }
      Write-Warning "Optional desktop client was not built: $source"
      continue
    }
    try {
      Copy-Item -LiteralPath $source -Destination $destination -Force -ErrorAction Stop
    } catch [System.IO.IOException] {
      Start-PendingReplacement -Source $source -Destination $destination
      continue
    } catch [System.UnauthorizedAccessException] {
      Start-PendingReplacement -Source $source -Destination $destination
      continue
    }
    $sourceHash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    $targetHash = (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash
    if ($sourceHash -ne $targetHash) {
      throw "Hash verification failed for $destination"
    }
    Write-Output "$destination $targetHash"
  }
}
