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
$aircraftRecall += Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\aircraft_recall.h') -Raw -Encoding UTF8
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
    'sidebar::InstallChecks',
    'AresShouldRemoveCameo',
    'kAresDrawItemsOperand',
    'kAresRecheckItemsOperand',
    'kAresRecheckCountOperand',
    'view->Observe(sidebar_items_)',
    'sidebar_retry_ticks_',
    'EnsureRetainedCameos',
    'ensure_source(faction_ids_)',
    'ensure_source(scenario_faction_ids_)',
    'ensure_source(selected_ids_)',
    'ensure_source(catalog_ids_)',
    'ensure_source(retiring_ids_)')) {
  if (-not $technologyUnlock.Contains($requiredRefreshGuard)) {
    throw "Technology unlock is missing its event-driven refresh guard: $requiredRefreshGuard"
  }
}
if ($technologyUnlock -match 'CaptureBuildableSidebarTechnology|locked_ids_|build_technology_lock_enabled_|shroud_target' -or
    $enumByName.Values -contains 40) {
  throw 'The retired build lock and shroud selection path must stay removed.'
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
$sidebarSource = Get-Content -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\sidebar_cameos.h') -Raw -Encoding UTF8
if (-not $sidebarSource.Contains('v.count != count') -or
    -not $sidebarSource.Contains('v.capacity < count') -or
    -not $sidebarSource.Contains('after->Find(key)') -or
    -not $sidebarSource.Contains('memory.RestoreHook(checks[0])') -or
    $technologyUnlock.Contains('sidebar->Tabs[tab].CameoCount >=')) {
  throw 'Dynamic sidebar validation, native insert verification or rollback missing.'
}
foreach ($forbiddenFactoryMutation in @(
    'SetFactoryForObject',
    'RemoveOneFromQueue',
    'AbandonProduction',
    'DemandProduction')) {
  if (($technologyUnlock + $sidebarSource).Contains($forbiddenFactoryMutation)) {
    throw "Technology unlock must not mutate production factories: $forbiddenFactoryMutation"
  }
}
foreach ($currentFactoryAssignment in @(
    'CurrentFactory\s*=',
    'CurrentFactory\s*\+=')) {
  if ([regex]::IsMatch(($technologyUnlock + $sidebarSource), $currentFactoryAssignment)) {
    throw "Technology unlock must not rebind BuildType::CurrentFactory: $currentFactoryAssignment"
  }
}

if ([regex]::IsMatch($selectAllUnits, '->Selectable\s*=')) {
  throw 'Local selection must not mutate synchronized runtime type definitions.'
}
if ([regex]::IsMatch($selectAllUnits, '->Spawned\s*=')) {
  throw 'Local selection must not mutate the runtime Spawned instance flag.'
}
foreach ($requiredLocalSelectionGuard in @(
    'kHpLocalSelectAllUnits',
    'kHpLocalSelectAllUnitsSpawnedAction',
    'kHpLocalSelectAllUnitsSpawnedSelect',
    'kHpLocalSelectAllUnitsRectangle',
    'AbstractFlags::Foot',
    'IsUnitSelectionCandidate',
    'jne restore_edx',
    'call dword ptr [eax + 13Ch]',
    'ReadSpawnedForObjectSelect',
    'ReadSpawnedForLocalSelectionAction',
    'mov al, byte ptr [edi + 3D4h]',
    'AllowRectangleSelectionCandidate',
    'jz native_call')) {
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
    'call DrawHiddenUnitShapesLocally',
    'hidden::SupplementUnitShape(',
    'u->CloakState != yrpp::CloakState::Cloaked',
    'u->Type->Voxel',
    'cmp esi, dword ptr [supplemental_shape]',
    'supplemental_shape = outer;',
    'VisualCharacter(VARIANT_FALSE, nullptr)',
    'VisualType::Hidden',
    'DrawIfVisible(bounds, true, 0)',
    'cmp eax, 2',
    'call DrawHiddenInfantryLocally',
    'call DrawHiddenDeploymentsLocally',
    'hidden::IsHiddenDeployment(b)',
    'LinkedDeployment(b->Type',
    'kHpInfantryShapeVisual, DrawHiddenShapeLocally')) {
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
    'kHpGarrisonRepairCursor',
    'object->GetOwningHouse()',
    'object->CanBeRepaired()',
    'object->WhatAmI() != yrpp::AbstractType::Building',
    'type->ClickRepairable',
    'type->Repairable',
    'building->IsStrange()',
    'Contains(*yrpp::InfantryClass::Array, occupant)',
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
    'type->(?:ClickRepairable|Repairable)\s*=(?!=)',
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
    'kHpProxyInfantryCellEntry',
    'kHpProxyInfantryCellWeapon',
    'kHpProxyInfantryCellDeployed',
    'proxy::InfantryCellControl(house, source, IsProxySource, EnemyComputer)',
    'CheckInfantryCellHouse',
    'kHpProxyObjectCursor',
    'kHpProxyCellCursor',
    'EnemyComputer(first->Owner)',
    'house->IsHumanPlayer',
    'house->LostConnection',
    'u->Owner == first->Owner',
    'proxy::Resolve(',
    'MouseOverCell(cell, fog, ignore_force)',
    'MouseOverObject(target, ignore_force)',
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
    'EventClass::AddEvent(',
    'PostMove(',
    'CellClickedAction(',
    'ObjectClickedAction(',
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
    'IsActiveParadropTransport',
    'Category::AirLift',
    'aircraft->HasPassengers',
    'Mission::ParadropApproach',
    'Mission::ParadropOverfly',
    '!owner->IsNeutral()',
    '!owner->IsControlledByCurrentPlayer()',
    '!current->IsAlliedWith(owner)',
    '!owner->IsAlliedWith(current)',
    '!original->IsAlliedWith(owner)',
    '!owner->IsAlliedWith(original)',
    'owner == current || owner == original',
    '!IsRecallEnemy(aircraft->Owner, current, original)',
    'aircraft->IsOnMap',
    'aircraft->Owner->ArrayIndex',
    'HasEventCapacity',
    'EventType::IDLE',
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
    'aircraft->Owner->IsNeutral() &&',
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

$inspectionSources = foreach ($module in @(
    'inspection', 'inspection_text', 'live_inspection', 'tech_catalog')) {
  Get-Content -Raw -Encoding UTF8 -LiteralPath (
    Join-Path $repoRoot "src\backend\features\$module.cc")
}
$inspection = $inspectionSources -join [Environment]::NewLine
$statusReader = [regex]::Match(
  $technologyUnlock, '(?ms)^void TechnologyUnlock::Inspect\(.*?^}').Value
if (-not $statusReader.Contains('player->CanBuild(') -or
    -not $inspection.Contains('frame < last_frame_') -or
    -not $inspection.Contains('catalog_.reset()') -or
    -not $inspection.Contains('factory->Owner != player') -or
    -not $inspection.Contains('ObjectClass::CurrentObjects') -or
    -not $inspection.Contains('LoadINIFile(scenario->FileName)')) {
  throw 'Inspection must scope live data to the current match, selection and house.'
}
if (($inspection + $statusReader) -match (
    'HookJump|WriteMemory|AddEvent\(|QueueMission|ForceMission|SetOwningHouse|' +
    'DemandProduction|CompletedProduction|AbandonProduction|SetDestination|' +
    'SetTarget|UnselectAll|(?:->|::)(?:Owner|Owners|Health|CurrentPlayer|' +
    'Mission|PowerOutput|PowerDrain|Balance|IsSuspended)\s*=(?!=)')) {
  throw 'Inspection cannot install hooks, enqueue commands or write gameplay state.'
}
foreach ($view in @('selection', 'catalog', 'production')) {
  if (-not $frontendIndex.Contains('data-view="' + $view + '"') -or
      -not $inspection.Contains('request.view == "' + $view + '"')) {
    throw "Missing inspection view: $view"
  }
}
if (-not $backendSession.Contains("type: 'inspect'") -or
    -not $model.Contains('state.inspection_version = 1;') -or
    -not $frontendMain.Contains('capture-selection')) {
  throw 'Desktop inspection capability or snapshot handler is missing.'
}

$trainerSource = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\hook\trainer.cc')
$techActionSource = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\protocol\tech_action.h')
if (-not $inspection.Contains('ReadMapCounts()') -or
    -not $trainerSource.Contains('request.epoch != inspection_.epoch()') -or
    -not $trainerSource.Contains('inspection_.HasCatalogId(request.id)') -or
    -not $techActionSource.Contains('TechActionExpired') -or
    -not $technologyUnlock.Contains('ensure_source(catalog_ids_)') -or
    -not $technologyUnlock.Contains('catalog_ids_.clear()') -or
    -not $technologyUnlock.Contains('Relock(removed, true)') -or
    -not $backendSession.Contains("type: 'unlock_tech'") -or
    -not $frontendMain.Contains('onGameShortcuts')) {
  throw 'Catalog unlock requires current-session validation and independent retirement.'
}

$shroud = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\local_shroud.cc')
$overlay = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\game_overlay.cc')
$menu = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\overlay_menu.cc')
$placement = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\build_anywhere.cc')
if (-not $placement.Contains('kHpBuildAnywhereAdjacency') -or
    -not $placement.Contains('kHpBuildFootprintShroud') -or
    -not $placement.Contains('kHpBuildPreviewShroud') -or
    -not $placement.Contains('RestoreHook') -or
    $placement -match 'kHpLocalClearShroud|kHpLocalShroudInteraction|->(Unshroud|Reveal|SetOwner)|WriteMemory|SetDestination|SetMission') {
  throw 'Building placement needs independent UI checks with native terrain and fog data intact.'
}
if ($shroud -match '(?:->|\.)MoveToShroud\s*=(?!=)' -or
    $shroud -match '->(SetDestination|QueueMission|ForceMission|MoveTo)\s*\(' -or
    -not $shroud.Contains('AllowsShroudedClick(') -or
    -not $shroud.Contains('action == yrpp::Action::Move') -or
    -not $shroud.Contains('{hook::kHpShroudMoveClick, CheckSpecialMoveClick}') -or
    -not $shroud.Contains('AllowsShroudedMove(type->MoveToShroud') -or
    -not $shroud.Contains('{hook::kHpShroudSpecialMove, AllowSpecialShroudMove}') -or
    -not $shroud.Contains('memory_->RestoreHook(item.point)') -or
    -not $shroud.Contains('change(*changed[--count], !enabled)') -or
    $forceInput.Contains('[ecx + 0x80]') -or
    $hiddenUnitDisplay -match '->(CloakState|Disguise|Owner|Health)\s*=(?!=)' -or
    $technologyUnlock.Contains('scenario->UniqueID')) {
  throw 'Local visuals must not change synchronized type, unit or team state.'
}
if (!$shroud.Contains('hook::AresSupportContext(base)') -or
    !$shroud.Contains('hook::AresSupportChecks(support_base_)') -or
    !$shroud.Contains('map->IsLocationShrouded(*where)') -or
    !$shroud.Contains('map->CoordinatesLegal(pos)') -or
    !$shroud.Contains('support::Shrouded(native, local, active') -or
    !$shroud.Contains('hook::kAresSupportCursorVisible') -or
    $shroud -match '->(Launch|ClickFire|Reveal|Unshroud|SetTarget|SetOnHold|SetCharge)\(|AddEvent\(|WriteMemory|->(CurrentSWTypeIndex|IsCharged|CloakState|Health|Owner)\s*=(?!=)|FireIntoShroud\s*=') {
  throw 'Support targeting must stay in the local Ares mouse path.'
}
Write-Output '[OK] Support targeting retains native cell and power checks when hidden shroud is enabled.'
$canvas = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\overlay_canvas.cc')
$gameLoop = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\hook\game_loop.cc')
$runtimeConfig = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'scripts\ra2_trainer_backend_mental_omega.toml')
if (-not $gameLoop.Contains('if (Config::instance()->desktop_bridge())') -or
    -not $gameLoop.Contains('if (server) server->Update();') -or
    -not $runtimeConfig.Contains('desktop_bridge = false')) {
  throw 'The in-game release must work without a desktop process or socket.'
}
if (-not $overlay.Contains('messages->Draw();') -or
    -not $overlay.Contains('DSurface::Composite') -or
    -not $overlay.Contains('RestoreHook(hook::kHpGameOverlay)') -or
    -not $overlay.Contains('RemoveWindowSubclass') -or
    -not $overlay.Contains('WM_IME_COMPOSITION') -or
    -not $menu.Contains('IndexCatalog()') -or
    -not $menu.Contains('Mission(unit.mission)') -or
    -not $menu.Contains('unit.garrison_capacity') -or
    -not $menu.Contains('factory.kind == "building"') -or
    -not $technologyUnlock.Contains('yrpp::SessionClass::IsSingleplayer()') -or
    -not $technologyUnlock.Contains('SidebarChanged()') -or
    -not $hiddenUnitDisplay.Contains('kHpInfantryShapeVisual') -or
    -not $hiddenUnitDisplay.Contains('body.HVA->FrameCount > 0') -or
    -not $hiddenUnitDisplay.Contains('kBytesUnitVoxelDrawEpilogue') -or
    -not $menu.Contains('case Control::Action:') -or
    -not $menu.Contains('case Control::Choice:') -or
    -not $overlay.Contains('menu.frame().Pick(') -or
    -not $overlay.Contains('placement.Resize(') -or
    -not $gameLoop.Contains('trainer->UpdateInterface()') -or
    $menu.Contains('option.technology') -or
    ($overlay + $menu + $canvas) -match 'CreateWindow|SetForegroundWindow|RegisterHotKey|AddEvent\(|WriteMemory|QueueMission|SetOwningHouse|->Owner\s*=(?!=)|CurrentPlayer\s*=(?!=)') {
  throw 'In-game rendering, inspection or native production validation contract failed.'
}
$groundTrial = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\air_ground.cc')
$groundInput = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\air_ground.h')
$airPlan = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\air_plan.cc')
$airRules = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\air_plan.h')
foreach ($term in @('kHpAirGroundCursor','kHpAirGroundMember','kHpAirGroundReceipt',
    'kHpAirObjectCursor','kHpAirObjectClick','kHpAirWeapon','kHpAirProjectile',
    'Player.get()', 'EnemyTarget','player->IsAlliedWith(h)','h->IsNeutral()',
    'Layer::Underground','MovementZone::Subterrannean','type->IsSubterranean',
    'session.group.Has(source)','PlanClick(cell, nullptr)','SubmitPlan(',
    'AA ground order','AA ground fire','AA ground acquired','AA ground result',
    'w.key.Matches','frame - w.start >= 240','w.placed = placed',
    'memory_.RestoreHook','GetAsyncKeyState(VK_CONTROL)','battlefield::PlainMap()',
    'hidden::ForceCell::current','u->Owner != HouseClass::CurrentPlayer.get()',
    'w->Projectile->AA','w->Projectile->AG','w->Damage <= 0','unit.GetWeapon(index)',
    'u->SelectWeapon(cell)','GetFireErrorWithoutRange(cell, index)',
    'group != Action::Attack','source->MouseOverCell(pos, ignore, ignore)',
    'EventClass::OutList.get().Tail != session.tail')) {
  if (!$groundTrial.Contains($term)) { throw "Missing Ctrl AA ground guard: $term" }
}
$backendBuild = ($cmake -split 'add_executable\(test_local_hooks')[0]
if ($overlay -match 'air_ground|ground_fire|GroundFire' -or
    $backendBuild -match 'air_(ground|plan)\.cc' -or
    $menu -match '防空对地|AirGround|GroundFire' -or
    ($groundTrial + $groundInput) -match 'AddEvent\(|SetTarget\(|SetDestination\(|SetOwningHouse|ForceMission|QueueMission|WriteMemory|->Fire\(|->Detonate\(|ReceiveDamage\(|CellClickedAction\(|ObjectClickedAction\(|\.ini\b|(?:strcmp|_stricmp|FindOrAllocate)\(|->(ID|Owner|Target|CurrentMission|Health|Damage|LandTargeting|NavalTargeting|AA|AG|Ammo|IsSelected|Projectile|WeaponType|Warhead)\s*=(?!=)') {
  throw 'Ctrl ground fire must remain a local mouse action with no combat or command writes.'
}
foreach ($term in @('player != HouseClass::CurrentPlayer.get()', 'u->Owner != player',
    'u->IsSelected','u->PlanningToken','PlanningNodeClass::PlanningModeActive',
    'Uncommitted(EventClass::DoList.get(), house)','Uncommitted(out, house)',
    'RoomForPlan(out.Count, out.Head, out.Tail','Mission::Attack',
    'm.IsPlanningEvent = true','EventType::PLANCOMMIT','EventClass::AddEvent(commit)',
    'EventClass::AddEvent(*orders[i])','same_cell && tunnel','shooters <= 127 - count')) {
  if (!($airPlan + $airRules).Contains($term)) { throw "Missing AA waypoint guard: $term" }
}
if (($airPlan + $airRules) -match 'SetTarget\(|SetDestination\(|SetOwningHouse|ForceMission|QueueMission|WriteMemory|->Fire\(|->Detonate\(|ReceiveDamage\(|\.ini\b|HookJump|HookCall|(?:strcmp|_stricmp|FindOrAllocate)\(|->(Owner|Target|CurrentMission|Health|Damage|LandTargeting|AA|AG|Ammo|IsSelected|WeaponType|PlanningToken)\s*=(?!=)' -or
    [regex]::Matches($airPlan, 'EventClass::AddEvent\(').Count -ne 2 -or
    $airPlan -match 'Mission::(?!Attack)|EventType::(?!MEGAMISSION|PLANCOMMIT|PLANCONNECT)') {
  throw 'Only standard own-unit waypoint attack and commit events are allowed.'
}
Write-Output '[OK] Retired Ctrl AA experiment absent from the game overlay and release backend.'
$instantCode = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\instant_build.cc')
$instantPolicy = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\instant_build.h')
foreach ($term in @('SessionClass::IsSingleplayer()', 'p->UniqueID == id',
    'p->IsControlledByHuman()', 'f->Owner != HouseClass::CurrentPlayer.get()',
    'f->Object->Owner == f->Owner', 'f->Owner->Available_Money()', 'cash < balance',
    'kFinished - progress', 'f->IsSuspended', 'kHpInstantBuild', 'kFactoryApplyStep',
    'memory_.RestoreHook', 'AbstractType::Building', 'AbstractType::Unit',
    'AbstractType::Infantry', 'AbstractType::Aircraft')) {
  if (!($instantCode + $instantPolicy).Contains($term)) { throw "Missing solo factory guard: $term" }
}
if (!$menu.Contains('Action::InstantBuild') -or !$overlay.Contains('instant_build.Sync(') -or
    !$overlay.Contains('menu.TakeInstantBuildRequest()') -or
    $instantCode -match 'WriteMemory|AddEvent\(|QueuedObjects|TransactMoney|TakeMoney|SetObject\(|DemandProduction|StartProduction|CompletedProduction|->(Owner|Health|Balance|IsSuspended|IsManual|OnHold)\s*=(?!=)|\.(Rate|Step|Value)\s*=(?!=)') {
  throw 'Solo acceleration must use the original factory debit and delivery paths.'
}
$repairCode = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\auto_repair.cc')
$repairPolicy = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\auto_repair.h')
foreach ($term in @('kReserve = 3000', 'cash > kReserve', 'EventType::REPAIR',
    'player->ArrayIndex, EventType::REPAIR', 'player->UniqueID != original',
    'b->CanBeRepaired()', 'garrison::OccupiedWrench(b, player)', 'b->IsBeingRepaired',
    'EventClass::OutList', 'EventClass::DoList', 'EventClass::AddEvent(event)',
    'item.Submitted(posted)', 'item.covered', 'b->Health >= type->Strength')) {
  if (!($repairCode + $repairPolicy).Contains($term)) { throw "Missing repair guard: $term" }
}
if (!$overlay.Contains('impl_->auto_repair.Update(') -or !$menu.Contains('Action::AutoRepair') -or
    $repairCode -match 'SetRepairState|SetOwningHouse|HookJump|HookCall|WriteMemory|TransactMoney|TakeMoney|\.ini\b|->(Health|IsBeingRepaired|Owner|Repairable|ClickRepairable)\s*=(?!=)') {
  throw 'Auto repair may only submit native local-player wrench events.'
}
Write-Output '[OK] Solo factory steps and native repair dispatch above 3000 credits.'

