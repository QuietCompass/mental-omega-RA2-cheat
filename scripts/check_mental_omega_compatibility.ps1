[CmdletBinding()]
param(
  [Parameter(Mandatory = $true)]
  [string] $GameDirectory
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$expectedGameMdSha256 =
  '7CD005D263FDE203D9C84548200A057A8DF61D724DA3C6BD1E521EEB61CD0747'
$expectedAresSha256 =
  '93CE890F387A6C1B3240A2DD7B674F25FEC5A0E96F0B0D0306796B2EDF7B5B83'
$expectedAresInjSha256 =
  '8877F21A2E4DE10CB3612A4A97E801E057489B6A15D39BFD3706EA58C05ED5C4'
$gameRoot = (Resolve-Path -LiteralPath $GameDirectory).Path
$gameExe = Join-Path $gameRoot 'gamemd.exe'
$aresDll = Join-Path $gameRoot 'Ares.dll'
$aresInj = Join-Path $gameRoot 'Ares.dll.inj'

foreach ($path in @($gameExe, $aresDll, $aresInj)) {
  if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
    throw "Missing Mental Omega runtime file: $path"
  }
}

$gameHash = (Get-FileHash -LiteralPath $gameExe -Algorithm SHA256).Hash
Write-Output "gamemd.exe SHA-256: $gameHash"
if ($gameHash -ne $expectedGameMdSha256) {
  throw "Unsupported gamemd.exe build. Expected $expectedGameMdSha256"
}
$aresHash = (Get-FileHash -LiteralPath $aresDll -Algorithm SHA256).Hash
$aresInjHash = (Get-FileHash -LiteralPath $aresInj -Algorithm SHA256).Hash
Write-Output "Ares.dll SHA-256: $aresHash"
Write-Output "Ares.dll.inj SHA-256: $aresInjHash"
if ($aresHash -ne $expectedAresSha256 -or
    $aresInjHash -ne $expectedAresInjSha256) {
  throw 'Unsupported Ares runtime. Hidden disguise drawing depends on the ' +
    'verified UnitClass_DrawVXL_WaterType continuation.'
}

function Read-PeBytesAtVa {
  param(
    [string] $Path,
    [uint32] $VirtualAddress,
    [int] $Length
  )

  $stream = [IO.File]::OpenRead($Path)
  $reader = [IO.BinaryReader]::new($stream)
  try {
    $stream.Position = 0x3C
    $peOffset = $reader.ReadUInt32()
    $stream.Position = $peOffset + 6
    $sectionCount = $reader.ReadUInt16()
    $stream.Position = $peOffset + 20
    $optionalHeaderSize = $reader.ReadUInt16()
    $stream.Position = $peOffset + 52
    $imageBase = $reader.ReadUInt32()
    $rva = $VirtualAddress - $imageBase
    $sectionTable = $peOffset + 24 + $optionalHeaderSize

    for ($i = 0; $i -lt $sectionCount; ++$i) {
      $entry = $sectionTable + 40 * $i
      $stream.Position = $entry + 8
      $virtualSize = $reader.ReadUInt32()
      $sectionRva = $reader.ReadUInt32()
      $rawSize = $reader.ReadUInt32()
      $rawOffset = $reader.ReadUInt32()
      $mappedSize = [Math]::Max($virtualSize, $rawSize)
      if ($rva -ge $sectionRva -and
          $rva -lt ($sectionRva + $mappedSize)) {
        $stream.Position = $rawOffset + ($rva - $sectionRva)
        return $reader.ReadBytes($Length)
      }
    }
    throw ('Virtual address not mapped: 0x{0:X8}' -f $VirtualAddress)
  } finally {
    $reader.Dispose()
    $stream.Dispose()
  }
}

