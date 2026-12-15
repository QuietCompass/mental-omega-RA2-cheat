[CmdletBinding()]
param(
  [Alias('GameDirectory')]
  [string[]] $GameDirectories = @(),
  [switch] $BuildDesktop,
  [switch] $SkipDesktop # Legacy callers already requesting the new default.
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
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
$GameDirectories = @(
  $GameDirectories |
    ForEach-Object { [IO.Path]::GetFullPath($_) } |
    Select-Object -Unique
)

$cmakeCandidates = @(
  (Join-Path $repoRoot '.venv\Lib\site-packages\cmake\data\bin\cmake.exe'),
  'cmake.exe'
)
$cmake = $cmakeCandidates |
  Where-Object {
    if ([IO.Path]::IsPathRooted($_)) {
      Test-Path -LiteralPath $_ -PathType Leaf
    } else {
      $null -ne (Get-Command $_ -ErrorAction SilentlyContinue)
    }
  } |
  Select-Object -First 1
if ($null -eq $cmake) {
  throw 'CMake was not found.'
}

Push-Location $repoRoot
try {
  & $cmake --preset windows-x86
  if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }

  & $cmake --build --preset release --clean-first --parallel
  if ($LASTEXITCODE -ne 0) { throw 'C++ Release build failed.' }

  & .\build\Release\test_json.exe
  if ($LASTEXITCODE -ne 0) { throw 'test_json failed.' }
  & .\build\Release\test_config.exe .\build\Release
  if ($LASTEXITCODE -ne 0) { throw 'test_config failed.' }
  & .\build\Release\test_inspection_server.exe --test-menu
  if ($LASTEXITCODE -ne 0) { throw 'In-game menu test failed.' }
  & .\build\Release\test_spin.exe
  if ($LASTEXITCODE -ne 0) { throw 'Tank rotation planner test failed.' }
  & .\build\Release\test_clearing.exe
  if ($LASTEXITCODE -ne 0) { throw 'Automatic clearing test failed.' }
  & .\build\Release\test_retreat.exe
  if ($LASTEXITCODE -ne 0) { throw 'Retreat planner test failed.' }
  & .\build\Release\test_support.exe
  if ($LASTEXITCODE -ne 0) { throw 'Field assistance tests failed.' }
  & .\build\Release\test_square.exe
  if ($LASTEXITCODE -ne 0) { throw 'Square formation test failed.' }
  & .\build\Release\test_coast.exe
  if ($LASTEXITCODE -ne 0) { throw 'Coast deployment planner test failed.' }
  & .\build\Release\test_local_hooks.exe
  if ($LASTEXITCODE -ne 0) { throw 'Local hook transaction test failed.' }

  & powershell.exe -NoProfile -ExecutionPolicy Bypass `
    -File .\scripts\check_source_contracts.ps1
  if ($LASTEXITCODE -ne 0) {
    throw 'Source contract check failed.'
  }

  foreach ($gameDirectory in $GameDirectories) {
    & powershell.exe -NoProfile -ExecutionPolicy Bypass `
      -File .\scripts\check_mental_omega_compatibility.ps1 `
      -GameDirectory $gameDirectory
    if ($LASTEXITCODE -ne 0) {
      throw "Mental Omega compatibility check failed: $gameDirectory"
    }
  }

  if ($BuildDesktop -and -not $SkipDesktop) {
    $cargo = Join-Path $env:USERPROFILE '.cargo\bin\cargo.exe'
    if (-not (Test-Path -LiteralPath $cargo -PathType Leaf)) {
      throw 'Cargo was not found. Install the stable Rust toolchain first.'
    }
    $node = Get-Command 'node.exe' -ErrorAction SilentlyContinue
    if ($null -eq $node) {
      throw 'Node.js was not found. It is required for the Tauri CLI.'
    }
    $npx = Join-Path (Split-Path -Parent $node.Source) 'npx.cmd'
    if (-not (Test-Path -LiteralPath $npx -PathType Leaf)) {
      throw "Tauri CLI launcher was not found: $npx"
    }
    $originalPath = $env:PATH
    Push-Location .\src\frontend\desktop
    try {
      $env:PATH = "$(Split-Path -Parent $cargo);$env:PATH"
      & $npx --yes '@tauri-apps/cli@2' build
      if ($LASTEXITCODE -ne 0) { throw 'Tauri Release build failed.' }
    } finally {
      $env:PATH = $originalPath
      Pop-Location
    }
  }

  $dll = Get-Item .\build\Release\ra2_trainer_backend.dll
  $config = Get-Item .\build\Release\ra2_trainer_backend.toml
  Write-Output "Release DLL: $($dll.FullName)"
  Write-Output "DLL SHA-256: $((Get-FileHash $dll.FullName).Hash)"
  Write-Output "Release config: $($config.FullName)"
} finally {
  Pop-Location
}