$hiddenClick = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\hidden_click.cc')
$hiddenRules = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\hidden_click.h')
if ($enumByName['HiddenUnitDisplay'] -ne 38 -or
    ([regex]::Matches($menu, "\{0,\s*L`"[^`"]+`",\s*FnLabel::kHiddenUnitDisplay")).Count -ne 1 -or
    !$hiddenUnitDisplay.Contains('kHpHiddenRelease') -or
    !$hiddenUnitDisplay.Contains('kHpHiddenCloakDeselect, input.deselect, true') -or
    !$hiddenUnitDisplay.Contains('kHpHiddenUndetectedDeselect, input.deselect, true') -or
    !$hiddenUnitDisplay.Contains('kHpHiddenShroudDeselect, input.deselect, true') -or
    !$hiddenUnitDisplay.Contains('kHpHiddenCellAction') -or
    !$hiddenUnitDisplay.Contains('kHpHiddenForceKey') -or
    !$hiddenUnitDisplay.Contains('BindListener(enabled_)') -or
    ($hiddenClick + $hiddenRules) -match 'SetEnabled\(|HookJump\(|HookCall\(' -or
    $overlay.Contains('SyncClicks(')) {
  throw 'Hidden unit display must use one display and interaction transaction on protocol ID 38.'
}
Write-Output '[OK] One panel action owns both drawing and local mouse handling.'
$nativeMove = $hiddenClick.IndexOf('listener->ForwardNativeMove(original == Action::Move, cell && !object')
if ($nativeMove -lt 0 -or $nativeMove -ge $hiddenClick.IndexOf('PickAt(*display, object)') -or
    !$trainerSource.Contains('hidden_unit_display_.SetProxyControl(actual)') -or
    !$hiddenClick.Contains('if (d.DraggingRectangle) return listener->ProxyControl()') -or
    !$hiddenClick.Contains('ReleaseBox([&]') -or
    !$hiddenClick.Contains('KeepSelection(unit, listener->ProxyControl(), listener->epoch()') -or
    !$hiddenClick.Contains('UnitProxyControl::IsSelectedEnemy') -or
    !$hiddenClick.Contains('unit->Deselect()') -or
    !$hiddenRules.Contains('State::Cloaking') -or !$hiddenRules.Contains('State::Cloaked') -or
    !$hiddenClick.Contains('yrpp::Unsorted::TacticalSelectables.get()') -or
    !$hiddenClick.Contains('!targets.Enemy(unit->Owner)') -or
    !$hiddenClick.Contains('!ProxySelectable(unit)') -or
    !$hiddenRules.Contains('~BoxCandidates()') -or
    !$hiddenClick.Contains('yrpp::VisualType::Hidden') -or
    !$hiddenClick.Contains('native && native != unit') -or
    !$hiddenClick.Contains('player->IsAlliedWith(owner)') -or
    !$hiddenClick.Contains('IsHiddenDeployment(') -or
    !$hiddenClick.Contains('listener->ProxyControl()') -or
    !$hiddenClick.Contains('click.result == Result::Select') -or
    !$hiddenClick.Contains('release(display, world, cell, target, SelectionAction(original), extra)') -or
    !$hiddenClick.Contains('ForceCell scope(') -or
    !$hiddenClick.Contains('MouseOverCell(&pos, false, false) == Action::Attack') -or
    !$hiddenClick.Contains('release(display, &center, &pos, nullptr, Action::Attack, extra)') -or
    !$hiddenClick.Contains('source->CellClickedAction(action, pos, alternate, flag)') -or
    !$hiddenRules.Contains('own && selected && attack && requested == actual') -or
    !$hiddenRules.Contains('~ForceCell() { current = prior_; }') -or
    !$overlay.Contains('ReadHiddenPreview(*preview, epoch)') -or
    !$inspection.Contains('unit->UniqueID != pick.unit') -or
    !$inspection.Contains('pick.epoch') -or
    ($hiddenClick + $hiddenRules) -match 'SetKeyboardState|SendInput|keybd_event|SetCursorPos|AddEvent\(|WriteMemory|QueueMission|SetMission|SetTarget\(|SetDestination\(|SetOwningHouse|->Select\(|->(CloakState|Disguise|Target|IsSelected|Owner|Health|CurrentMission)\s*=(?!=)') {
  throw 'Hidden clicks must preserve native selection and only relay verified ground actions.'
}
Write-Output '[OK] Cloaked previews are local and converted clicks use one scoped native cell action.'
Write-Output '[OK] Hidden selection keeps verified Proxy targets through cloak and shroud only.'
$weaponModes = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\weapon_modes.cc')
if (!$trainerSource.Contains('weapons_.ObserveControl(house_control_.session(), house_control_.takeover()') -or
    !$weaponModes.Contains('s.control.session != session') -or
    !$weaponModes.Contains('Live(ObjectClass::CurrentObjects.get())') -or
    !$weaponModes.Contains('unit->Owner->UniqueID != c.identity.owner_id') -or
    !$weaponModes.Contains('info.weapon_temporary = scope == Scope::Unit') -or
    !$weaponModes.Contains('own ? s.Desired(*t, dual) : it->second.requested') -or
    $weaponModes -notmatch 'if \(scope == Scope::Unit\) \{\s*if \(mode\) s\.choices\.insert_or_assign\(uid,[^;]+;\s*else s\.choices\.erase\(uid\);[^{}]*\} else \{\s*s\.preferences\.SetWeapon\(' -or
    ([regex]::Matches($weaponModes, 'preferences\.SetWeapon\(')).Count -ne 1) {
  throw 'Only the original house can save model preferences. AI choices require a selected unit in this match.'
}
Write-Output '[OK] AI weapon settings are per selected unit and separate from original house preferences.'
$intent = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\intent_lines.cc')
$painter = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\intent_painter.cc')
$intentRules = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\intent_lines.h')
$fakeBuildings = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\fake_buildings.cc')
if (!$overlay.Contains('fake_buildings.Update(visible && impl_->hidden_units.enabled()') -or
    !$overlay.Contains('self->fake_buildings.Badges()') -or
    !$inspection.Contains('ini->Exists(id, "FakeOf")') -or
    !$fakeBuildings.Contains('Live(*yrpp::BuildingClass::Array)') -or
    !$fakeBuildings.Contains('Live(*yrpp::BuildingTypeClass::Array)') -or
    !$fakeBuildings.Contains('if (epoch_ != epoch) Clear();') -or
    !$intent.Contains('markers.empty() && badges.empty()') -or
    !$painter.Contains('for (const auto& roof : badges)') -or
    $fakeBuildings -match 'HookJump|HookCall|WriteMemory|AddEvent\(|SetTarget\(|SetDestination\(|SetOwningHouse|->Select\(|->(Disguise|Owner|Type|IsAlive|Health|Location|CloakState)\s*=(?!=)') {
  throw 'Fake-building badges must follow hidden display and only paint local pixels.'
}
if (!$fakeBuildings.Contains('Live(*yrpp::TechnoTypeClass::Array)') -or
    !$fakeBuildings.Contains('Live(*yrpp::AircraftClass::Array)') -or
    !$fakeBuildings.Contains('Live(*yrpp::InfantryClass::Array)') -or
    !$fakeBuildings.Contains('Live(*yrpp::UnitClass::Array)') -or
    !$fakeBuildings.Contains('hidden::IsHiddenDeployment(b)') -or
    !$fakeBuildings.Contains('decoy::Pillbox(') -or
    !$fakeBuildings.Contains('pillboxes.contains(b->Type) && enemies.contains(b->Owner)') -or
    !$fakeBuildings.Contains('disguise::Role::Pillbox') -or
    !$fakeBuildings.Contains('decoy::Trap(') -or !$fakeBuildings.Contains('Layer::Underground') -or
    !$overlay.Contains('impl_->fake_buildings.Alerts()') -or
    !$overlay.Contains('impl_->intents.Forecast()') -or !$overlay.Contains('impl_->intents.Alerts()') -or
    !$intent.Contains('ForecastLandings(') -or !$intent.Contains('event->NextEvent') -or
    !$intent.Contains('!t->Enabled || t->Destroyed || t->OccuredEvents') -or
    !$intent.Contains('at_sea(team)') -or !$intent.Contains('enemies.contains(owner)') -or
    !$intent.Contains('intent::LandingWaypoint(') -or !$intent.Contains('intent::LandingSeconds(') -or
    !$intent.Contains('role.raid.bomb |= ground && effect->IvanBomb') -or
    !$intent.Contains('role.raid.parasite |= ground && effect->Parasite') -or
    $intent -match '->(FireActions|CreateTeam|GetHouse|ResetTimers|DestroyAllInstances)\(|->(Timer|Enabled|OccuredEvents|Destroyed)\s*=(?!=)') {
  throw 'Keep mobile decoys, traps and timed enemy landings on read-only tactical layers.'
}
Write-Output '[OK] FakeOf markers, hazards and timed landings share the existing battlefield layer.'
if (!$intent.Contains('intent::EquippedRaid(object, type, role.raid,') -or
    !$intentRules.Contains('!type.Gunner || type.IsGattling') -or
    !$intentRules.Contains('unit.CurrentWeaponNumber') -or
    !$intentRules.Contains('mode >= type.WeaponCount') -or
    !$intentRules.Contains('unit.GetWeapon(mode)') -or
    !$intentRules.Contains('!valid(weapon)')) {
  throw 'Gunner raid alerts must validate the active weapon for each individual vehicle.'
}
Write-Output '[OK] Gunner raid alerts follow the current per-vehicle weapon.'

$disguises = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\disguise_badges.cc') -Raw -Encoding UTF8
$alertTypes = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\disguise_badges.h') -Raw -Encoding UTF8
if (!$overlay.Contains('disguises.Update(visible && impl_->hidden_units.enabled()') -or
    !$overlay.Contains('impl_->disguises.Items()') -or !$overlay.Contains('self->alerts, self->ballistics.Items())') -or
    !$disguises.Contains('Live(*yrpp::InfantryClass::Array)') -or
    !$disguises.Contains('Live(*yrpp::InfantryTypeClass::Array)') -or
    !$disguises.Contains('enemies.contains(u->Owner)') -or
    !$disguises.Contains('player->IsAlliedWith(h)') -or
    !$disguises.Contains('t->Agent') -or !$disguises.Contains('u->Disguised') -or
    !$disguises.Contains('if (!enabled || !epoch) return Clear()') -or
    !$disguises.Contains('cell->IsShrouded() || cell->IsFogged()') -or
    !$alertTypes.Contains('if (t.agent) return Role::Spy') -or
    !$painter.Contains('PaintAlerts(painter, camera, rgb565, alerts)') -or
    !$intent.Contains('alerts.empty()') -or
    ($disguises + $alertTypes) -match '(\.|->)(ID|UIName|Name|CanDisguise|PermaDisguise|Disguise|DisguisedAsHouse)\b|VisualCharacter|CloakState|HookJump|HookCall|WriteMemory|AddEvent\(|SetOwningHouse|QueueMission|DrawIfVisible\(|->(Disguised|Owner|Health|Type)\s*=(?!=)' -or
    $painter -match 'CreateFont|DrawText|CreateCompatibleDC|CreateDIBSection') {
  throw 'Spy alerts must use real enemy identity, live disguise state and cached local pixels only.'
}
Write-Output '[OK] Enemy Agent and currently disguised infantry share the hidden display toggle and draw pass.'

if (($intent + $intentRules) -match '(?:->|\.)\s*(?:ID|UIName|Name)\b|\bSiegeType\b|\.ini\b|_strnicmp' -or
    !$intent.Contains('yrpp::Category::LRFS') -or
    !$intent.Contains('type.GetWeapon(i, elite)') -or
    !$intent.Contains('types_.contains(form)') -or
    !$intent.Contains('ValidWeapon(item)') -or
    !$intent.Contains('shots_.contains(weapon->Projectile)') -or
    !$intent.Contains('effects_.contains(weapon->Warhead)') -or
    !$intent.Contains('GroundRoles roles(valid)') -or
    !$intent.Contains('intent::SiegeSlotMatches(') -or
    !$intent.Contains('role.slots.Add(i,') -or !$intent.Contains('item->NeverUse') -or
    !$intent.Contains('item->Camera') -or !$intent.Contains('shot->AA') -or
    !$intent.Contains('!item->AreaFire') -or !$intent.Contains('spawn->MissileSpawn') -or
    !$intent.Contains('if (!slots.mask) target = nullptr;') -or
    !$intent.Contains('item.slots.Attacks(') -or !$intentRules.Contains('!Offensive(w)') -or
    $intent -match 'std::max\([^,]*range,\s*item->Range\)' -or
    !$intentRules.Contains('unit.range > kLongRange')) {
  throw 'Siege classification must use current scenario data without name or ID lookups.'
}
$crates = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\crate_display.cc') -Raw -Encoding UTF8
$crateTypes = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\crate_display.h') -Raw -Encoding UTF8
$displayAssist = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\display_assist.h') -Raw -Encoding UTF8
$funds = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\player_funds.cc') -Raw -Encoding UTF8
$funds += Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\player_funds.h') -Raw -Encoding UTF8
if (!$funds.Contains('Available_Money()') -or !$funds.Contains('IsObserver()') -or
    !$funds.Contains('h->PowerOutput') -or !$funds.Contains('h->PowerDrain') -or
    !$funds.Contains('h->PowerBlackoutTimer.InProgress()') -or
    $funds -match 'UpdatePower\(|CreatePowerOutage\(|->(PowerOutput|PowerDrain|PowerBlackoutTimer)\s*=(?!=)' -or
    !$funds.Contains('IsNeutral()') -or !$funds.Contains('IsControlledByHuman()') -or
    $funds -match 'GiveMoney|TakeMoney|TransactMoney|WriteMemory|HookJump|HookCall|AddEvent\(|->(Balance|Credits|Money|Storage)\s*=(?!=)' -or
    $enumByName['PlayerOverview'] -ne 50 -or !$defaultByName['PlayerOverview'] -or
    !$menu.Contains('FnLabel::kPlayerOverview, Action::Toggle') -or
    !$trainerSource.Contains('case FnLabel::kPlayerOverview:') -or
    !$overlay.Contains('impl_->intents.UpdateFunds(visible && overview_enabled,') -or
    !$overlay.Contains('impl_->intents.Update(visible && enabled, state.tech_epoch)') -or
    !$overlay.Contains('visible && state.ckbox_states.at(FnLabel::kBattleWarning).activate') -or
    !$trainerSource.Contains('label = CanonicalFeature(label)') -or
    !$trainerSource.Contains('SetDisplayAssist(local_shroud_, hidden_unit_display_, enabled, game_active)') -or
    !$displayAssist.Contains('shroud.SetEnabled(enabled, game_active)') -or
    !$displayAssist.Contains('hidden.SetEnabled(enabled)') -or
    !$displayAssist.Contains('shroud.SetEnabled(previous, game_active)') -or
    $defaultByName.ContainsKey('LocalClearShroud') -or $menu.Contains('FnLabel::kLocalClearShroud') -or
    $menu.Contains('Action::Red') -or !$overlay.Contains('fields.red = display;')) {
  throw 'Read-only funds and power require a separate player overview switch.'
}
Write-Output '[OK] Independent player overview, display aids, warnings and intent lines.'
$localRadar = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\local_radar.cc') -Raw -Encoding UTF8
if (!$trainerSource.Contains('local_radar_.Update(inspection_.epoch(), state_.house_control.current_house_id,') -or
    !$localRadar.Contains('player->UniqueID == current_house') -or
    !$localRadar.Contains('radar->IsAvailableNow') -or !$localRadar.Contains('kRecalculateRadar') -or
    !$localRadar.Contains('if (pending) player->RecheckRadar = true;') -or
    $localRadar -match 'FreeRadar|SpySatActive|RadarBlackoutTimer|PowerDrain|PowerOutput|RadarVisibleTo|HookJump|HookCall|WriteMemory|AddEvent\(') {
  throw 'Display assist must use the local radar interface and leave scenario, power and visibility rules intact.'
}
Write-Output '[OK] Display assist uses native local radar activation and restoration.'
$radarMap = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\radar_map.cc') -Raw -Encoding UTF8
if (!$localRadar.Contains('UpdateMap(epoch, current_house, enabled)') -or
    !$shroud.Contains('kHpRadarShroudQuery, RadarShroudQuery, Method::Call') -or
    !$shroud.Contains('kHpRadarFogQuery, RadarFogQuery, Method::Call') -or
    !$shroud.Contains('kHpRadarEvents, DrawRadarEvents, Method::Call') -or
    !$shroud.Contains('LocalRadar::DrawMarkers()') -or
    !$radarMap.Contains('map_.Hide(refresh)') -or !$radarMap.Contains('view.Project(') -or
    !$radarMap.Contains('Drawing::RGB_To_Int(u->Owner->Color)') -or
    !$radarMap.Contains('surface->SetPixel(') -or !$radarMap.Contains('minimap::Present(*u)') -or
    $radarMap -match '->(Reveal|Unshroud|RadarTracking|SetOwner|SetMission|SetTarget)|FreeRadar|SpySatActive|RadarVisibleTo|WriteMemory|AddEvent\(|->(Health|Owner|CloakState|IsRadarTracked|RadarInvisible)\s*=(?!=)') {
  throw 'Minimap assistance must stay in the local draw path and restore cached terrain on disable.'
}
Write-Output '[OK] Radar minimap, fog and local markers preserve native tracking and exploration.'
if ($enumByName['CrateDisplay'] -ne 47 -or $defaultByName.ContainsKey('CrateDisplay') -or
    $menu.Contains('FnLabel::kCrateDisplay') -or
    !$overlay.Contains('impl_->crates.Update(visible && display, state.tech_epoch, display)') -or !$overlay.Contains('impl_->crates.Items()') -or
    !$crates.Contains('map->Crates') -or !$crates.Contains('cell->OverlayData') -or
    !$crates.Contains('type->Crate') -or !$crates.Contains('SessionClass::IsCampaign()') -or
    !$crates.Contains('Kind::Random') -or !$crateTypes.Contains('cursor_ + 4096') -or
    ($crates + $crateTypes) -match 'HookJump|HookCall|WriteMemory|AddEvent\(|CollectCrate\(|CreateCrate\(|RandomRanged\(|RandomDouble\(|->(OverlayData|OverlayTypeIndex|CrateTimer|Location|Owner|Health)\s*=(?!=)') {
  throw 'Crate labels must use the read-only live overlay, preserve random outcomes and default on.'
}
Write-Output '[OK] Fixed crate rewards and unresolved draws follow the shared default-on display.'
if ($enumByName['EnemyIntentLines'] -ne 43 -or
    !$defaultByName.ContainsKey('EnemyIntentLines') -or !$defaultByName['EnemyIntentLines'] -or
    !$defaultByName['HiddenUnitDisplay'] -or !$overlay.Contains('self->intents.Draw(') -or
    !$intent.Contains('player->IsAlliedWith(house)') -or
    !$intent.Contains('yrpp::DSurface::ViewBounds') -or
    !$intent.Contains('unit->Target') -or !$intent.Contains('->Destination') -or
    ($intent + $painter) -match 'HookJump|HookCall|AddEvent\(|WriteMemory|QueueMission|SetDestination\(|SetTarget\(|SetOwningHouse|PsychicDetectionRadius|->(Owner|Target|Destination|CurrentMission|Health)\s*=(?!=)') {
  throw 'Enemy intents must stay a separate, read-only display with stable defaults.'
}
$bindings = [regex]::Matches($menu, "(?m)^\s*\{'([A-Z])', L") |
  ForEach-Object { $_.Groups[1].Value }
if (($bindings -join '') -cne 'PUFCSRBALGHTD' -or
    $menu -notmatch "\{'D', [^\r\n]+FnLabel::kBuildingSweep, Action::Toggle" -or
    $menu -notmatch "\{'A', [^\r\n]+Action::Recall" -or !$menu.Contains('trainer.OnRecallEnemyAircraftEvent()') -or
    !$menu.Contains("if (key == 'K') return MenuInput{Tab, 1}") -or
    !$menu.Contains("if (key == 'I') return MenuInput{Tab, 2}") -or
    !$menu.Contains("if (key == 'Q') return MenuInput{Tab, 3}")) {
  throw 'Expected thirteen action keys and three direct tabs.'
}
$coast = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\coast_deployment.cc')
$planner = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\coast_plan.cc')
$move = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\native_move.h')
$retreat = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\auto_retreat.cc')
$routing = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\retreat_plan.cc')
$spin = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\tank_spin.cc')
if ($enumByName['AutoRetreat'] -ne 44 -or !$defaultByName['AutoRetreat'] -or
    !$retreat.Contains('player->UniqueID != original_house') -or
    !$retreat.Contains('u->Owner != player') -or !$retreat.Contains('Pending(u)') -or
    !$retreat.Contains('rules->ConditionRed') -or !$retreat.Contains('rules->ConditionYellow') -or
    !$retreat.Contains('IsClearToMove(') -or !$retreat.Contains('IsInSameZoneAsCoords(') -or
    !$retreat.Contains('movement::PostMove(') -or !$move.Contains('unit->Owner != player') -or
    !$move.Contains('player != yrpp::HouseClass::CurrentPlayer.get()') -or
    ($retreat + $routing + $move) -match 'HookJump|HookCall|SetDestination\(|QueueMission|SetTarget\(|WriteMemory|SetOwningHouse|->(Owner|Location|Destination|Target|CurrentMission|Health)\s*=(?!=)' -or
    ($routing + $retreat) -match 'AddEvent\(' -or $routing -match 'yrpp::|EventClass') {
  throw 'Automatic retreat must use live own units and the shared native Move path.'
}
$rotationStart = $retreat.IndexOf('void Rotate(')
$rotationEnd = $retreat.IndexOf('void AutoRetreat::Reset()')
if ($rotationStart -lt 0 -or $rotationEnd -le $rotationStart -or
    !$retreat.Contains('retreat::ChooseRotation(') -or
    !$retreat.Contains('retreat::CanShortMove(*u, plans)') -or
    !$retreat.Contains('enemy->Target') -or !$retreat.Contains('GetTotalDamage(') -or
    !$retreat.Contains('GatherPending(') -or !$retreat.Contains('!low && trip.Ready()') -or
    !$retreat.Contains('limits.AtRetreatLine(') -or !$retreat.Contains('trip.Accepted()') -or
    $retreat.Substring($rotationStart, $rotationEnd - $rotationStart) -match '->(Deselect|Select|ObjectClickedAction)\(|->Group\s*=|->ID\b') {
  throw 'Rotation must protect player orders, leave selection and groups intact and yield to low-health retreat.'
}
Write-Output '[OK] Rotation shares automatic retreat and preserves group and selection.'
if ($enumByName['BuildingSweep'] -ne 48 -or $defaultByName['BuildingSweep'] -or
    $enumByName['BattleWarning'] -ne 49 -or !$defaultByName['BattleWarning'] -or
    !$trainerSource.Contains('if (assist) auto_retreat_.Update(epoch, owner, warnings_.Items(), fire_, auto_clear_)') -or
    !$retreat.Contains('watch.PlayerControl(') -or !$retreat.Contains('rejoin_.Issued(') -or
    !$retreat.Contains('retreat::KeepRange(') -or !$retreat.Contains('retreat::Escape(')) {
  throw 'Combat assist, warning display and opt-in building sweep must retain independent controls.'
}
$watchSource = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\battle_warning.cc')
if ($watchSource -match 'HookJump|HookCall|PostMove\(|QueueMission|SetTarget\(|WriteMemory|AddEvent\(') {
  throw 'The warning monitor must not issue commands.'
}
if (!$watchSource.Contains('Parachuting(*u, ground_unit') -or
    !$watchSource.Contains('ParadropFlight(kind == AbstractType::Aircraft, mission)') -or
    $watchSource.Contains('Category::AirLift')) {
  throw 'A transport or grounded unit alone cannot establish a paradrop.'
}
Write-Output '[OK] Combat assist uses independent warning display and explicit sweep activation.'
$activity = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\unit_activity.h')
if (!$activity.Contains('token->PlanningNodes.Count == 0') -or
    !$activity.Contains('std::ranges::contains(plans, token)') -or
    !$activity.Contains('token->OwnerUnit == &u') -or
    !$retreat.Contains('!activity::Idle(*u)')) {
  throw 'An allocated planning token is not evidence of pending waypoints.'
}
$turns = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\spin_plan.cc')
if ($enumByName['TankSpin'] -ne 45 -or $defaultByName['TankSpin'] -or
    !$spin.Contains('!unit->IsSelected') -or !$spin.Contains('unit->Owner != player') -or
    !$spin.Contains('epoch != epoch_') -or !$spin.Contains('group_.TakeOver(') -or
    !$spin.Contains('movement::PostMove(u, player, to)') -or
    !$spin.Contains('yrpp::EventType::IDLE') -or !$spin.Contains('Ours(*u, expected)') -or
    !$spin.Contains('u.Destination == goal') -or !$spin.Contains('heading.Current().Raw') -or
    !$turns.Contains('board.Stop(id, *m.goal)') -or !$turns.Contains('Nearby(p, *m.anchor)') -or
    $hookPoints -match 'kHpSpin(Body|Shadow)' -or
    ($spin + $turns) -match 'HookJump|HookCall|MemoryAPI|DrawVXL|DrawSpin|SetDestination\(|SetTarget\(|SetDesired\(|SetCurrent\(|Do_Turn\(|SetFacing\(|QueueMission|WriteMemory|SendInput\(|keybd_event|->(Owner|Location|Destination|Target|CurrentMission|Health|PrimaryFacing)\s*=(?!=)' -or
    $turns -match 'yrpp::|EventClass') {
  throw 'Tank spin must use native Move and matching Stop commands on the captured own group.'
}
Write-Output '[OK] Native turn/stop loop, manual takeover, no spin drawing hooks.'
if (!$coast.Contains('unit->Owner != player') -or
    !$coast.Contains('current.ids != selection_') -or
    !$coast.Contains('Live(*InfantryClass::Array)') -or
    !$coast.Contains('Live(*yrpp::InfantryTypeClass::Array)') -or
    !$coast.Contains('unit->Type->Crushable') -or
    !$planner.Contains('board.FrontRank(') -or
    $coast -match '->(Crushable|Uncrushable|DeployedCrushable)\s*=(?!=)' -or
    !$coast.Contains('IsClearToMove(') -or
    !$coast.Contains('IsInSameZoneAsCoords(') -or
    !$coast.Contains('movement::PostMove(') -or
    !$move.Contains('yrpp::Mission::Move') -or
    !$move.Contains('yrpp::EventClass::AddEvent(event)') -or
    !$coast.Contains('if (pending_)') -or !$overlay.Contains('deployment.Release(') -or
    ($coast + $planner) -match 'HookJump|HookCall|SetDestination\(|QueueMission|SetTarget\(|WriteMemory|SetOwningHouse|->(Owner|Location|Destination|Target|CurrentMission|Health)\s*=(?!=)' -or
    $planner -match 'yrpp::|EventClass|\.ini\b') {
  throw 'Coast deployment must be local selection planning and native move events only.'
}
$square = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\square_plan.cc')
if (!$menu.Contains('Formation::Square') -or !$overlay.Contains('menu.TakeFormationRequest()') -or
    !$coast.Contains('square::Arrange(board, current.locations, *cursor)') -or
    !$coast.Contains('batch_.Drain(') -or !$coast.Contains('PostMove(selected, order)') -or
    !$square.Contains('board.CanPark(') -or
    $square -match 'yrpp::|EventClass|HookJump|HookCall|WriteMemory|\.ini\b') {
  throw 'Square preview and deployment require the live selection and native movement.'
}
$clear = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\auto_clear.cc')
$combatOrders = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\combat_orders.h')
$fireControl = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\fire_control.cc')
$clearingPlan = Get-Content -Raw -Encoding UTF8 -LiteralPath (
  Join-Path $repoRoot 'src\backend\features\clearing_plan.cc')
if ($enumByName['AutoClear'] -ne 46 -or $defaultByName['AutoClear'] -or
    !$clear.Contains('ObjectClass::CurrentObjects.get()') -or
    !$clear.Contains('using activity::Idle;') -or
    !$clear.Contains('u->Owner == p') -or !$clear.Contains('owner->IsNeutral()') -or
    !$clear.Contains('scene.Read<yrpp::TerrainClass, yrpp::TerrainTypeClass>') -or
    !$clear.Contains('scene.Read<yrpp::BuildingClass, yrpp::BuildingTypeClass>') -or
    !$clear.Contains('scene.Read<yrpp::UnitClass, yrpp::UnitTypeClass>') -or
    !$clear.Contains('Neutral(u.Owner, player)') -or !$clear.Contains('u.Passengers.NumPassengers') -or
    !$clear.Contains('u.Passengers.FirstPassenger') -or !$clear.Contains('t.Explodes') -or
    !$clear.Contains('t.DeathWeapon != rules->DeathWeapon') -or !$clear.Contains('clearing::UnsafeEffect(') -or
    !$clear.Contains('e.SafeNow(p)') -or !$clear.Contains('scene.allowed.contains(job.target)') -or
    !$clear.Contains('clearing::WallOwner(c.WallOwnerIndex, player') -or
    !$clear.Contains('scene.Wall(*cell, clearing::WallOverlay(job.target), p)') -or
    !$clear.Contains('clearing::BreaksWall(') -or !$clear.Contains('!t.ChainReaction') -or
    !$clear.Contains('cell != (target->cell != nullptr)') -or
    !$clear.Contains('scene.ReadWalls(walls_, p)') -or
    $clear -match 'SetWallOwner|->(OverlayData|OverlayTypeIndex|WallOwnerIndex)\s*=(?!=)' -or
    ($clear + $clearingPlan) -match 'spawnmap\.ini|FindOrAllocate|(?-i:(?:\.|->)ID\b)' -or
    !$clear.Contains('t.CanBeOccupied') -or !$clear.Contains('b.Type->CanBeOccupied') -or
    !$clearingPlan.Contains('t.garrisonable') -or
    !$clear.Contains('b.Occupants.Count') -or !$clear.Contains('t.Capturable') -or
    !$clear.Contains('t.BridgeRepairHut') -or !$clear.Contains('c->AttachedTag') -or
    !$clear.Contains('o.AttachedTag') -or !$clear.Contains('group_.TakeOver(') -or
    !$clear.Contains('orders::Post(p->ArrayIndex, source, &to)') -or
    !$fireControl.Contains('orders::Post(p->ArrayIndex, shooter, &goal)') -or
    !$combatOrders.Contains('Mission::Attack, *target,') -or !$combatOrders.Contains('EventType::IDLE') -or
    !$combatOrders.Contains('issued.Record(slot, q.Timings[slot], source.m_ID, target ? target->m_ID : 0)') -or
    !$retreat.Contains('orders::issued.Issued(slot, stamp, id, target)') -or
    ($fireControl + $clear) -match 'AddEvent\(' -or
    !$clear.Contains('GetFireErrorWithoutRange') -or
    !$combatOrders.Contains('EventClass::AddEvent(event)') -or
    ($clear + $clearingPlan + $combatOrders + $fireControl) -match 'HookJump|HookCall|QueueMission|SetTarget\(|SetDestination\(|ReceiveDamage\(|WriteMemory|SetOwningHouse|->(Owner|Location|Target|CurrentMission|Health|Destination)\s*=(?!=)' -or
    $clearingPlan -match 'yrpp::|EventClass') {
  throw 'Clearing requires a captured own group, object guards and native orders only.'
}
Write-Output '[OK] Continuous clearing, independent takeover, guarded civilian objects and wall cells.'
Write-Output '[OK] Thirteen action hotkeys, three tab hotkeys, 20 click-only actions, native square and coast movement.'


$overlayModel = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\overlay_model.h') -Raw -Encoding UTF8
$oreDisplay = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $repoRoot 'src\backend\features\ore_display.cc')
$orePlan = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $repoRoot 'src\backend\features\ore_plan.h')
if (!$defaultByName['RepairGarrisonedBuildings'] -or
    !$menu.Contains('trainer.OnClearManualTech(epoch_)') -or
    !$technologyUnlock.Contains('selected_ids_.insert(catalog_ids_.begin(), catalog_ids_.end())') -or
    !$technologyUnlock.Contains('catalog_ids_.clear()') -or
    !$trainerSource.Contains('technology_unlock_.ClearManualUnlocks()') -or
    !$trainerSource.Contains('state_.catalog_unlocks.clear()')) {
  throw 'Repair should start enabled and clearing manual grants should drain both sources.'
}
if (!$overlayModel.Contains('bool auto_repair = true;') -or !$overlayModel.Contains('kHomeOptions = 33;')) {
  throw 'Missing enabled automatic repair or home rows.'
}
if (!$overlayModel.Contains('bool ore_value = true;') -or !$menu.Contains('Action::OreValue') -or
    !$overlay.Contains('ore_hover.Update(visible && impl_->menu.Fields().ore_value') -or
    !$oreDisplay.Contains('battlefield::Pick(mx, my)') -or !$oreDisplay.Contains('IsFogged()') -or
    !$oreDisplay.Contains('GetContainedTiberiumValue()') -or !$oreDisplay.Contains('IncomeMult') -or
    !$oreDisplay.Contains('NumOrePurifiers') -or !$oreDisplay.Contains('PurifierBonus') -or
    ($oreDisplay + $orePlan) -match 'TransactMoney|GiveTiberium|ReduceTiberium|IncreaseTiberium|WriteMemory|AddEvent\(|\.ini\b|HookJump|HookCall|->(OverlayData|Money|NumOrePurifiers)\s*=(?!=)' -or
    $orePlan -match 'yrpp::|EventClass') {
  throw 'Ore estimates must be local, hover-only and use live resource and house values.'
}
Write-Output '[OK] Both manual technology sources, repair default, read-only hover ore and live bonus.'
if (!$overlayModel.Contains('bool red = true;')) { throw 'Red health markers should start enabled' }
$ballistic = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $repoRoot 'src\backend\features\ballistic_display.cc')
$physics = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $repoRoot 'src\backend\features\ballistics.h')
if ($menu.Contains('Action::Ballistics') -or $overlayModel.Contains('bool ballistics = true;') -or
    !$overlay.Contains('impl_->ballistics.Update(visible && display, state.tech_epoch, display, aim)') -or
    !$overlay.Contains('GetAsyncKeyState(VK_CONTROL)') -or
    !$ballistic.Contains('Live(*BulletClass::Array)') -or !$ballistic.Contains('b->Velocity') -or
    !$ballistic.Contains('b.Arcing') -or !$ballistic.Contains('u->SelectWeapon(dest)') -or
    !$ballistic.Contains('u->GetFLH(') -or !$ballistic.Contains('u->GetWeaponRange(') -or
    !$ballistic.Contains('GetCellFloorHeight(') -or !$ballistic.Contains('IsFogged()') -or
    !$ballistic.Contains('Symbol::Enemy') -or !$ballistic.Contains('player->IsAlliedWith(owner)') -or
    !$ballistic.Contains('Recommend(guns') -or !$physics.Contains('v.z -= gravity') -or
    ($ballistic + $physics) -match 'HookJump|HookCall|WriteMemory|AddEvent\(|QueueMission|SetTarget\(|SetDestination\(|SetOwningHouse|RandomRanged|RandomDouble|->Fire\(|->Detonate\(|FindOrAllocate|\.ini\b|(?-i:(?:\.|->)(ID|UIName)\b)|->(Location|Owner|Health|Target|Velocity|Arcing|Gravity)\s*=(?!=)') {
  throw 'Ballistic previews and in-flight marks must be local, dynamic and read-only.'
}
Write-Output '[OK] Ctrl ballistic preview, local group recommendation and live projectile tracking.'
$field = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\field_assist.cc') -Raw -Encoding UTF8
$pattern = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\pattern_plan.cc') -Raw -Encoding UTF8
if (!$field.Contains('source->Owner != player') -or
    !$field.Contains('source->ObjectClickedAction(Action::Enter') -or
    !$field.Contains('u->Passengers.GetTotalSize()') -or
    !$field.Contains('unit.CellClickedAction(Action::Harvest') -or
    !$field.Contains('activity::MinerAvailable(*u, plans)') -or
    !$field.Contains('u->Tiberium.GetTotalAmount()') -or
    !$field.Contains('unit.MouseOverCell(&dest, false, false) == Action::Harvest') -or
    !$field.Contains('unit.IsInSameZoneAsCoords') -or
    !$field.Contains('survey.Step(frame,') -or
    !$field.Contains('state.TakeOver()') -or
    !$field.Contains('ore_.Reset()') -or
    !$field.Contains('support::LowHealth(') -or
    !$field.Contains('b->Owner != f->Owner') -or
    !$field.Contains('b->Factory == f') -or
    !$intent.Contains('index.Find(cells.Items, total, ref)') -or
    !$coast.Contains('pattern::Heart(') -or !$coast.Contains('pattern::Text(') -or
    ($field + $pattern) -match 'SetDestination\(|SetTarget\(|WriteMemory|AddPassenger\(|EnterAsPassenger\(|SetOwningHouse|ForceMission|QueueMission|HookJump|HookCall|->(Owner|CurrentMission|Health|Production|Destination|Target|IsSelected)\s*=(?!=)' -or
    $pattern -match 'yrpp::|EventClass|SendInput') {
  throw 'Local field tools require validated player actions, read-only factory sampling and offline pattern generation.'
}
$transport = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\transport_plan.cc') -Raw -Encoding UTF8
$supportPlan = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\support_plan.h') -Raw -Encoding UTF8
if (!$field.Contains('current_objects.contains(entry)') -or
    !$field.Contains('entry = entry->NextObject') -or
    !$field.Contains('seat.aboard.push_back(kind(type))') -or
    !$field.Contains('p.size, distance, p.kind') -or
    !$field.Contains('source->MouseOverObject(target, true) != Action::Enter') -or
    !$supportPlan.Contains('if (!garrison)') -or !$supportPlan.Contains('return PlanTransport(') -or
    !$transport.Contains('std::ranges::count(seat.aboard, c.kind)') -or
    !$transport.Contains('seat.space -= size') -or
    $transport -match 'yrpp::|EventClass|MouseOverObject|ObjectClickedAction|HookCall|HookJump|WriteMemory|\.ini\b' -or
    $field -match '->(NextObject|Transporter|Passengers\.(FirstPassenger|NumPassengers))\s*=(?!=)|RemoveFirstPassenger\(') {
  throw 'Balanced transport must use checked, read-only cargo and native-compatible orders.'
}
Write-Output '[OK] Proportional transport uses current passenger kinds and preloaded cargo.'
$loading = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\transport_wait.h') -Raw -Encoding UTF8
if (!$field.Contains('RetryBoarding(owner, frame, visible)') -or
    !$field.Contains('history.riders.contains(id)') -or !$field.Contains('history.carriers.contains(id)') -or
    !$field.Contains('boarding_.TakeOver(orders)') -or !$field.Contains('Loading::Reserve(') -or
    !$field.Contains('target->InAir') -or !$field.Contains('PendingOrders(EventClass::DoList.get()') -or
    !$loading.Contains('Type::IDLE') -or !$loading.Contains('after_stop') -or
    ($loading + $field) -match 'StopMoving\(|PostMove\(|EventClass::AddEvent\(|SetDestination\(|ForceMission\(|QueueMission\(|EnterAsPassenger\(') {
  throw 'Load retries may only recheck captured riders and transports, respect new orders and request native entry.'
}
Write-Output '[OK] Moving transport uses bounded native entry retries without stop or movement orders.'
if (!$supportPlan.Contains('engineer && !vehicle_thief') -or
    !$supportPlan.Contains('return a == Action::Capture;') -or
    !$field.Contains('support::Role(t->Occupier, t->Engineer, t->VehicleThief)') -or
    !$field.Contains('owner->IsNeutral()') -or
    !$field.Contains('seats.push_back({1, true})') -or
    !$field.Contains('p.driver != t.vehicle') -or
    !$field.Contains('support::DriveCursor(p.unit->MouseOverObject(t.unit, true))') -or
    !$field.Contains('!driver_target(target)') -or
    !$field.Contains('!support::DriveCursor(action)') -or
    !$field.Contains('!CanApproach(*source, *mover, approaches[item.seat])')) {
  throw 'Driving requires a selected engineer, reachable vehicle, one seat and native Capture.'
}
Write-Output '[OK] Engineer driving uses one native capture per reachable vacant vehicle.'
if (!$supportPlan.Contains('a == Action::Capture') -or
    !$field.Contains('support::GarrisonEdges(') -or
    !$field.Contains('c->GetBuilding() == &b') -or
    !$field.Contains('unit.IsInSameZoneAsCoords(c->GetCoordsWithBridge())') -or
    !$field.Contains('CanApproach(*p.unit, *mover, approaches[j])') -or
    !$field.Contains('support::GarrisonCursor(p.unit->MouseOverObject(t.unit, true))') -or
    !$field.Contains('support::GarrisonCursor(action)') -or
    !$field.Contains('source->ObjectClickedAction(action, target, true)') -or
    $field -match 'civil\s*&&\s*distance\s*>|12 格内没有能进入|->Occupants.Count\s*=(?!=)') {
  throw 'Garrison requires reachable building edges and the rechecked native occupation action.'
}
Write-Output '[OK] Garrison checks reachable edges and the infantry Capture action without a radius cutoff.'
$garrisonWait = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\garrison_wait.h') -Raw -Encoding UTF8
if (!$field.Contains('Garrison(owner, frame, visible, false)') -or
    !$field.Contains('unit.IsFallingDown || unit.HasParachute || unit.InAir') -or
    !$field.Contains('Airborne(*source)') -or !$field.Contains('ticket.Observe(frame, moving)') -or
    !$field.Contains('state.Prune(frame, orders)') -or !$field.Contains('Occupation::Reserve(') -or
    !$garrisonWait.Contains('TransportWait::after_stop') -or !$garrisonWait.Contains('TransportWait::max_wait') -or
    ($field + $garrisonWait) -match '->(IsFallingDown|HasParachute|IsImmobilized|InAir)\s*=(?!=)|StopMoving\(') {
  throw 'Garrison must wait for landing, honor manual orders and keep native movement intact.'
}
Write-Output '[OK] Moving and parachuting infantry use bounded garrison retries and in-flight reservations.'