$hooks = @(
  @{ Name='BuildAnywhereAdjacency'; Address=0x004A8EB0; Hex='A1 4C 3D A8 00' },
  @{ Name='NarrativeMoveCamera'; Address=0x006DEDFF; Hex='8B 4E 44 8D 54 24 20' },
  @{ Name='NarrativeCenterCamera'; Address=0x006DF795; Hex='8B 46 44 8D 4C 24 30' },
  @{ Name='NarrativeJumpCameraHome'; Address=0x006DFDD6; Hex='E8 C5 17 05 00' },
  @{ Name='NarrativeMoveCameraStandalone'; Address=0x006E26D0; Hex='83 EC 14 56 8B F1' },
  @{ Name='NarrativeCenterCameraStandalone'; Address=0x006E2790; Hex='83 EC 14 8B 41 44' },
  @{ Name='NarrativeJumpCameraHomeStandalone'; Address=0x006E2850; Hex='E8 4B ED 04 00' },
  @{ Name='NarrativeSetFollowObject'; Address=0x004AEB30; Hex='8B 44 24 04 85 C0' },
  @{ Name='NarrativeCenterMapOnTeam'; Address=0x006E9ACF; Hex='8B 4E 34 8D 54 24 2C' },
  @{ Name='NarrativeCenterMapOnTeamStandalone'; Address=0x006EE100; Hex='83 EC 18 56 8B F1' },
  @{ Name='LocalClearShroud'; Address=0x004801F0; Hex='53 55 56 8B F1' },
  @{ Name='HiddenUnitDisplay'; Address=0x005F4B2C; Hex='8A 44 24 2C 84 C0' },
  @{ Name='HiddenUnitConcreteDraw'; Address=0x0073CF3D; Hex='83 F8 05 0F 84 F9 04 00 00' },
  @{ Name='UndergroundUnitRenderPass'; Address=0x006D95A1; Hex='40 83 F8 05 89 44 24 2C' },
  @{ Name='DisguisedUnitTypeSelection'; Address=0x0073D2E4; Hex='8B 16 6A 01 8B CE FF 92 CC 00 00 00 8B F8' },
  @{ Name='DisguisedUnitAresContinuation'; Address=0x0073B4DA; Hex='8B 85 38 05 00 00' },
  @{ Name='LocalClearShroudInteraction'; Address=0x006924FC; Hex='80 3E 00 0F 85 EB 00 00 00' },
  @{ Name='ShroudForceAttackAction'; Address=0x004DDE73; Hex='84 C0 74 4A 85 DB' },
  @{ Name='LocalMapBoundaryX'; Address=0x006D8641; Hex='E4 F8 87 00' },
  @{ Name='LocalMapBoundaryY'; Address=0x006D866A; Hex='E8 F8 87 00' },
  @{ Name='LocalMapBoundaryWidth'; Address=0x006D8674; Hex='EC F8 87 00' },
  @{ Name='LocalMapBoundaryHeight'; Address=0x006D869F; Hex='F0 F8 87 00' },
  @{ Name='LocalSelectAllUnits'; Address=0x005F6C66; Hex='8A 80 30 02 00 00' },
  @{ Name='LocalSelectAllUnitsRectangle'; Address=0x004AC2D9; Hex='FF 90 3C 01 00 00' },
  @{ Name='LocalTechSidebarInfantry'; Address=0x00445758; Hex='E8 13 21 0B 00' },
  @{ Name='LocalTechSidebarUnit'; Address=0x0044579D; Hex='E8 CE 20 0B 00' },
  @{ Name='LocalTechSidebarAircraft'; Address=0x004457DE; Hex='E8 8D 20 0B 00' },
  @{ Name='LocalTechSidebarBuilding'; Address=0x0044581E; Hex='E8 4D 20 0B 00' },
  @{ Name='LocalTechSidebarStatus'; Address=0x006A97D2; Hex='E8 99 E0 E4 FF' },
  @{ Name='LocalTechCameoRemoval'; Address=0x006AA781; Hex='E8 EA D0 E4 FF' },
  @{ Name='LocalTechRecheckCameos'; Address=0x006A7D33; Hex='E8 C8 28 00 00' },
  @{ Name='LocalTechPreventUnlockedCameoRemoval'; Address=0x006AA7B6; Hex='8B 44 24 2C 39 38' },
  @{ Name='SingleplayerTechFactorySearch'; Address=0x005F79A3; Hex='E8 C8 FE EF FF' },
  @{ Name='GarrisonRepairOwner'; Address=0x006929DE; Hex='8B CE FF 52 3C' },
  @{ Name='ProxySelectedGroupHouse'; Address=0x004ABD50; Hex='E8 9B F9 05 00' },
  @{ Name='ProxyClickCandidateHouse'; Address=0x004ABE2A; Hex='E8 C1 F8 05 00' },
  @{ Name='ProxyEligibilityCandidateHouse'; Address=0x004AC2BE; Hex='E8 2D F4 05 00' },
  @{ Name='ProxyCursorCandidateHouse'; Address=0x006927EE; Hex='E8 FD 8E E7 FF' },
  @{ Name='ProxyModeCandidateHouse'; Address=0x0069283E; Hex='E8 AD 8E E7 FF' },
  @{ Name='ProxyRectangleCandidateHouse'; Address=0x006DA6C0; Hex='E8 2B 10 E3 FF' },
  @{ Name='ProxySameTypeSelectedHouse'; Address=0x006DA7AC; Hex='E8 3F 0F E3 FF' },
  @{ Name='ProxySelectionGroup'; Address=0x005F45AF; Hex='A1 C8 EC A8 00' },
  @{ Name='ProxySameTypeFilter'; Address=0x00732580; Hex='85 C9 74 36 8A' },
  @{ Name='ProxyActionHouse01'; Address=0x006FFF25; Hex='E8 C6 B7 E0 FF' },
  @{ Name='ProxyActionHouse02'; Address=0x006FFFA8; Hex='E8 43 B7 E0 FF' },
  @{ Name='ProxyActionHouse03'; Address=0x007000D3; Hex='E8 18 B6 E0 FF' },
  @{ Name='ProxyActionHouse04'; Address=0x007000F1; Hex='E8 FA B5 E0 FF' },
  @{ Name='ProxyActionHouse05'; Address=0x00700197; Hex='E8 54 B5 E0 FF' },
  @{ Name='ProxyActionHouse06'; Address=0x007001F7; Hex='E8 F4 B4 E0 FF' },
  @{ Name='ProxyActionHouse07'; Address=0x007003F3; Hex='E8 F8 B2 E0 FF' },
  @{ Name='ProxyActionHouse08'; Address=0x00700580; Hex='E8 6B B1 E0 FF' },
  @{ Name='ProxyActionHouse09'; Address=0x00700827; Hex='E8 C4 AE E0 FF' },
  @{ Name='ProxyActionHouse10'; Address=0x007008AC; Hex='E8 3F AE E0 FF' },
  @{ Name='ProxyActionHouse11'; Address=0x00700ABD; Hex='E8 2E AC E0 FF' },
  @{ Name='ProxyActionHouse12'; Address=0x00700C49; Hex='E8 A2 AA E0 FF' },
  @{ Name='ProxyUnitObjectActionHouse01'; Address=0x0073FD93; Hex='E8 58 B9 DC FF' },
  @{ Name='ProxyUnitObjectActionHouse02'; Address=0x00740143; Hex='E8 A8 B5 DC FF' },
  @{ Name='ProxyUnitObjectActionHouse03'; Address=0x007401C7; Hex='E8 24 B5 DC FF' },
  @{ Name='ProxyUnitObjectActionHouse04'; Address=0x00740224; Hex='E8 C7 B4 DC FF' },
  @{ Name='ProxyUnitObjectActionHouse05'; Address=0x007402B9; Hex='E8 32 B4 DC FF' },
  @{ Name='ProxyUnitObjectActionHouse06'; Address=0x00740380; Hex='E8 6B B3 DC FF' },
  @{ Name='ProxyUnitObjectActionHouse07'; Address=0x007403F5; Hex='E8 F6 B2 DC FF' },
  @{ Name='ProxyUnitCellActionHouse01'; Address=0x007404BF; Hex='E8 2C B2 DC FF' },
  @{ Name='ProxyUnitCellActionHouse02'; Address=0x00740514; Hex='E8 D7 B1 DC FF' },
  @{ Name='ProxyUnitCellActionHouse03'; Address=0x00740731; Hex='E8 BA AF DC FF' },
  @{ Name='ProxyActionHousePointer'; Address=0x007007AC; Hex='8B 0D 4C 3D A8 00' },
  @{ Name='ProxyPlanningHousePointer'; Address=0x0070086F; Hex='8B 0D 4C 3D A8 00' },
  @{ Name='ProxyMegaMissionCall'; Address=0x006FFDE4; Hex='8B D3 E8 A5 70 F4 FF' },
  @{ Name='ProxyMegaMissionHouse'; Address=0x00646EE3; Hex='A1 4C 3D A8 00 8B 48 30' },
  @{ Name='ProxyDirectMegaMissionHouse'; Address=0x006FFC80; Hex='8B 0D 4C 3D A8 00 8B 51 30' },
  @{ Name='ProxyTargetEventHouse'; Address=0x006FFE1B; Hex='8B 15 4C 3D A8 00' }
)

