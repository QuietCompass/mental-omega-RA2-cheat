[CmdletBinding()]
param(
  [string] $SourcePath = '',
  [string] $OutputPath = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ([string]::IsNullOrWhiteSpace($SourcePath)) {
  $documents = [Environment]::GetFolderPath('MyDocuments')
  $SourcePath = Join-Path $documents `
    'Mental Omega\INI\Game Options\Stolen Tech.ini'
}
if ([string]::IsNullOrWhiteSpace($OutputPath)) {
  $OutputPath =
    Join-Path $PSScriptRoot 'mental_omega_stolen_tech.toml'
}
if (-not (Test-Path -LiteralPath $SourcePath -PathType Leaf)) {
  throw "Missing Mental Omega stolen-tech option: $SourcePath"
}

$sections = [ordered]@{}
$currentSection = ''
foreach ($rawLine in Get-Content -LiteralPath $SourcePath -Encoding UTF8) {
  $line = $rawLine.Trim()
  if ($line.Length -eq 0 -or $line.StartsWith(';')) {
    continue
  }
  if ($line -match '^\[(?<name>[^\]]+)\]$') {
    $currentSection = $Matches['name'].ToLowerInvariant()
    if (-not $sections.Contains($currentSection)) {
      $sections[$currentSection] = @{}
    }
    continue
  }
  if ($currentSection.Length -gt 0 -and
      $line -match '^(?<key>[^=]+)=(?<value>.*)$') {
    $key = $Matches['key'].Trim().ToLowerInvariant()
    $sections[$currentSection][$key] = $Matches['value'].Trim()
  }
}

$ownerGroups = [ordered]@{
  allied = @('europeans', 'unitedstates', 'pacific')
  soviet = @('ussr', 'latin', 'chinese')
  epsilon = @('psicorps', 'headquaters', 'scorpioncell')
  foehn = @('guild1', 'guild2', 'guild3')
}
$idsByFaction = [ordered]@{}
foreach ($faction in $ownerGroups.Keys) {
  $idsByFaction[$faction] =
    [Collections.Generic.HashSet[string]]::new(
      [StringComparer]::OrdinalIgnoreCase
    )
}

$stolenTypeCount = 0
foreach ($sectionName in $sections.Keys) {
  $values = $sections[$sectionName]
  if (-not $values.ContainsKey('prerequisite.stolentechs')) {
    continue
  }
  ++$stolenTypeCount
  if (-not $values.ContainsKey('owner')) {
    throw "Stolen-tech section has no Owner: $sectionName"
  }
  $owners = [Collections.Generic.HashSet[string]]::new(
    [StringComparer]::OrdinalIgnoreCase
  )
  foreach ($owner in $values['owner'].Split(',')) {
    [void] $owners.Add($owner.Trim())
  }

  $mapped = $false
  foreach ($faction in $ownerGroups.Keys) {
    foreach ($owner in $ownerGroups[$faction]) {
      if ($owners.Contains($owner)) {
        [void] $idsByFaction[$faction].Add($sectionName)
        $mapped = $true
        break
      }
    }
  }
  if (-not $mapped) {
    throw "Stolen-tech Owner cannot be mapped: $sectionName"
  }
}
if ($stolenTypeCount -eq 0) {
  throw 'No Prerequisite.StolenTechs sections were found.'
}

$output = [Collections.Generic.List[string]]::new()
$output.Add(
  '# Generated from Mental Omega 3.3.6 "INI/Game Options/Stolen Tech.ini".'
)
$output.Add(
  '# The common CYCOM entry is deliberately assigned to every playable faction.'
)
$output.Add('[tech_stolen_additions]')
foreach ($faction in $ownerGroups.Keys) {
  $output.Add("$faction = [")
  foreach ($id in @($idsByFaction[$faction] | Sort-Object)) {
    $output.Add("  `"$($id.ToLowerInvariant())`",")
  }
  $output.Add(']')
}

$outputFullPath = [IO.Path]::GetFullPath($OutputPath)
[IO.File]::WriteAllLines(
  $outputFullPath,
  $output,
  [Text.UTF8Encoding]::new($false)
)
Write-Output (
  'Generated {0} stolen-tech types: {1}' -f
    $stolenTypeCount, $outputFullPath
)