if (!$retreat.Contains('CombatFrame sample(player);') -or
    !$retreat.Contains('const auto& pressure = sample.Pressure(false);') -or
    !$retreat.Contains('if (!pressure_)') -or !$retreat.Contains('if (cache) pressure_->UseCache();') -or
    !$retreat.Contains('SamplePressure(enemies, Arms(), *pressure_);') -or
    !$routing.Contains('slot.key != key') -or !$routing.Contains('cache_.clear();')) {
  throw 'Share a single on-demand danger map per tick, validating full cell keys.'
}
if (!$retreat.Contains('u->Deselect()') -or !$retreat.Contains('u->Group = -1') -or
    $retreat.IndexOf('if (!accepted) continue;') -lt 0 -or
    $retreat.IndexOf('u->Group = -1') -lt $retreat.IndexOf('if (!accepted) continue;') -or
    !$routing.Contains('pressure.At(s.at)')) {
  throw 'Retreat must check service safety and keep selection on rejected orders.'
}
Write-Output '[OK] Original-player boarding, protected manual harvest, repair routing, field indicators and pattern previews.'

$art = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\production_art.cc') -Raw -Encoding UTF8
$pcx = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\production_icon.cc') -Raw -Encoding UTF8
if (!$overlay.Contains('command->OpensPanel()') -or !$field.Contains('icons_.For(*product->second)') -or
    !$painter.Contains('bar.icon->pixels') -or !$art.Contains('CameoPCX') -or
    !$art.Contains('by_type_.try_emplace') -or !$art.Contains('FileAccessMode::Read') -or
    ($art + $pcx) -match 'HookJump|HookCall|WriteMemory|WriteBytes|AddEvent\(|QueueMission|SetOwningHouse' -or
    $painter -match 'CCFileClass|LoadINIFile|Decode\(' -or $pcx -match 'yrpp::') {
  throw 'Production icons require cached read-only art lookup, independent decoding and no file reads in paint.'
}
Write-Output '[OK] Production icons follow the verified product and are cached outside the paint pass.'