$functionInvariants = @(
  # Both exits belong to the function hooked at 0x004801F0. Checking them
  # prevents confusing the adjacent function's ret 0x0C with this ret 8.
  @{ Name='LocalClearShroudEarlyReturn'; Address=0x00480281; Hex='C2 08 00' },
  @{ Name='LocalClearShroudNormalReturn'; Address=0x00480299; Hex='C2 08 00' },
  @{ Name='FootMouseOverCellReturnAction'; Address=0x004DDEC1; Hex='5F 8B C3 5E 5B 83 C4 0C C2 0C 00' },
  @{ Name='TriggerActionSuccessEpilogue'; Address=0x006DFDDB; Hex='B0 01 5F 5E 5D 5B 81 C4 40 02 00 00 C2 10 00' },
  @{ Name='StripClassRecheckCameosEntry'; Address=0x006AA600; Hex='A0 6B ED A8 00 81 EC 44 01 00 00' },
  @{ Name='InfantryClassDrawEntry'; Address=0x00518F90; Hex='83 EC 44 8B 44 24 48' }
)

foreach ($hook in ($hooks + $functionInvariants)) {
  [byte[]] $expected = @(
    $hook.Hex.Split(' ') | ForEach-Object {
      [Convert]::ToByte($_, 16)
    }
  )
  [byte[]] $actual = Read-PeBytesAtVa `
    -Path $gameExe `
    -VirtualAddress $hook.Address `
    -Length $expected.Length
  if ([BitConverter]::ToString($actual) -ne
      [BitConverter]::ToString($expected)) {
    throw ('Hook bytes differ: {0} at 0x{1:X8}' -f
      $hook.Name, $hook.Address)
  }
}

$aresHooks = @()
foreach ($line in Get-Content -LiteralPath $aresInj) {
  if ($line -match
      '^\s*([0-9A-Fa-f]+)\s*=\s*([^,]+),\s*([0-9A-Fa-f]+)\s*$') {
    $aresHooks += [PSCustomObject]@{
      Name = $Matches[2].Trim()
      Start = [Convert]::ToUInt32($Matches[1], 16)
      Length = [Convert]::ToUInt32($Matches[3], 16)
    }
  }
}

$aresDrawTypeHook = @(
  $aresHooks | Where-Object {
    $_.Start -eq 0x0073B4A0 -and
    $_.Length -eq 9 -and
    $_.Name -eq 'UnitClass_DrawVXL_WaterType'
  }
)
if ($aresDrawTypeHook.Count -ne 1) {
  throw 'Required Ares UnitClass_DrawVXL_WaterType hook is missing or changed.'
}

$overlaps = @()
foreach ($hook in $hooks) {
  $length = $hook.Hex.Split(' ').Count
  foreach ($aresHook in $aresHooks) {
    if ($hook.Address -lt ($aresHook.Start + $aresHook.Length) -and
        $aresHook.Start -lt ($hook.Address + $length)) {
      $overlaps += "$($hook.Name) / $($aresHook.Name)"
    }
  }
}

if ($overlaps.Count -gt 0) {
  throw "Active feature hooks overlap Ares hooks: $($overlaps -join ', ')"
}

Write-Output "[OK] Supported executable, Ares runtime and all active hook bytes verified."
Write-Output "[OK] Ares disguise-art continuation at 0x0073B4DA is verified."
Write-Output "[OK] No active feature hook overlaps Ares.dll.inj."
