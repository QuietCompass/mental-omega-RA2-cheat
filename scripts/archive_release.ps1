[CmdletBinding()]
param([string] $OutputDirectory)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
  $version = [regex]::Match((Get-Content -Raw CMakeLists.txt),
    'MentalOmegaLocalAssist VERSION (\d+\.\d+\.\d+)').Groups[1].Value
  if (!$version) { throw 'Missing version.' }
  if (!$OutputDirectory) {
    $OutputDirectory = Join-Path ([Environment]::GetFolderPath('MyDocuments')) "Mental Omega Local Assist Releases\$version"
  }
  $out = [IO.Directory]::CreateDirectory($OutputDirectory).FullName
  $source = Join-Path $out 'source'
  $release = Join-Path $out 'win32'
  foreach ($file in @($source, $release, "$source.zip", "$release.zip")) {
    if (Test-Path -LiteralPath $file) { throw "Refusing to overwrite archived version: $file" }
  }
  function Copy-VerifiedArtifact([string] $from, [string] $to) {
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $to))
    Copy-Item -LiteralPath $from -Destination $to
    if ((Get-FileHash -LiteralPath $from).Hash -ne (Get-FileHash -LiteralPath $to).Hash) {
      throw "Copy verification failed: $from"
    }
  }
  function Write-Manifest([string] $folder) {
    $hashes = Get-ChildItem -LiteralPath $folder -File -Recurse -Force |
      Sort-Object FullName | ForEach-Object {
        (Get-FileHash -LiteralPath $_.FullName).Hash + '  ' + $_.FullName.Substring($folder.Length + 1)
      }
    $hashes | Set-Content -LiteralPath (Join-Path $folder 'SHA256SUMS.txt') -Encoding UTF8
  }
  $paths = @(git -c core.quotepath=false ls-files --cached --others --exclude-standard)
  if ($LASTEXITCODE -or !$paths.Count) { throw 'Unable to enumerate working sources.' }
  foreach ($file in $paths) {
    if (Test-Path -LiteralPath $file -PathType Leaf) {
      Copy-VerifiedArtifact $file (Join-Path $source $file)
    }
  }
  foreach ($file in @('build\Release\ra2_trainer_backend.dll',
                      'build\Release\ra2_trainer_backend.toml',
                      'scripts\deploy_mental_omega.ps1',
                      'scripts\check_mental_omega_compatibility.ps1',
                      'README.md', 'NOTICE.md')) {
    Copy-VerifiedArtifact $file (Join-Path $release $file)
  }
  Write-Manifest $source
  Write-Manifest $release
  # Preserve the exact headers, static libraries and dependency source inputs.
  # Neither archive includes the installed game, maps or runtime logs.
  & tar.exe -a -cf "$source.zip" -C $source . -C $root deps/YRpp deps/out/Release deps/breakpad-2024.02.16/src deps/download
  if ($LASTEXITCODE) { throw 'Source archive failed.' }
  & tar.exe -a -cf "$release.zip" -C $release .
  if ($LASTEXITCODE) { throw 'Win32 archive failed.' }
  Get-FileHash -LiteralPath "$source.zip", "$release.zip" -Algorithm SHA256
} finally {
  Pop-Location
}