$sale = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\building_sale.cc') -Raw -Encoding UTF8
$salePlan = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\sale_plan.h') -Raw -Encoding UTF8
$formationKeys = Get-Content -LiteralPath (Join-Path $repoRoot 'src\backend\features\coast_deployment.h') -Raw -Encoding UTF8
if (!$formationKeys.Contains("mode_ == Formation::Coast && key == 'B'") -or
    !$menu.Contains('L"Beach"') -or !$overlay.Contains('menu.TakeSaleRequest()') -or
    !$overlay.Contains('sale.Release(') -or !$sale.Contains('!Cooperative(player)') -or
    !$sale.Contains('h->IsHumanPlayer') -or !$sale.Contains('h->LostConnection') -or
    !$sale.Contains('Allied(player, h)') -or !$sale.Contains('b->AttachedTag') -or
    !$sale.Contains('cell->AttachedTag') -or !$sale.Contains('b->Type->Unsellable') -or
    !$sale.Contains('!b->AI_Sellable') -or !$sale.Contains('click_.Confirm(current)') -or
    !$sale.Contains('EventType::SELL,') -or !$sale.Contains('Mission::Selling') -or
    !$overlay.Contains('sale.Poll(epoch, state.house_control.original_house_id)') -or
    !$overlay.Contains('sale.TakeReport()') -or !$overlay.Contains('sale.Reset()') -or
    !$sale.Contains('AI sale stage=local_queue') -or !$sale.Contains('watch.Observe(') -or
    !$salePlan.Contains('Result::QueueTimeout') -or !$salePlan.Contains('Result::Interrupted') -or
    ([regex]::Matches($sale, 'EventClass::AddEvent\(')).Count -ne 1 -or
    $salePlan -match 'yrpp::|EventClass' -or
    ($sale + $salePlan) -match 'HookJump|HookCall|WriteMemory|SetOwningHouse|->Sell\(|SellBack\(|QueueMission|ForceMission|SELLCELL|Fire_Sale|CurrentPlayer\s*=(?!=)|->(IsHumanPlayer|AI_Sellable|Owner|CurrentMission|Health|Production|Money|Credits)\s*=(?!=)') {
  throw 'Beach requires Alt+B. Sale must be an explicit, single-target AI order without local simulation edits.'
}
Write-Output '[OK] Beach shortcut and one-shot cooperative AI sale with protected targets and native feedback.'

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
if ($productVersions[0] -ne '7.40.38') {
  throw "Unexpected product version: $($productVersions[0]); expected 7.40.38"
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
Write-Output '[OK] Placement checks are independent of shroud display. Local move clicks preserve the native type.'
Write-Output '[OK] Enemy intent lines use a separate read-only overlay. Intent lines and hidden unit drawing default on.'
Write-Output '[OK] Siege filtering uses verified live definitions, without a roster or map path.'
Write-Output '[OK] Unit selection uses UI-only hooks without mutating runtime types.'
Write-Output '[OK] Narrative input unlock covers trigger, team-script and follow camera paths.'
Write-Output '[OK] Hidden infantry uses a filtered post-Ground native SHP pass.'
Write-Output '[OK] Disguise drawing corrects only Ares-selected disguise art after its continuation.'
Write-Output '[OK] House control switches only the validated local CurrentPlayer pointer.'
Write-Output '[OK] Garrison repair changes only local repair-mode eligibility.'
Write-Output '[OK] Unit proxy changes only verified selection/action and event-sender paths.'
Write-Output '[OK] Aircraft recall queues only owner-authored native IDLE/DEPLOY events.'
Write-Output '[OK] Inspection reads are separate from explicit, session-scoped technology actions.'
Write-Output (
  '[OK] CMake, backend, Cargo, Tauri and Python bootstrap use product ' +
  "version $($productVersions[0])."
)
