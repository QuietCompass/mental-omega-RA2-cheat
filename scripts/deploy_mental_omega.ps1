[CmdletBinding()]
param(
  [Alias('GameDirectory')]
  [string[]] $GameDirectories = @(),
  [switch] $ArchiveAfterExit
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$releaseDirectory = Join-Path $repoRoot 'build\Release'
if ($GameDirectories.Count -eq 0) {
  if ($ArchiveAfterExit) { throw 'A specific game directory is required.' }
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
$artifacts = @('ra2_trainer_backend.dll', 'ra2_trainer_backend.toml')

function Move-LegacyClient([string] $Target) {
  # Only retire the exact client shipped with 7.27.0. Never replace a backup.
  $expected = '70998DCDE81EBB45630FA282B2B3F9A9BECB8214B86C9680B3D285499C9656FF'
  $client = Join-Path $Target 'Mental Omega Local Assist.exe'
  if (-not (Test-Path -LiteralPath $client -PathType Leaf)) { return }
  $running = Get-Process -Name 'Mental Omega Local Assist' -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -eq $client }
  if ($ArchiveAfterExit -and $running) { $running | Wait-Process -ErrorAction SilentlyContinue }
  if (-not (Test-Path -LiteralPath $client -PathType Leaf)) { return }
  if (((Get-Item -LiteralPath $client).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
      (Get-FileHash -LiteralPath $client -Algorithm SHA256).Hash -ne $expected) {
    Write-Warning "Unrecognized desktop client left untouched: $client"
    return
  }
  $folder = [IO.Directory]::CreateDirectory((Join-Path $Target 'Local Assist Backup'))
  if ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw "Refusing to archive through a link: $folder"
  }
  $backup = Join-Path $folder.FullName 'Mental Omega Local Assist 7.27.0.exe.bak'
  if (Test-Path -LiteralPath $backup) { $backup = "$backup.$([guid]::NewGuid())" }
  try {
    [IO.File]::Move($client, $backup)
  } catch {
    if ($ArchiveAfterExit -or -not $running) { throw }
    # Retry only the archive after the running client exits, not the deployment.
    Start-Process -FilePath 'powershell.exe' -WindowStyle Hidden -ArgumentList `
      '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", `
      '-GameDirectory', "`"$Target`"", '-ArchiveAfterExit'
    Write-Warning "Close the desktop client to finish archiving: $client"
    return
  }
  Write-Output "Archived legacy desktop client: $backup"
}

function Install-VerifiedFile([string] $Source, [string] $Destination) {
  # Rename a mapped image on the same volume. The current game retains its
  # original mapping. Never truncate the old file or terminate the game.
  $directory = Split-Path -Parent $Destination
  $archive = [IO.Directory]::CreateDirectory((Join-Path $directory 'Local Assist Backup'))
  if ($archive.Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw "Invalid backup folder: $archive"
  }
  $token = [guid]::NewGuid().ToString('N')
  $leaf = Split-Path -Leaf $Destination
  $staged = Join-Path $archive.FullName "$leaf.$token.stage"
  $prior = Join-Path $archive.FullName "$leaf.$token.bak"
  $hash = (Get-FileHash -LiteralPath $Source -Algorithm SHA256).Hash
  if (Test-Path -LiteralPath "$Destination.pending") {
    throw "Resolve the earlier pending deployment first: $Destination"
  }
  if ((Test-Path -LiteralPath $Destination -PathType Leaf) -and
      (Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -eq $hash) { return }
  Copy-Item -LiteralPath $Source -Destination $staged -ErrorAction Stop
  if ((Get-FileHash -LiteralPath $staged -Algorithm SHA256).Hash -ne $hash) {
    throw "Staged file hash mismatch: $staged"
  }
  try {
    if (Test-Path -LiteralPath $Destination -PathType Leaf) {
      [IO.File]::Move($Destination, $prior)
    }
    [IO.File]::Move($staged, $Destination)
    if ((Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -ne $hash) {
      [IO.File]::Move($Destination, $staged)
      throw "Destination hash mismatch: $Destination"
    }
  } catch {
    if ((Test-Path -LiteralPath $prior) -and !(Test-Path -LiteralPath $Destination)) {
      [IO.File]::Move($prior, $Destination)
    }
    throw
  }
}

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
  if ($ArchiveAfterExit) {
    Move-LegacyClient $target
    continue
  }
  foreach ($artifact in $artifacts) {
    $source = Join-Path $releaseDirectory $artifact
    $destination = Join-Path $target $artifact
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
      throw "Missing Release artifact: $source"
    }
    try {
      Install-VerifiedFile $source $destination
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
  Move-LegacyClient $target
}
