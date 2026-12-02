[CmdletBinding()]
param(
  [string] $OutputPath = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ([string]::IsNullOrWhiteSpace($OutputPath)) {
  $OutputPath = Join-Path $PSScriptRoot 'mental_omega_official_tech.toml'
}

# The official faction roster pages use the rulesmo.ini TechnoType ID as each
# object's HTML anchor. Support-power anchors are harmless: the backend ignores
# entries that do not resolve to a TechnoType at runtime.
$factionPages = [ordered]@{
  allied = @('allied_structures', 'allied_infantry', 'allied_units')
  soviet = @('soviet_structures', 'soviet_infantry', 'soviet_units')
  epsilon = @('epsilon_structures', 'epsilon_infantry', 'epsilon_units')
  foehn = @('foehn_structures', 'foehn_infantry', 'foehn_units')
}

$output = [Collections.Generic.List[string]]::new()
$output.Add('# Generated from the official Mental Omega faction roster pages.')
$output.Add('# Source: https://mentalomega.com/index.php?page=factions')
$output.Add('[tech_factions]')

foreach ($faction in $factionPages.Keys) {
  $ids = [Collections.Generic.HashSet[string]]::new(
    [StringComparer]::OrdinalIgnoreCase
  )
  foreach ($page in $factionPages[$faction]) {
    $url = "https://mentalomega.com/index.php?page=$page"
    $html = (Invoke-WebRequest -UseBasicParsing -Uri $url).Content
    foreach ($match in [regex]::Matches(
        $html,
        '<a\s+name=["'']([A-Za-z0-9_]+)["'']\s*>',
        [Text.RegularExpressions.RegexOptions]::IgnoreCase)) {
      [void]$ids.Add($match.Groups[1].Value.ToLowerInvariant())
    }
  }

  $output.Add("$faction = [")
  $sorted = @($ids | Sort-Object)
  for ($i = 0; $i -lt $sorted.Count; $i += 8) {
    $last = [Math]::Min($i + 7, $sorted.Count - 1)
    $values = $sorted[$i..$last] |
      ForEach-Object { '  "' + $_ + '"' }
    $output.Add(($values -join ', ') + ',')
  }
  $output.Add(']')
}

$outputFullPath = [IO.Path]::GetFullPath($OutputPath)
[IO.File]::WriteAllLines(
  $outputFullPath,
  $output,
  [Text.UTF8Encoding]::new($false)
)
Write-Output "Generated: $outputFullPath"
