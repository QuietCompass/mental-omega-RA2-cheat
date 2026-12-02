[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$modelPath = Join-Path $repoRoot 'src\protocol\model.h'
$catalogPath =
  Join-Path $repoRoot 'src\frontend\desktop\src\feature_catalog.js'
$technologyUnlockPath =
  Join-Path $repoRoot 'src\backend\features\technology_unlock.cc'
$selectAllUnitsPath =
  Join-Path $repoRoot 'src\backend\features\select_all_units.cc'
$forceInputPath =
  Join-Path $repoRoot 'src\backend\features\force_input.cc'
$hiddenUnitDisplayPath =
  Join-Path $repoRoot 'src\backend\features\hidden_unit_display.cc'
$houseControlPath =
  Join-Path $repoRoot 'src\backend\features\house_control.cc'
$garrisonRepairPath =
  Join-Path $repoRoot 'src\backend\features\garrisoned_building_repair.cc'
$aircraftRecallPath =
  Join-Path $repoRoot 'src\backend\features\aircraft_recall.cc'
$unitProxyControlPath =
  Join-Path $repoRoot 'src\backend\features\unit_proxy_control.cc'
$backendSessionPath =
  Join-Path $repoRoot 'src\frontend\desktop\src\backend_session.js'
$frontendMainPath =
  Join-Path $repoRoot 'src\frontend\desktop\src\main.js'
$frontendIndexPath =
  Join-Path $repoRoot 'src\frontend\desktop\src\index.html'
$hookPointPath =
  Join-Path $repoRoot 'src\backend\hook\hook_point.h'
$cmakePath = Join-Path $repoRoot 'CMakeLists.txt'
$pyprojectPath = Join-Path $repoRoot 'pyproject.toml'
$uvLockPath = Join-Path $repoRoot 'uv.lock'
$versionTemplatePath = Join-Path $repoRoot 'src\version.h.in'
$cargoPath =
  Join-Path $repoRoot 'src\frontend\desktop\src-tauri\Cargo.toml'
$tauriConfigPath =
  Join-Path $repoRoot 'src\frontend\desktop\src-tauri\tauri.conf.json'

$model = Get-Content -LiteralPath $modelPath -Raw -Encoding UTF8
$catalog = Get-Content -LiteralPath $catalogPath -Raw -Encoding UTF8
$technologyUnlock =
  Get-Content -LiteralPath $technologyUnlockPath -Raw -Encoding UTF8
$selectAllUnits =
  Get-Content -LiteralPath $selectAllUnitsPath -Raw -Encoding UTF8
$forceInput =
  Get-Content -LiteralPath $forceInputPath -Raw -Encoding UTF8
$hiddenUnitDisplay =
  Get-Content -LiteralPath $hiddenUnitDisplayPath -Raw -Encoding UTF8
$houseControl =
  Get-Content -LiteralPath $houseControlPath -Raw -Encoding UTF8
$garrisonRepair =
  Get-Content -LiteralPath $garrisonRepairPath -Raw -Encoding UTF8
$aircraftRecall =
  Get-Content -LiteralPath $aircraftRecallPath -Raw -Encoding UTF8
$unitProxyControl =
  Get-Content -LiteralPath $unitProxyControlPath -Raw -Encoding UTF8
$backendSession =
  Get-Content -LiteralPath $backendSessionPath -Raw -Encoding UTF8
$frontendMain =
  Get-Content -LiteralPath $frontendMainPath -Raw -Encoding UTF8
$frontendIndex =
  Get-Content -LiteralPath $frontendIndexPath -Raw -Encoding UTF8
$hookPoints =
  Get-Content -LiteralPath $hookPointPath -Raw -Encoding UTF8
$cmake = Get-Content -LiteralPath $cmakePath -Raw -Encoding UTF8
$pyproject = Get-Content -LiteralPath $pyprojectPath -Raw -Encoding UTF8
$uvLock = Get-Content -LiteralPath $uvLockPath -Raw -Encoding UTF8
$versionTemplate =
  Get-Content -LiteralPath $versionTemplatePath -Raw -Encoding UTF8
$cargo = Get-Content -LiteralPath $cargoPath -Raw -Encoding UTF8
$tauriConfig =
  Get-Content -LiteralPath $tauriConfigPath -Raw -Encoding UTF8 |
    ConvertFrom-Json

$enumByName = @{}
foreach ($match in [regex]::Matches(
    $model,
    'k(?<name>[A-Za-z0-9_]+)\s*=\s*(?<id>[0-9]+)')) {
  $enumByName[$match.Groups['name'].Value] =
    [int] $match.Groups['id'].Value
}

$defaultByName = @{}
foreach ($match in [regex]::Matches(
    $model,
    '\{FnLabel::k(?<name>[A-Za-z0-9_]+),\s*(?<default>true|false)\}')) {
  $defaultByName[$match.Groups['name'].Value] =
    $match.Groups['default'].Value -eq 'true'
}

$frontendFeatures = @([regex]::Matches(
  $catalog,
  "(?s)\{\s*id:\s*(?<id>[0-9]+),\s*" +
    "protocolLabel:\s*'(?<name>[A-Za-z0-9_]+)'.*?" +
    "defaultValue:\s*(?<default>true|false),\s*\}"
))

if ($frontendFeatures.Count -ne $defaultByName.Count) {
  throw "Feature count differs: backend=$($defaultByName.Count), frontend=$($frontendFeatures.Count)"
}

foreach ($feature in $frontendFeatures) {
  $name = $feature.Groups['name'].Value
  $id = [int] $feature.Groups['id'].Value
  $default = $feature.Groups['default'].Value -eq 'true'
  if (-not $enumByName.ContainsKey($name)) {
    throw "Frontend feature is absent from FnLabel: $name"
  }
  if ($enumByName[$name] -ne $id) {
    throw "Feature ID differs for ${name}: backend=$($enumByName[$name]), frontend=$id"
  }
  if (-not $defaultByName.ContainsKey($name) -or
      $defaultByName[$name] -ne $default) {
    throw "Default state differs for $name"
  }
}

if (-not $technologyUnlock.Contains(
    'FactoryClass::FindByOwnerAndProduct')) {
  throw 'Technology retirement must inspect the native queue before removing a cameo.'
}
foreach ($requiredRefreshGuard in @(
    'kHpLocalTechRecheckCameos',
    'kHpLocalTechPreventUnlockedCameoRemoval',
    'EnsureRetainedCameos',
    'CaptureBuildableSidebarTechnology',
    'locked_ids_')) {
  if (-not $technologyUnlock.Contains($requiredRefreshGuard)) {
    throw "Technology unlock is missing its event-driven refresh guard: $requiredRefreshGuard"
  }
}
foreach ($requiredScenarioOwnerGuard in @(
    'CCINIClass::LoadINIFile',
    'map_ini->Exists(tech->ID, "Owner")',
    'tech->GetOwners() & side_owner_mask',
    'HouseTypeClass::Array',
    'FindParentCountryIndex',
    'scenario_faction_ids_',
    'scenario->FileName',
    'ClearFactionSourcesForUnloadedScenario',
    'CCINIClass::UnloadINIFile')) {
  if (-not $technologyUnlock.Contains($requiredScenarioOwnerGuard)) {
    throw "Faction technology is missing its scenario Owner guard: $requiredScenarioOwnerGuard"
  }
}
if ([regex]::IsMatch($technologyUnlock, '(?m)^\s*tech->Owners\s*=')) {
  throw 'Faction technology must read the merged runtime Owner mask without mutating it.'
}
if ($technologyUnlock.Contains('milliseconds(250)') -or
    $technologyUnlock.Contains('RestoreCameos')) {
  throw 'Technology unlock must not restore cameos with the former 250 ms polling loop.'
}
foreach ($forbiddenFactoryMutation in @(
    'SetFactoryForObject',
    'RemoveOneFromQueue',
    'AbandonProduction',
    'DemandProduction')) {
  if ($technologyUnlock.Contains($forbiddenFactoryMutation)) {
    throw "Technology unlock must not mutate production factories: $forbiddenFactoryMutation"
  }
}
foreach ($currentFactoryAssignment in @(
    'CurrentFactory\s*=',
    'CurrentFactory\s*\+=')) {
  if ([regex]::IsMatch($technologyUnlock, $currentFactoryAssignment)) {
    throw "Technology unlock must not rebind BuildType::CurrentFactory: $currentFactoryAssignment"
  }
}

if ([regex]::IsMatch($selectAllUnits, '->Selectable\s*=')) {
  throw 'Local selection must not mutate synchronized runtime type definitions.'
}
foreach ($requiredLocalSelectionGuard in @(
    'kHpLocalSelectAllUnits',
    'kHpLocalSelectAllUnitsRectangle',
    'AbstractFlags::Foot',
    'IsUnitSelectionCandidate',
    'buildings, targeting and simulation callers retain',
    'call dword ptr [eax + 13Ch]',
    'ObjectClass::Select',
    'Tactical rectangle selection',
    'CanBeSelectedNow')) {
  if (-not $selectAllUnits.Contains($requiredLocalSelectionGuard)) {
    throw "Local selection is missing its UI-only guard: $requiredLocalSelectionGuard"
  }
}

foreach ($requiredNarrativeCameraGuard in @(
    'kHpNarrativeMoveCamera',
    'kHpNarrativeCenterCamera',
    'kHpNarrativeJumpCameraHome',
    'kHpNarrativeSetFollowObject',
    'kHpNarrativeCenterMapOnTeam',
    'kHpNarrativeCenterMapOnTeamStandalone',
    'CompleteCenterMapOnTeamAction')) {
  if (-not $forceInput.Contains($requiredNarrativeCameraGuard)) {
    throw "Narrative input unlock is missing a camera guard: $requiredNarrativeCameraGuard"
  }
}
if (-not $hookPoints.Contains('0x006DEDFF') -or
    $hookPoints.Contains('0x006DED1C')) {
  throw 'MoveCameraToWaypoint must use its actual inline handler at 0x006DEDFF.'
}

foreach ($requiredHiddenInfantryGuard in @(
    'InfantryClass::Array',
    'DrawHiddenInfantryLocally',
    'VisualCharacter(VARIANT_FALSE, nullptr)',
    'VisualType::Hidden',
    'DrawIfVisible(bounds, true, 0)',
    'cmp eax, 2',
    'vtable slot 0x454 is',
    'Phobos'' 0x006F534E')) {
  if (-not $hiddenUnitDisplay.Contains($requiredHiddenInfantryGuard)) {
    throw "Hidden infantry redraw is missing its visual guard: $requiredHiddenInfantryGuard"
  }
}
if ($hiddenUnitDisplay.Contains('kHpHiddenInfantryConcreteDraw') -or
    $hookPoints.Contains('0x006F536F') -or
    $hookPoints.Contains('kBytesHiddenInfantryConcreteDraw')) {
  throw 'Hidden infantry must not use the unreachable DrawExtras block at 0x006F536F.'
}
foreach ($requiredDisguiseGuard in @(
    'ResolveAresUnitDrawType',
    'selected_type == disguise',
    'selected_type != unit->Type',
    'kHpDisguisedUnitAresContinuation',
    'mov eax, dword ptr [ebp + 0x538]')) {
  if (-not $hiddenUnitDisplay.Contains($requiredDisguiseGuard)) {
    throw "Hidden disguise drawing is missing its Ares guard: $requiredDisguiseGuard"
  }
}
if ($hookPoints.Contains('kHpDisguisedUnitDisplay') -or
    [regex]::IsMatch(
      $hookPoints,
      'HookPoint\s+\w+\s*=\s*\{\s*0x0073B4AD') -or
    -not $hookPoints.Contains('0x0073B4DA') -or
    -not $hookPoints.Contains('kBytesDisguisedUnitAresContinuation')) {
  throw 'Disguise drawing must hook the Ares continuation, not the bypassed vanilla block.'
}

foreach ($requiredHouseControlGuard in @(
    'HouseClass::CurrentPlayer = house',
    'MapClass::UnselectAll',
    'FindHouse(original_house_id_)',
    'original_house_identity_',
    'SidebarNeedsRepaint')) {
  if (-not $houseControl.Contains($requiredHouseControlGuard)) {
    throw "House control is missing its restoration guard: $requiredHouseControlGuard"
  }
}
foreach ($forbiddenHouseMutation in @(
    'SetOwningHouse',
    'IsHumanPlayer =',
    'IsInPlayerControl =',
    'QueueMission',
    'ForceMission')) {
  if ($houseControl.Contains($forbiddenHouseMutation)) {
    throw "House control must not mutate synchronized house/unit state: $forbiddenHouseMutation"
  }
}
if (-not $backendSession.Contains("type: 'control_house'") -or
    -not $backendSession.Contains('onHouseControl')) {
  throw 'Desktop session is missing the experimental house-control protocol.'
}

foreach ($requiredGarrisonRepairGuard in @(
    'kHpGarrisonRepairOwner',
    'owner->IsNeutral()',
    'building->Occupants',
    'occupant->Owner == current',
    'return current')) {
  if (-not $garrisonRepair.Contains($requiredGarrisonRepairGuard)) {
    throw "Garrison repair is missing its local eligibility guard: $requiredGarrisonRepairGuard"
  }
}
foreach ($forbiddenGarrisonRepairMutation in @(
    'SetOwningHouse',
    'SetRepairState',
    'EventClass::AddEvent',
    'IsBeingRepaired =',
    'Health =')) {
  if ($garrisonRepair.Contains($forbiddenGarrisonRepairMutation)) {
    throw "Garrison repair must not mutate synchronized state: $forbiddenGarrisonRepairMutation"
  }
}
foreach ($ownerAssignment in @(
    'building->Owner\s*=(?!=)',
    'occupant->Owner\s*=(?!=)')) {
  if ([regex]::IsMatch($garrisonRepair, $ownerAssignment)) {
    throw "Garrison repair must not assign an owner: $ownerAssignment"
  }
}

foreach ($requiredProxyGuard in @(
    'IsSupportedProxyObject',
    'AbstractFlags::Foot',
    'techno->IsArmed()',
    'MapClass::UnselectAll',
    'SelectedGroupOwner',
    'CommandHouseIndexForSource',
    'house->ArrayIndex',
    'kHpProxyMegaMissionCall',
    'kHpProxyTargetEventHouse',
    'kHpProxyUnitCellActionHouse01',
    'kUnitActionHouseHooks',
    'RestoreAll')) {
  if (-not $unitProxyControl.Contains($requiredProxyGuard)) {
    throw "Unit proxy control is missing its safety guard: $requiredProxyGuard"
  }
}
foreach ($forbiddenProxyMutation in @(
    'HouseClass::CurrentPlayer =',
    'SetOwningHouse',
    'QueueMission',
    'ForceMission',
    'SetRepairState',
    'IsBeingRepaired =',
    'Health =',
    'IsHumanPlayer =',
    'IsInPlayerControl =')) {
  if ($unitProxyControl.Contains($forbiddenProxyMutation)) {
    throw "Unit proxy control must not mutate synchronized state: $forbiddenProxyMutation"
  }
}
foreach ($proxyAssignment in @(
    '->Owner\s*=(?!=)',
    '->Mission\s*=(?!=)',
    '->CurrentMission\s*=(?!=)')) {
  if ([regex]::IsMatch($unitProxyControl, $proxyAssignment)) {
    throw "Unit proxy control contains a forbidden assignment: $proxyAssignment"
  }
}
if ($enumByName['ProxyUnitControl'] -ne 42 -or
    -not $defaultByName.ContainsKey('ProxyUnitControl') -or
    $defaultByName['ProxyUnitControl']) {
  throw 'ProxyUnitControl must keep stable protocol ID 42 and default false.'
}
if (-not $catalog.Contains("protocolLabel: 'ProxyUnitControl'") -or
    -not $catalog.Contains('id: 42')) {
  throw 'Desktop catalog is missing verified unit proxy control.'
}

foreach ($requiredAircraftRecallGuard in @(
    'AircraftClass::Array',
    'HouseClass::CurrentPlayer',
    '!owner->IsNeutral()',
    '!owner->IsControlledByCurrentPlayer()',
    '!current->IsAlliedWith(owner)',
    'aircraft->IsOnMap',
    'aircraft->Owner->ArrayIndex',
    'EventType::DEPLOY',
    'EventClass::AddEvent')) {
  if (-not $aircraftRecall.Contains($requiredAircraftRecallGuard)) {
    throw "Aircraft recall is missing its native-event guard: $requiredAircraftRecallGuard"
  }
}
foreach ($forbiddenAircraftRecallMutation in @(
    'QueueMission',
    'ForceMission',
    'SetOwningHouse',
    'SetDestination',
    'SetTarget',
    'Passengers.Clear',
    'Health =',
    'Owner =')) {
  if ($aircraftRecall.Contains($forbiddenAircraftRecallMutation)) {
    throw "Aircraft recall must not mutate aircraft state: $forbiddenAircraftRecallMutation"
  }
}
if (-not $backendSession.Contains("type: 'recall_enemy_aircraft'") -or
    -not $backendSession.Contains('onAircraftRecall') -or
    -not $frontendMain.Contains('recallEnemyAircraft') -or
    -not $frontendIndex.Contains('id="recall-enemy-aircraft"')) {
  throw 'Desktop client is missing the one-shot enemy-aircraft recall action.'
}

$cmakeVersionMatch = [regex]::Match(
  $cmake,
  'project\(\s*MentalOmegaLocalAssist\s+VERSION\s+(?<version>[0-9]+\.[0-9]+\.[0-9]+)'
)
$cargoVersionMatch = [regex]::Match(
  $cargo,
  '(?ms)^\[package\].*?^version\s*=\s*"(?<version>[0-9]+\.[0-9]+\.[0-9]+)"'
)
$pyprojectVersionMatch = [regex]::Match(
  $pyproject,
  '(?ms)^\[project\].*?^version\s*=\s*"(?<version>[0-9]+\.[0-9]+\.[0-9]+)"'
)
$uvLockVersionMatch = [regex]::Match(
  $uvLock,
  '(?ms)^\[\[package\]\]\r?\nname\s*=\s*"mental-omega-local-assist-build"\r?\nversion\s*=\s*"(?<version>[0-9]+\.[0-9]+\.[0-9]+)"'
)
if (-not $cmakeVersionMatch.Success -or
    -not $cargoVersionMatch.Success -or
    -not $pyprojectVersionMatch.Success -or
    -not $uvLockVersionMatch.Success) {
  throw 'Could not read all CMake, Cargo, Python and lock-file product versions.'
}
$productVersions = @(
  $cmakeVersionMatch.Groups['version'].Value
  $cargoVersionMatch.Groups['version'].Value
  $pyprojectVersionMatch.Groups['version'].Value
  $uvLockVersionMatch.Groups['version'].Value
  [string] $tauriConfig.version
)
if (@($productVersions | Select-Object -Unique).Count -ne 1) {
  throw "Product versions differ: $($productVersions -join ', ')"
}
if ($productVersions[0] -ne '7.24.5') {
  throw "Unexpected product version: $($productVersions[0]); expected 7.24.5"
}
foreach ($placeholder in @(
    '@PROJECT_VERSION_MAJOR@',
    '@PROJECT_VERSION_MINOR@',
    '@PROJECT_VERSION_PATCH@')) {
  if (-not $versionTemplate.Contains($placeholder)) {
    throw "Generated backend version is missing placeholder: $placeholder"
  }
}

Write-Output (
  '[OK] Backend/frontend feature IDs and default states match ({0} features).' `
    -f $frontendFeatures.Count
)
Write-Output (
  '[OK] Technology retirement reads native queues without mutating or ' +
  'rebinding production factories.'
)
Write-Output '[OK] Faction technology adds only current-map explicit Owner types.'
Write-Output '[OK] Unit selection uses UI-only hooks without mutating runtime types.'
Write-Output '[OK] Narrative input unlock covers trigger, team-script and follow camera paths.'
Write-Output '[OK] Hidden infantry uses a filtered post-Ground native SHP pass.'
Write-Output '[OK] Disguise drawing corrects only Ares-selected disguise art after its continuation.'
Write-Output '[OK] House control switches only the validated local CurrentPlayer pointer.'
Write-Output '[OK] Garrison repair changes only local repair-mode eligibility.'
Write-Output '[OK] Unit proxy changes only verified selection/action and event-sender paths.'
Write-Output '[OK] Aircraft recall queues only owner-authored native DEPLOY events.'
Write-Output (
  '[OK] CMake, backend, Cargo, Tauri and Python bootstrap use product ' +
  "version $($productVersions[0])."
)
