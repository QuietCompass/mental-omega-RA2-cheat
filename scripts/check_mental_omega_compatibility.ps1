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
  @{ Name='ShroudSpecialMove'; Address=0x004DDE85; Hex='8A 88 8D 0C 00 00' },
  @{ Name='ShroudMoveClick'; Address=0x004DE26B; Hex='38 98 8D 0C 00 00' },
  @{ Name='GameOverlay'; Address=0x004F455D; Hex='E8 3E 04 0E 00' },
  @{ Name='InstantBuild'; Address=0x004C9B63; Hex='8D 7E 2C 8B CF' },
  @{ Name='VehicleSelectWeapon'; Address=0x007F5F54; Hex='D0 6C 74 00' },
  @{ Name='InfantrySelectWeapon'; Address=0x007EB33C; Hex='E0 18 52 00' },
  @{ Name='AircraftSelectWeapon'; Address=0x007E2588; Hex='30 33 6F 00' },
  @{ Name='BuildingSelectWeapon'; Address=0x007E41A0; Hex='30 33 6F 00' },
  @{ Name='HiddenRelease'; Address=0x0069328B; Hex='E8 20 87 E1 FF' },
  @{ Name='HiddenForceKey'; Address=0x00700668; Hex='E8 53 EF E4 FF' },
  @{ Name='HiddenCellAction'; Address=0x004AE927; Hex='FF 95 40 01 00 00' },
  @{ Name='HiddenCloakDeselect'; Address=0x00703836; Hex='FF 92 50 01 00 00' },
  @{ Name='HiddenUndetectedDeselect'; Address=0x006F4F34; Hex='FF 92 50 01 00 00' },
  @{ Name='HiddenShroudDeselect'; Address=0x004D8DF5; Hex='FF 90 50 01 00 00' },
  @{ Name='BuildAnywhereAdjacency'; Address=0x004A8EB0; Hex='A1 4C 3D A8 00' },
  @{ Name='BuildPreviewShroud'; Address=0x0047ED79; Hex='E8 E2 75 10 00 84 C0 74 38' },
  @{ Name='BuildFootprintShroud'; Address=0x004A9161; Hex='E8 FA D1 0D 00 84 C0 75 18' },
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
  @{ Name='RadarShroudQuery'; Address=0x00655D4F; Hex='E8 0C 06 F3 FF' },
  @{ Name='RadarFogQuery'; Address=0x00655D74; Hex='E8 27 07 F3 FF' },
  @{ Name='RadarEvents'; Address=0x00657537; Hex='E8 C4 8A 00 00' },
  @{ Name='HiddenUnitDisplay'; Address=0x005F4B2C; Hex='8A 44 24 2C 84 C0' },
  @{ Name='InfantryShapeVisual'; Address=0x00705E27; Hex='8B 8C 24 94 00 00 00' },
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
  @{ Name='LocalSelectAllUnitsSpawnedAction'; Address=0x00692766; Hex='8A 87 D4 03 00 00' },
  @{ Name='LocalSelectAllUnitsSpawnedSelect'; Address=0x005F4578; Hex='8A 87 D4 03 00 00' },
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
  @{ Name='GarrisonRepairOwner'; Address=0x006927E7; Hex='8B CE FF 50 3C' },
  @{ Name='GarrisonRepairCursor'; Address=0x006927FB; Hex='FF 92 94 00 00 00' },
  @{ Name='ProxyObjectCursor'; Address=0x0069263E; Hex='8B C8 FF 52 74' },
  @{ Name='ProxyCellCursor'; Address=0x00692664; Hex='8B C8 FF 52 70' },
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
  @{ Name='ProxyInfantryCellEntry'; Address=0x0051F80E; Hex='E8 DD BE FE FF' },
  @{ Name='ProxyInfantryCellWeapon'; Address=0x0051F84D; Hex='E8 9E BE FE FF' },
  @{ Name='ProxyInfantryCellDeployed'; Address=0x0051F8AE; Hex='E8 3D BE FE FF' },
  @{ Name='ProxyActionHousePointer'; Address=0x007007AC; Hex='8B 0D 4C 3D A8 00' },
  @{ Name='ProxyPlanningHousePointer'; Address=0x0070086F; Hex='8B 0D 4C 3D A8 00' },
  @{ Name='ProxyMegaMissionCall'; Address=0x006FFDE4; Hex='8B D3 E8 A5 70 F4 FF' },
  @{ Name='ProxyMegaMissionHouse'; Address=0x00646EE3; Hex='A1 4C 3D A8 00 8B 48 30' },
  @{ Name='ProxyDirectMegaMissionHouse'; Address=0x006FFC80; Hex='8B 0D 4C 3D A8 00 8B 51 30' },
  @{ Name='ProxyTargetEventHouse'; Address=0x006FFE1B; Hex='8B 15 4C 3D A8 00' }
)

