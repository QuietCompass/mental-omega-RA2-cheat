[CmdletBinding()]
param(
  [string] $OutputPath = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ([string]::IsNullOrWhiteSpace($OutputPath)) {
  $OutputPath =
    Join-Path $PSScriptRoot 'ra2_trainer_backend_mental_omega.toml'
}

$officialTechPath =
  Join-Path $PSScriptRoot 'mental_omega_official_tech.toml'
if (-not (Test-Path -LiteralPath $officialTechPath -PathType Leaf)) {
  throw "Missing official technology whitelist: $officialTechPath"
}
$aiTechPath =
  Join-Path $PSScriptRoot 'mental_omega_ai_tech.toml'
if (-not (Test-Path -LiteralPath $aiTechPath -PathType Leaf)) {
  throw "Missing curated runtime technology additions: $aiTechPath"
}
$stolenTechPath =
  Join-Path $PSScriptRoot 'mental_omega_stolen_tech.toml'
if (-not (Test-Path -LiteralPath $stolenTechPath -PathType Leaf)) {
  throw "Missing infiltration technology additions: $stolenTechPath"
}

$lines = [Collections.Generic.List[string]]::new()
$lines.Add('[ra2_trainer]')
$lines.Add('port = 35271')
$lines.Add('desktop_bridge = false')
$lines.Add('overlay_key = "Insert"')
$lines.Add('unlock_selection_shortcut = true')
$lines.Add('')
foreach ($line in Get-Content -LiteralPath $officialTechPath -Encoding UTF8) {
  $lines.Add($line)
}
$lines.Add('')
foreach ($line in Get-Content -LiteralPath $aiTechPath -Encoding UTF8) {
  $lines.Add($line)
}
$lines.Add('')
foreach ($line in Get-Content -LiteralPath $stolenTechPath -Encoding UTF8) {
  $lines.Add($line)
}

$outputFullPath = [IO.Path]::GetFullPath($OutputPath)
$parent = [IO.Path]::GetDirectoryName($outputFullPath)
if (-not (Test-Path -LiteralPath $parent -PathType Container)) {
  [void][IO.Directory]::CreateDirectory($parent)
}
[IO.File]::WriteAllLines(
  $outputFullPath,
  $lines,
  [Text.UTF8Encoding]::new($false)
)

Write-Output "Generated: $outputFullPath"