$functionInvariants = @(
  @{ Name='RepairWrenchEvent'; Address=0x004AC0E7; Hex='6A 15 89 11 88 41 04 8B 0D 4C 3D A8 00 8B 51 30' },
  @{ Name='RepairWrenchState'; Address=0x00450813; Hex='8A 86 E8 06 00 00 84 C0' },
  @{ Name='FactoryStepTimer'; Address=0x004C9B68; Hex='E8 C3 CA F5 FF 85 C0 75 49 8B 46 38 85 C0 74 42 8B 4E 3C' },
  @{ Name='FactoryApplyStep'; Address=0x004C9B7B; Hex='8B 56 24 03 D1 B3 01 89 56 24' },
  @{ Name='FactoryFinalCharge'; Address=0x004C9BC5; Hex='8B 7E 60 EB 02' },
  @{ Name='FactoryDebit'; Address=0x004C9BF1; Hex='8B 4E 6C 57 E8 96 FB 02 00' },
  @{ Name='RepairModeBranch'; Address=0x006927CD; Hex='A0 98 09 88 00 84 C0 74 3F' },
  @{ Name='RepairCursorResult'; Address=0x00692801; Hex='84 C0 C7 44 24 10 0A 00 00 00 75 08 C7 44 24 10 0F 00 00 00' },
  @{ Name='SellModeOwnerUnmodified'; Address=0x006929DE; Hex='8B CE FF 52 3C' },
  @{ Name='ProxyObjectQuery'; Address=0x00692634; Hex='E8 97 2D EA FF 8B 10 6A 00 56' },
  @{ Name='InfantryDriveCapture'; Address=0x0051E84B; Hex='5F 5E 5D B8 09 00 00 00 5B 83 C4 28 C2 08 00' },
  @{ Name='InfantryCellVtable'; Address=0x007EB0C8; Hex='00 F8 51 00' },
  @{ Name='InfantryCellSource'; Address=0x0051F800; Hex='83 EC 0C 53 56 57 8B F9 8B 8F 1C 02 00 00' },
  @{ Name='InfantryCellEarlyReturn'; Address=0x0051F813; Hex='84 C0 75 0B 5F 5E 33 C0 5B 83 C4 0C C2 0C 00' },
  @{ Name='InfantryCellFootQuery'; Address=0x0051F831; Hex='8B CF E8 A8 E5 FB FF' },
  @{ Name='InfantryCellWeaponOwner'; Address=0x0051F847; Hex='8B 8F 1C 02 00 00' },
  @{ Name='InfantryCellDeployedOwner'; Address=0x0051F8A8; Hex='8B 8F 1C 02 00 00' },
  @{ Name='ProxyCellQuery'; Address=0x00692655; Hex='E8 76 2D EA FF 8B 4C 24 2C 8B 10 6A 00 51 56' },
  @{ Name='TacticalLeftUp'; Address=0x00693276; Hex='8B 54 24 30 50 8D 44 24 10 52 8D 4C 24 24 50 51 B9 E8 F7 87 00' },
  @{ Name='TacticalPress'; Address=0x004AC345; Hex='C6 81 D0 11 00 00 01 8B 10 89 91 D4 11 00 00' },
  @{ Name='TacticalReleaseCleanup'; Address=0x004AC2A0; Hex='5F 5E 5D 5B 83 C4 7C C2 14 00' },
  @{ Name='PrimaryForceFire'; Address=0x0070065C; Hex='A1 00 EC A8 00 8B 0D 70 F7 87 00 50' },
  @{ Name='CellClickDispatch'; Address=0x004AE921; Hex='FF 50 70 50 8B CF FF 95 40 01 00 00' },
  @{ Name='IntentArmorScoreEntry'; Address=0x00489180; Hex='83 EC 0C 56 8B F1 57 8B FA 85 F6' },
  @{ Name='IntentArmorScoreReturn'; Address=0x00489263; Hex='33 C0 5F 5E 83 C4 0C C2 08 00' },
  @{ Name='IntentCameraOrigin'; Address=0x006D2202; Hex='8B 8D B0 00 00 00 8B AD B4 00 00 00' },
  @{ Name='IntentOffscreenProjection'; Address=0x006D2213; Hex='2B F9 2B F5 89 38 8B CF 89 70 04' },
  @{ Name='CellMoveClickCaller'; Address=0x004D806F; Hex='E8 5C 61 00 00 8B 00 66 3B 05 88 3D 8B 00' },
  @{ Name='CellMoveClickFrame'; Address=0x004DE1D0; Hex='83 EC 34 53 56 8B F1 33 DB 8B 4C 24 48 57' },
  @{ Name='CellMoveClickAction'; Address=0x004DE1E9; Hex='FF 50 70 6A 01 57 B9 E8 F7 87 00 89 44 24 18 E8 63 A2 09 00 0F BF 17 88 44 24 48' },
  @{ Name='CellMoveClickType'; Address=0x004DE261; Hex='8B 16 8B CE FF 92 84 00 00 00' },
  @{ Name='CellMoveClickRejection'; Address=0x004DE271; Hex='75 17 8D 44 24 1C B9 E8 F7 87 00 50 E8 DE 80 0A 00 84 C0 0F 85 D8 02 00 00' },
  @{ Name='BuildPreviewTerrain'; Address=0x0047EE93; Hex='E8 88 D7 FF FF 84 C0 74 1C' },
  @{ Name='BuildFootprintResult'; Address=0x004A94D5; Hex='E8 96 FB FF FF 88 86 81 11 00 00' },
  @{ Name='BuildClickFootprint'; Address=0x004ABAB2; Hex='8A 85 81 11 00 00 84 C0 0F 84 B6 01 00 00' },
  @{ Name='MouseOverCellTypeLookup'; Address=0x004DDE7B; Hex='8B 17 8B CF FF 92 84 00 00 00' },
  @{ Name='MouseOverCellTerrain'; Address=0x004DDE8B; Hex='84 C9 74 24 6A 01 56 B9 E8 F7 87 00 E8 C4 A5 09 00' },
  @{ Name='InfantryShapeVisualCall'; Address=0x00705E24; Hex='FF 52 68' },
  @{ Name='HiddenShapeReturn'; Address=0x0070661C; Hex='02 66 70 00' },
  @{ Name='HiddenCloakContext'; Address=0x00703819; Hex='8B 8E 1C 02 00 00 A1 4C 3D A8 00 3B C8 74 14 8A 86 83 00 00 00 84 C0 74 0A 8B 16 8B CE' },
  @{ Name='HiddenUndetectedContext'; Address=0x006F4F27; Hex='E8 A4 21 D9 FF 84 C0 75 0A 8B 16 8B CE' },
  @{ Name='HiddenShroudContext'; Address=0x004D8DE8; Hex='E8 73 D5 0A 00 84 C0 74 0E 8B 06 8B CE' },
  @{ Name='UnitVoxelDrawEpilogue'; Address=0x0073C5DC; Hex='5F 5E 5D 5B 81 C4 B4 01 00 00 C2 20 00' },
  @{ Name='TeamCameraNativeEpilogue'; Address=0x006EE196; Hex='C6 86 80 00 00 00 01 5E 83 C4 18 C2 08 00' },
  @{ Name='GameOverlayContext'; Address=0x004F4558; Hex='B9 60 BC A8 00 E8 3E 04 0E 00' },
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

$radarChecks = @(
  @{ Address=0x00656DF0; Hex='53 8B 5C 24 08 56 8B F1 38 9E D8 14 00 00' },
  @{ Address=0x00508DF0; Hex='C6 81 79 57 00 00 00 A1 4C 3D A8 00' },
  @{ Address=0x00508F49; Hex='B9 E8 F7 87 00 50 E8 9C DE 14 00' },
  @{ Address=0x00657CE0; Hex='A1 50 35 B7 00 83 EC 24 85 C0 53 55 56 57 8B F9' },
  @{ Address=0x00657D77; Hex='E8 D4 DE FF FF' },
  @{ Address=0x006562D0; Hex='53 8B 5C 24 08 57 8B F9 83 3B 00' },
  @{ Address=0x00656E90; Hex='8A 91 DA 14 00 00 B8 01 00 00 00 84 D2 88 81 D9 14 00 00' },
  @{ Address=0x00660000; Hex='A1 B8 4D B0 00 57 33 FF 85 C0 7E 3D' }
)
foreach ($site in $radarChecks) {
  [byte[]] $bytes = Read-PeBytesAtVa $gameExe $site.Address $site.Hex.Split(' ').Count
  if ([BitConverter]::ToString($bytes).Replace('-', ' ') -ne $site.Hex) {
    throw ('Local radar instruction mismatch at 0x{0:X8}' -f $site.Address)
  }
}
Write-Output '[OK] Native radar display, terrain refresh, events and player recalculation verified.'

$sidebarChecks = @(
  @{ Address=0x1002C45D; Hex='6B 56 20 34 03 14 C5 8C 1B 0C 10' },
  @{ Address=0x1002C69A; Hex='8B 9D 8C 1B 0C 10 6B B5 98 1B 0C 10 34' },
  @{ Address=0x1002C6C0; Hex='53 E8 0A F7 FF FF 84 C0 75 07' },
  @{ Address=0x1002C6E0; Hex='55 E8 EA F6 FF FF 84 C0 75 12' },
  @{ Address=0x1002BDD0; Hex='83 EC 70 56 8B 74 24 78' },
  @{ Address=0x1002BE3E; Hex='C2 04 00' },
  @{ Address=0x1002BF06; Hex='C2 04 00' },
  @{ Address=0x1002C416; Hex='FF 45 10 FF 43 54' }
)
foreach ($site in $sidebarChecks) {
  [byte[]] $bytes = Read-PeBytesAtVa $aresDll $site.Address $site.Hex.Split(' ').Count
  if ([BitConverter]::ToString($bytes).Replace('-', ' ') -ne $site.Hex) {
    throw ('Ares sidebar instruction mismatch at 0x{0:X8}' -f $site.Address)
  }
}

$supportChecks = @(
  @{ Address=0x100496E5; Hex='56 E8 05 B9 FF FF 85 C0 74 13 6A 00 6A 09 6A 5C E8 26 E7 00 00 5F B8 4B E8 51 00 5E C3' },
  @{ Address=0x10035A59; Hex='FF 36 8B C8 E8 4E E4 FF FF' },
  @{ Address=0x10034D36; Hex='56 8B C8 E8 72 F1 FF FF' },
  @{ Address=0x10033EF5; Hex='80 BF E3 01 00 00 00 56 8B 74 24 24 C6 44 24 13 01 75 55' },
  @{ Address=0x10033F45; Hex='B9 E8 F7 87 00 50 E8 30 2A FF FF' },
  @{ Address=0x1002698B; Hex='B8 60 63 58 00 FF E0' },
  @{ Address=0x10033F50; Hex='84 C0 0F 94 C1 88 4C 24 13 84 C0 75 1B 85 DB 74 2D 6A 01 56 FF 35 4C 3D A8 00 8B CB 57 E8 DE 8D 03 00' },
  @{ Address=0x10033F94; Hex='8B 8F EC 01 00 00 0F B6 87 E3 01 00 00' },
  @{ Address=0x10033FA1; Hex='6A FF 50 51 E8 96 3E 02 00 33 C0 38 44 24 13' },
  @{ Address=0x10033FB2; Hex='0F 95 C0 5D 83 C0 7E 5B 83 C4 10 C2 04 00' },
  @{ Address=0x10034BF7; Hex='8B 90 9C 00 00 00 83 FA 7E 77 35' }
)
foreach ($site in $supportChecks) {
  [byte[]] $bytes = Read-PeBytesAtVa $aresDll $site.Address $site.Hex.Split(' ').Count
  if ([BitConverter]::ToString($bytes).Replace('-', ' ') -ne $site.Hex) {
    throw ('Ares support targeting instruction mismatch at 0x{0:X8}' -f $site.Address)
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

foreach ($required in @(
  @{ Name='InfantryClass_GetActionOnObject_CanCapture'; Start=0x0051E7BF; Length=6 },
  @{ Name='InfantryClass_GetActionOnCell_Deactivated'; Start=0x0051F808; Length=6 },
  @{ Name='SuperWeaponTypeClass_GetAction'; Start=0x006CEF84; Length=7 },
  @{ Name='RadarClass_GetMouseAction_CustomSWAction'; Start=0x00653B3A; Length=5 },
  @{ Name='DisplayClass_LeftMouseButtonUp'; Start=0x004AC20C; Length=7 }
)) {
  $found = @($aresHooks | Where-Object {
    $_.Name -eq $required.Name -and $_.Start -eq $required.Start -and
    $_.Length -eq $required.Length
  })
  if ($found.Count -ne 1) { throw "Ares UI entry mismatch: $($required.Name)" }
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
Write-Output "[OK] $($hooks.Count) sites and $($functionInvariants.Count) additional instruction checks."
Write-Output "[OK] Ares disguise-art continuation at 0x0073B4DA is verified."
Write-Output "[OK] Verified $($sidebarChecks.Count) Ares dynamic sidebar and removal checks."
Write-Output "[OK] Verified $($supportChecks.Count) Ares support targeting checks and the support and infantry UI entries."
Write-Output "[OK] No active feature hook overlaps Ares.dll.inj."
