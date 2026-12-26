#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace yrtr {
namespace backend {
namespace hook {
struct HookPoint {
  uint32_t address;
  uint32_t size;
  const uint8_t* expected = nullptr;

  constexpr std::span<const uint8_t> ExpectedBytes() const {
    return expected == nullptr ? std::span<const uint8_t>()
                               : std::span<const uint8_t>(expected, size);
  }
};

constexpr uint32_t GetJumpBack(HookPoint hp) {
  return hp.address + hp.size;
}

static constexpr uint32_t kImageBase = 0x00400000;
static constexpr uint32_t kTacticalRenderBounds = 0x00886FA0;

static constexpr HookPoint kHpUpdate = {0x005D4D50, 5};
static constexpr HookPoint kHpExitGame = {0x007E14AC, 4};

inline constexpr std::array<uint8_t, 5> kBytesGameOverlay = {
    0xE8, 0x3E, 0x04, 0x0E, 0x00};
static constexpr HookPoint kHpGameOverlay = {
    0x004F455D, kBytesGameOverlay.size(), kBytesGameOverlay.data()};

inline constexpr std::array<uint8_t, 5> kBytesHiddenRelease = {
    0xE8, 0x20, 0x87, 0xE1, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesHiddenForceKey = {
    0xE8, 0x53, 0xEF, 0xE4, 0xFF};
inline constexpr std::array<uint8_t, 6> kBytesHiddenCellAction = {
    0xFF, 0x95, 0x40, 0x01, 0x00, 0x00};
inline constexpr std::array<uint8_t, 6> kBytesHiddenCloakDeselect = {
    0xFF, 0x92, 0x50, 0x01, 0x00, 0x00};
inline constexpr std::array<uint8_t, 6> kBytesHiddenShroudDeselect = {
    0xFF, 0x90, 0x50, 0x01, 0x00, 0x00};
static constexpr HookPoint kHpHiddenRelease = {
    0x0069328B, kBytesHiddenRelease.size(), kBytesHiddenRelease.data()};
static constexpr HookPoint kHpHiddenForceKey = {
    0x00700668, kBytesHiddenForceKey.size(), kBytesHiddenForceKey.data()};
static constexpr HookPoint kHpHiddenCellAction = {
    0x004AE927, kBytesHiddenCellAction.size(), kBytesHiddenCellAction.data()};
static constexpr HookPoint kHpHiddenCloakDeselect = {
    0x00703836, kBytesHiddenCloakDeselect.size(), kBytesHiddenCloakDeselect.data()};
static constexpr HookPoint kHpHiddenUndetectedDeselect = {
    0x006F4F34, kBytesHiddenCloakDeselect.size(), kBytesHiddenCloakDeselect.data()};
static constexpr HookPoint kHpHiddenShroudDeselect = {
    0x004D8DF5, kBytesHiddenShroudDeselect.size(), kBytesHiddenShroudDeselect.data()};
inline constexpr uint32_t kNativeLeftRelease = 0x004AB9B0;

inline constexpr std::array<uint8_t, 5> kBytesInstantBuild = {
    0x8D, 0x7E, 0x2C, 0x8B, 0xCF};
static constexpr HookPoint kHpInstantBuild = {
    0x004C9B63, kBytesInstantBuild.size(), kBytesInstantBuild.data()};
inline constexpr uint32_t kFactoryApplyStep = 0x004C9B7B;

inline constexpr std::array<uint8_t, 4> kBytesVehicleWeapon = {0xD0, 0x6C, 0x74, 0x00};
inline constexpr std::array<uint8_t, 4> kBytesInfantryWeapon = {0xE0, 0x18, 0x52, 0x00};
inline constexpr std::array<uint8_t, 4> kBytesTechnoWeapon = {0x30, 0x33, 0x6F, 0x00};
inline constexpr std::array<HookPoint, 4> kWeaponSelectors{{
    {0x007F5F54, kBytesVehicleWeapon.size(), kBytesVehicleWeapon.data()},
    {0x007EB33C, kBytesInfantryWeapon.size(), kBytesInfantryWeapon.data()},
    {0x007E2588, kBytesTechnoWeapon.size(), kBytesTechnoWeapon.data()},
    {0x007E41A0, kBytesTechnoWeapon.size(), kBytesTechnoWeapon.data()}}};

inline constexpr std::array<uint8_t, 10> kBytesAirGroundCursor = {
    0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x10, 0xC2, 0x0C, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesAirGroundMember = {
    0x53, 0x52, 0xFF, 0x50, 0x70};
inline constexpr std::array<uint8_t, 5> kBytesAirGroundReceipt = {
    0xA1, 0xC8, 0xEC, 0xA8, 0x00};
static constexpr HookPoint kHpAirGroundCursor = {
    0x00692669, kBytesAirGroundCursor.size(), kBytesAirGroundCursor.data()};
static constexpr HookPoint kHpAirObjectCursor = {
    0x00692643, kBytesAirGroundCursor.size(), kBytesAirGroundCursor.data()};
inline constexpr std::array<uint8_t, 6> kBytesAirObjectClick = {
    0xFF, 0x92, 0x44, 0x01, 0x00, 0x00};
inline constexpr std::array<uint8_t, 8> kBytesAirWeapon = {
    0x8B, 0x18, 0x85, 0xDB, 0x89, 0x5C, 0x24, 0x40};
inline constexpr std::array<uint8_t, 6> kBytesAirProjectile = {
    0x8B, 0x93, 0xAC, 0x00, 0x00, 0x00};
static constexpr HookPoint kHpAirObjectClick = {
    0x004AE844, kBytesAirObjectClick.size(), kBytesAirObjectClick.data()};
static constexpr HookPoint kHpAirWeapon = {
    0x006FDD6F, kBytesAirWeapon.size(), kBytesAirWeapon.data()};
static constexpr HookPoint kHpAirProjectile = {
    0x006FF08B, kBytesAirProjectile.size(), kBytesAirProjectile.data()};
static constexpr HookPoint kHpAirGroundMember = {
    0x004AE91F, kBytesAirGroundMember.size(), kBytesAirGroundMember.data()};
static constexpr HookPoint kHpAirGroundReceipt = {
    0x004AE92D, kBytesAirGroundReceipt.size(), kBytesAirGroundReceipt.data()};


inline constexpr std::array<uint8_t, 5> kBytesBuildAnywhereAdjacency = {
    0xA1, 0x4C, 0x3D, 0xA8, 0x00};
static constexpr HookPoint kHpBuildAnywhereAdjacency = {
    0x004A8EB0, kBytesBuildAnywhereAdjacency.size(),
    kBytesBuildAnywhereAdjacency.data()};

inline constexpr std::array<uint8_t, 9> kBytesBuildPreviewShroud = {
    0xE8, 0xE2, 0x75, 0x10, 0x00, 0x84, 0xC0, 0x74, 0x38};
inline constexpr std::array<uint8_t, 9> kBytesBuildFootprintShroud = {
    0xE8, 0xFA, 0xD1, 0x0D, 0x00, 0x84, 0xC0, 0x75, 0x18};
static constexpr HookPoint kHpBuildPreviewShroud = {
    0x0047ED79, kBytesBuildPreviewShroud.size(), kBytesBuildPreviewShroud.data()};
static constexpr HookPoint kHpBuildFootprintShroud = {
    0x004A9161, kBytesBuildFootprintShroud.size(), kBytesBuildFootprintShroud.data()};
constexpr auto IgnoreFoundationShroud(std::array<uint8_t, 9> instructions) {
  instructions[5] = 0x30;
  return instructions;
}

inline constexpr std::array<uint8_t, 7> kBytesNarrativeMoveCamera = {
    0x8B, 0x4E, 0x44, 0x8D, 0x54, 0x24, 0x20};
inline constexpr std::array<uint8_t, 7> kBytesNarrativeCenterCamera = {
    0x8B, 0x46, 0x44, 0x8D, 0x4C, 0x24, 0x30};
inline constexpr std::array<uint8_t, 5> kBytesNarrativeJumpCameraHome = {
    0xE8, 0xC5, 0x17, 0x05, 0x00};
static constexpr HookPoint kHpNarrativeMoveCamera = {
    0x006DEDFF, kBytesNarrativeMoveCamera.size(),
    kBytesNarrativeMoveCamera.data()};
static constexpr HookPoint kHpNarrativeCenterCamera = {
    0x006DF795, kBytesNarrativeCenterCamera.size(),
    kBytesNarrativeCenterCamera.data()};
static constexpr HookPoint kHpNarrativeJumpCameraHome = {
    0x006DFDD6, kBytesNarrativeJumpCameraHome.size(),
    kBytesNarrativeJumpCameraHome.data()};
static constexpr uint32_t kTriggerActionSuccessEpilogue = 0x006DFDDB;
inline constexpr std::array<uint8_t, 6> kBytesNarrativeMoveCameraStandalone = {
    0x83, 0xEC, 0x14, 0x56, 0x8B, 0xF1};
inline constexpr std::array<uint8_t, 6> kBytesNarrativeCenterCameraStandalone =
    {0x83, 0xEC, 0x14, 0x8B, 0x41, 0x44};
inline constexpr std::array<uint8_t, 5>
    kBytesNarrativeJumpCameraHomeStandalone = {0xE8, 0x4B, 0xED, 0x04, 0x00};
static constexpr HookPoint kHpNarrativeMoveCameraStandalone = {
    0x006E26D0, kBytesNarrativeMoveCameraStandalone.size(),
    kBytesNarrativeMoveCameraStandalone.data()};
static constexpr HookPoint kHpNarrativeCenterCameraStandalone = {
    0x006E2790, kBytesNarrativeCenterCameraStandalone.size(),
    kBytesNarrativeCenterCameraStandalone.data()};
static constexpr HookPoint kHpNarrativeJumpCameraHomeStandalone = {
    0x006E2850, kBytesNarrativeJumpCameraHomeStandalone.size(),
    kBytesNarrativeJumpCameraHomeStandalone.data()};
inline constexpr std::array<uint8_t, 6> kBytesNarrativeSetFollowObject = {
    0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0};
static constexpr HookPoint kHpNarrativeSetFollowObject = {
    0x004AEB30, kBytesNarrativeSetFollowObject.size(),
    kBytesNarrativeSetFollowObject.data()};
inline constexpr std::array<uint8_t, 7> kBytesNarrativeCenterMapOnTeam = {
    0x8B, 0x4E, 0x34, 0x8D, 0x54, 0x24, 0x2C};
static constexpr HookPoint kHpNarrativeCenterMapOnTeam = {
    0x006E9ACF, kBytesNarrativeCenterMapOnTeam.size(),
    kBytesNarrativeCenterMapOnTeam.data()};
static constexpr uint32_t kNarrativeCenterMapOnTeamComplete = 0x006E9B5C;
static constexpr uint32_t kTeamCameraNativeEpilogue = 0x006EE196;
inline constexpr std::array<uint8_t, 6>
    kBytesNarrativeCenterMapOnTeamStandalone = {0x83, 0xEC, 0x18,
                                                0x56, 0x8B, 0xF1};
static constexpr HookPoint kHpNarrativeCenterMapOnTeamStandalone = {
    0x006EE100, kBytesNarrativeCenterMapOnTeamStandalone.size(),
    kBytesNarrativeCenterMapOnTeamStandalone.data()};
inline constexpr std::array<uint8_t, 5> kBytesLocalClearShroud = {
    0x53, 0x55, 0x56, 0x8B, 0xF1};
static constexpr HookPoint kHpLocalClearShroud = {
    0x004801F0, kBytesLocalClearShroud.size(), kBytesLocalClearShroud.data()};
inline constexpr std::array<uint8_t, 5> kBytesRadarShroudQuery = {
    0xE8, 0x0C, 0x06, 0xF3, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesRadarFogQuery = {
    0xE8, 0x27, 0x07, 0xF3, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesRadarEvents = {
    0xE8, 0xC4, 0x8A, 0x00, 0x00};
static constexpr HookPoint kHpRadarShroudQuery = {
    0x00655D4F, kBytesRadarShroudQuery.size(), kBytesRadarShroudQuery.data()};
static constexpr HookPoint kHpRadarFogQuery = {
    0x00655D74, kBytesRadarFogQuery.size(), kBytesRadarFogQuery.data()};
static constexpr HookPoint kHpRadarEvents = {
    0x00657537, kBytesRadarEvents.size(), kBytesRadarEvents.data()};
inline constexpr uintptr_t kFnRadarFogQuery = 0x005864A0;
inline constexpr uintptr_t kFnRadarEvents = 0x00660000;
inline constexpr std::array<uint8_t, 6> kBytesHiddenUnitDisplay = {
    0x8A, 0x44, 0x24, 0x2C, 0x84, 0xC0};
static constexpr HookPoint kHpHiddenUnitDisplay = {
    0x005F4B2C, kBytesHiddenUnitDisplay.size(), kBytesHiddenUnitDisplay.data()};
inline constexpr std::array<uint8_t, 7> kBytesInfantryShapeVisual = {
    0x8B, 0x8C, 0x24, 0x94, 0x00, 0x00, 0x00};
static constexpr HookPoint kHpInfantryShapeVisual = {
    0x00705E27, kBytesInfantryShapeVisual.size(), kBytesInfantryShapeVisual.data()};
inline constexpr std::array<uint8_t, 9> kBytesHiddenUnitConcreteDraw = {
    0x83, 0xF8, 0x05, 0x0F, 0x84, 0xF9, 0x04, 0x00, 0x00};
static constexpr HookPoint kHpHiddenUnitConcreteDraw = {
    0x0073CF3D, kBytesHiddenUnitConcreteDraw.size(),
    kBytesHiddenUnitConcreteDraw.data()};
inline constexpr std::array<uint8_t, 8> kBytesUndergroundUnitRenderPass = {
    0x40, 0x83, 0xF8, 0x05, 0x89, 0x44, 0x24, 0x2C};
static constexpr HookPoint kHpUndergroundUnitRenderPass = {
    0x006D95A1, kBytesUndergroundUnitRenderPass.size(),
    kBytesUndergroundUnitRenderPass.data()};
inline constexpr std::array<uint8_t, 14> kBytesDisguisedUnitTypeSelection = {
    0x8B, 0x16, 0x6A, 0x01, 0x8B, 0xCE, 0xFF,
    0x92, 0xCC, 0x00, 0x00, 0x00, 0x8B, 0xF8};
static constexpr HookPoint kHpDisguisedUnitTypeSelection = {
    0x0073D2E4, kBytesDisguisedUnitTypeSelection.size(),
    kBytesDisguisedUnitTypeSelection.data()};
inline constexpr std::array<uint8_t, 6> kBytesDisguisedUnitAresContinuation = {
    0x8B, 0x85, 0x38, 0x05, 0x00, 0x00};
static constexpr HookPoint kHpDisguisedUnitAresContinuation = {
    0x0073B4DA, kBytesDisguisedUnitAresContinuation.size(),
    kBytesDisguisedUnitAresContinuation.data()};
static constexpr uint32_t kUnitVoxelDrawEpilogue = 0x0073C5DC;
inline constexpr std::array<uint8_t, 13> kBytesUnitVoxelDrawEpilogue = {
    0x5F, 0x5E, 0x5D, 0x5B, 0x81, 0xC4, 0xB4, 0x01, 0x00, 0x00, 0xC2, 0x20, 0x00};
inline constexpr std::array<uint8_t, 9> kBytesLocalShroudInteraction = {
    0x80, 0x3E, 0x00, 0x0F, 0x85, 0xEB, 0x00, 0x00, 0x00};
static constexpr HookPoint kHpLocalShroudInteraction = {
    0x006924FC, kBytesLocalShroudInteraction.size(),
    kBytesLocalShroudInteraction.data()};
inline constexpr std::array<uint8_t, 6> kBytesShroudForceAttackAction = {
    0x84, 0xC0, 0x74, 0x4A, 0x85, 0xDB};
static constexpr HookPoint kHpShroudForceAttackAction = {
    0x004DDE73, kBytesShroudForceAttackAction.size(),
    kBytesShroudForceAttackAction.data()};
static constexpr uint32_t kFootMouseOverCellReturnAction = 0x004DDEC1;
inline constexpr std::array<uint8_t, 6> kBytesShroudSpecialMove = {
    0x8A, 0x88, 0x8D, 0x0C, 0x00, 0x00};
static constexpr HookPoint kHpShroudSpecialMove = {
    0x004DDE85, kBytesShroudSpecialMove.size(), kBytesShroudSpecialMove.data()};
inline constexpr uint32_t kCellMoveClickReturn = 0x004D8074;
inline constexpr std::array<uint8_t, 6> kBytesShroudMoveClick = {
    0x38, 0x98, 0x8D, 0x0C, 0x00, 0x00};
static constexpr HookPoint kHpShroudMoveClick = {
    0x004DE26B, kBytesShroudMoveClick.size(), kBytesShroudMoveClick.data()};
inline constexpr std::array<uint8_t, 4> kBytesLocalMapBoundaryX = {0xE4, 0xF8,
                                                                   0x87, 0x00};
inline constexpr std::array<uint8_t, 4> kBytesLocalMapBoundaryY = {0xE8, 0xF8,
                                                                   0x87, 0x00};
inline constexpr std::array<uint8_t, 4> kBytesLocalMapBoundaryWidth = {
    0xEC, 0xF8, 0x87, 0x00};
inline constexpr std::array<uint8_t, 4> kBytesLocalMapBoundaryHeight = {
    0xF0, 0xF8, 0x87, 0x00};
static constexpr HookPoint kHpLocalMapBoundaryX = {
    0x006D8641, kBytesLocalMapBoundaryX.size(), kBytesLocalMapBoundaryX.data()};
static constexpr HookPoint kHpLocalMapBoundaryY = {
    0x006D866A, kBytesLocalMapBoundaryY.size(), kBytesLocalMapBoundaryY.data()};
static constexpr HookPoint kHpLocalMapBoundaryWidth = {
    0x006D8674, kBytesLocalMapBoundaryWidth.size(),
    kBytesLocalMapBoundaryWidth.data()};
static constexpr HookPoint kHpLocalMapBoundaryHeight = {
    0x006D869F, kBytesLocalMapBoundaryHeight.size(),
    kBytesLocalMapBoundaryHeight.data()};

inline constexpr std::array<uint8_t, 6> kBytesLocalSelectAllUnits = {
    0x8A, 0x80, 0x30, 0x02, 0x00, 0x00};
static constexpr HookPoint kHpLocalSelectAllUnits = {
    0x005F6C66, kBytesLocalSelectAllUnits.size(),
    kBytesLocalSelectAllUnits.data()};
inline constexpr std::array<uint8_t, 6> kBytesLocalSelectAllUnitsSpawnedAction =
    {0x8A, 0x87, 0xD4, 0x03, 0x00, 0x00};
static constexpr HookPoint kHpLocalSelectAllUnitsSpawnedAction = {
    0x00692766, kBytesLocalSelectAllUnitsSpawnedAction.size(),
    kBytesLocalSelectAllUnitsSpawnedAction.data()};
inline constexpr std::array<uint8_t, 6> kBytesLocalSelectAllUnitsSpawnedSelect =
    {0x8A, 0x87, 0xD4, 0x03, 0x00, 0x00};
static constexpr HookPoint kHpLocalSelectAllUnitsSpawnedSelect = {
    0x005F4578, kBytesLocalSelectAllUnitsSpawnedSelect.size(),
    kBytesLocalSelectAllUnitsSpawnedSelect.data()};
inline constexpr std::array<uint8_t, 6> kBytesLocalSelectAllUnitsRectangle = {
    0xFF, 0x90, 0x3C, 0x01, 0x00, 0x00};
static constexpr HookPoint kHpLocalSelectAllUnitsRectangle = {
    0x004AC2D9, kBytesLocalSelectAllUnitsRectangle.size(),
    kBytesLocalSelectAllUnitsRectangle.data()};

inline constexpr std::array<uint8_t, 5> kBytesGarrisonRepairOwner = {
    0x8B, 0xCE, 0xFF, 0x50, 0x3C};
static constexpr HookPoint kHpGarrisonRepairOwner = {
    0x006927E7, kBytesGarrisonRepairOwner.size(),
    kBytesGarrisonRepairOwner.data()};
inline constexpr std::array<uint8_t, 6> kBytesGarrisonRepairCursor = {
    0xFF, 0x92, 0x94, 0x00, 0x00, 0x00};
static constexpr HookPoint kHpGarrisonRepairCursor = {
    0x006927FB, kBytesGarrisonRepairCursor.size(),
    kBytesGarrisonRepairCursor.data()};

inline constexpr std::array<uint8_t, 5> kBytesProxyObjectCursor = {
    0x8B, 0xC8, 0xFF, 0x52, 0x74};
inline constexpr std::array<uint8_t, 5> kBytesProxyCellCursor = {
    0x8B, 0xC8, 0xFF, 0x52, 0x70};
static constexpr HookPoint kHpProxyObjectCursor = {
    0x0069263E, kBytesProxyObjectCursor.size(), kBytesProxyObjectCursor.data()};
static constexpr HookPoint kHpProxyCellCursor = {
    0x00692664, kBytesProxyCellCursor.size(), kBytesProxyCellCursor.data()};
inline constexpr std::array<uint8_t, 5> kBytesProxySelectedGroupHouse = {
    0xE8, 0x9B, 0xF9, 0x05, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesProxyClickCandidateHouse = {
    0xE8, 0xC1, 0xF8, 0x05, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesProxyEligibilityCandidateHouse = {
    0xE8, 0x2D, 0xF4, 0x05, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesProxyCursorCandidateHouse = {
    0xE8, 0xFD, 0x8E, 0xE7, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyModeCandidateHouse = {
    0xE8, 0xAD, 0x8E, 0xE7, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyRectangleCandidateHouse = {
    0xE8, 0x2B, 0x10, 0xE3, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxySameTypeSelectedHouse = {
    0xE8, 0x3F, 0x0F, 0xE3, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxySelectionGroup = {
    0xA1, 0xC8, 0xEC, 0xA8, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesProxySameTypeFilter = {
    0x85, 0xC9, 0x74, 0x36, 0x8A};

static constexpr HookPoint kHpProxySelectedGroupHouse = {
    0x004ABD50, kBytesProxySelectedGroupHouse.size(),
    kBytesProxySelectedGroupHouse.data()};
static constexpr HookPoint kHpProxyClickCandidateHouse = {
    0x004ABE2A, kBytesProxyClickCandidateHouse.size(),
    kBytesProxyClickCandidateHouse.data()};
static constexpr HookPoint kHpProxyEligibilityCandidateHouse = {
    0x004AC2BE, kBytesProxyEligibilityCandidateHouse.size(),
    kBytesProxyEligibilityCandidateHouse.data()};
static constexpr HookPoint kHpProxyCursorCandidateHouse = {
    0x006927EE, kBytesProxyCursorCandidateHouse.size(),
    kBytesProxyCursorCandidateHouse.data()};
static constexpr HookPoint kHpProxyModeCandidateHouse = {
    0x0069283E, kBytesProxyModeCandidateHouse.size(),
    kBytesProxyModeCandidateHouse.data()};
static constexpr HookPoint kHpProxyRectangleCandidateHouse = {
    0x006DA6C0, kBytesProxyRectangleCandidateHouse.size(),
    kBytesProxyRectangleCandidateHouse.data()};
static constexpr HookPoint kHpProxySameTypeSelectedHouse = {
    0x006DA7AC, kBytesProxySameTypeSelectedHouse.size(),
    kBytesProxySameTypeSelectedHouse.data()};
static constexpr HookPoint kHpProxySelectionGroup = {
    0x005F45AF, kBytesProxySelectionGroup.size(),
    kBytesProxySelectionGroup.data()};
static constexpr HookPoint kHpProxySameTypeFilter = {
    0x00732580, kBytesProxySameTypeFilter.size(),
    kBytesProxySameTypeFilter.data()};

inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse01 = {
    0xE8, 0xC6, 0xB7, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse02 = {
    0xE8, 0x43, 0xB7, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse03 = {
    0xE8, 0x18, 0xB6, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse04 = {
    0xE8, 0xFA, 0xB5, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse05 = {
    0xE8, 0x54, 0xB5, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse06 = {
    0xE8, 0xF4, 0xB4, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse07 = {
    0xE8, 0xF8, 0xB2, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse08 = {
    0xE8, 0x6B, 0xB1, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse09 = {
    0xE8, 0xC4, 0xAE, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse10 = {
    0xE8, 0x3F, 0xAE, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse11 = {
    0xE8, 0x2E, 0xAC, 0xE0, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyActionHouse12 = {
    0xE8, 0xA2, 0xAA, 0xE0, 0xFF};

static constexpr HookPoint kHpProxyActionHouse01 = {
    0x006FFF25, kBytesProxyActionHouse01.size(),
    kBytesProxyActionHouse01.data()};
static constexpr HookPoint kHpProxyActionHouse02 = {
    0x006FFFA8, kBytesProxyActionHouse02.size(),
    kBytesProxyActionHouse02.data()};
static constexpr HookPoint kHpProxyActionHouse03 = {
    0x007000D3, kBytesProxyActionHouse03.size(),
    kBytesProxyActionHouse03.data()};
static constexpr HookPoint kHpProxyActionHouse04 = {
    0x007000F1, kBytesProxyActionHouse04.size(),
    kBytesProxyActionHouse04.data()};
static constexpr HookPoint kHpProxyActionHouse05 = {
    0x00700197, kBytesProxyActionHouse05.size(),
    kBytesProxyActionHouse05.data()};
static constexpr HookPoint kHpProxyActionHouse06 = {
    0x007001F7, kBytesProxyActionHouse06.size(),
    kBytesProxyActionHouse06.data()};
static constexpr HookPoint kHpProxyActionHouse07 = {
    0x007003F3, kBytesProxyActionHouse07.size(),
    kBytesProxyActionHouse07.data()};
static constexpr HookPoint kHpProxyActionHouse08 = {
    0x00700580, kBytesProxyActionHouse08.size(),
    kBytesProxyActionHouse08.data()};
static constexpr HookPoint kHpProxyActionHouse09 = {
    0x00700827, kBytesProxyActionHouse09.size(),
    kBytesProxyActionHouse09.data()};
static constexpr HookPoint kHpProxyActionHouse10 = {
    0x007008AC, kBytesProxyActionHouse10.size(),
    kBytesProxyActionHouse10.data()};
static constexpr HookPoint kHpProxyActionHouse11 = {
    0x00700ABD, kBytesProxyActionHouse11.size(),
    kBytesProxyActionHouse11.data()};
static constexpr HookPoint kHpProxyActionHouse12 = {
    0x00700C49, kBytesProxyActionHouse12.size(),
    kBytesProxyActionHouse12.data()};

inline constexpr std::array<uint8_t, 5> kBytesProxyUnitObjectActionHouse01 = {
    0xE8, 0x58, 0xB9, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitObjectActionHouse02 = {
    0xE8, 0xA8, 0xB5, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitObjectActionHouse03 = {
    0xE8, 0x24, 0xB5, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitObjectActionHouse04 = {
    0xE8, 0xC7, 0xB4, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitObjectActionHouse05 = {
    0xE8, 0x32, 0xB4, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitObjectActionHouse06 = {
    0xE8, 0x6B, 0xB3, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitObjectActionHouse07 = {
    0xE8, 0xF6, 0xB2, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitCellActionHouse01 = {
    0xE8, 0x2C, 0xB2, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitCellActionHouse02 = {
    0xE8, 0xD7, 0xB1, 0xDC, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesProxyUnitCellActionHouse03 = {
    0xE8, 0xBA, 0xAF, 0xDC, 0xFF};

static constexpr HookPoint kHpProxyUnitObjectActionHouse01 = {
    0x0073FD93, kBytesProxyUnitObjectActionHouse01.size(),
    kBytesProxyUnitObjectActionHouse01.data()};
static constexpr HookPoint kHpProxyUnitObjectActionHouse02 = {
    0x00740143, kBytesProxyUnitObjectActionHouse02.size(),
    kBytesProxyUnitObjectActionHouse02.data()};
static constexpr HookPoint kHpProxyUnitObjectActionHouse03 = {
    0x007401C7, kBytesProxyUnitObjectActionHouse03.size(),
    kBytesProxyUnitObjectActionHouse03.data()};
static constexpr HookPoint kHpProxyUnitObjectActionHouse04 = {
    0x00740224, kBytesProxyUnitObjectActionHouse04.size(),
    kBytesProxyUnitObjectActionHouse04.data()};
static constexpr HookPoint kHpProxyUnitObjectActionHouse05 = {
    0x007402B9, kBytesProxyUnitObjectActionHouse05.size(),
    kBytesProxyUnitObjectActionHouse05.data()};
static constexpr HookPoint kHpProxyUnitObjectActionHouse06 = {
    0x00740380, kBytesProxyUnitObjectActionHouse06.size(),
    kBytesProxyUnitObjectActionHouse06.data()};
static constexpr HookPoint kHpProxyUnitObjectActionHouse07 = {
    0x007403F5, kBytesProxyUnitObjectActionHouse07.size(),
    kBytesProxyUnitObjectActionHouse07.data()};
static constexpr HookPoint kHpProxyUnitCellActionHouse01 = {
    0x007404BF, kBytesProxyUnitCellActionHouse01.size(),
    kBytesProxyUnitCellActionHouse01.data()};
static constexpr HookPoint kHpProxyUnitCellActionHouse02 = {
    0x00740514, kBytesProxyUnitCellActionHouse02.size(),
    kBytesProxyUnitCellActionHouse02.data()};
static constexpr HookPoint kHpProxyUnitCellActionHouse03 = {
    0x00740731, kBytesProxyUnitCellActionHouse03.size(),
    kBytesProxyUnitCellActionHouse03.data()};

inline constexpr std::array<uint8_t, 5> kBytesProxyInfantryCellEntry = {
    0xE8, 0xDD, 0xBE, 0xFE, 0xFF};
static constexpr HookPoint kHpProxyInfantryCellEntry = {
    0x0051F80E, kBytesProxyInfantryCellEntry.size(),
    kBytesProxyInfantryCellEntry.data()};
inline constexpr std::array<uint8_t, 5> kBytesProxyInfantryCellWeapon = {
    0xE8, 0x9E, 0xBE, 0xFE, 0xFF};
static constexpr HookPoint kHpProxyInfantryCellWeapon = {
    0x0051F84D, kBytesProxyInfantryCellWeapon.size(),
    kBytesProxyInfantryCellWeapon.data()};
inline constexpr std::array<uint8_t, 5> kBytesProxyInfantryCellDeployed = {
    0xE8, 0x3D, 0xBE, 0xFE, 0xFF};
static constexpr HookPoint kHpProxyInfantryCellDeployed = {
    0x0051F8AE, kBytesProxyInfantryCellDeployed.size(),
    kBytesProxyInfantryCellDeployed.data()};

inline constexpr std::array<uint8_t, 6> kBytesProxyActionHousePointer = {
    0x8B, 0x0D, 0x4C, 0x3D, 0xA8, 0x00};
inline constexpr std::array<uint8_t, 6> kBytesProxyPlanningHousePointer = {
    0x8B, 0x0D, 0x4C, 0x3D, 0xA8, 0x00};
inline constexpr std::array<uint8_t, 7> kBytesProxyMegaMissionCall = {
    0x8B, 0xD3, 0xE8, 0xA5, 0x70, 0xF4, 0xFF};
inline constexpr std::array<uint8_t, 8> kBytesProxyMegaMissionHouse = {
    0xA1, 0x4C, 0x3D, 0xA8, 0x00, 0x8B, 0x48, 0x30};
inline constexpr std::array<uint8_t, 9> kBytesProxyDirectMegaMissionHouse = {
    0x8B, 0x0D, 0x4C, 0x3D, 0xA8, 0x00, 0x8B, 0x51, 0x30};
inline constexpr std::array<uint8_t, 6> kBytesProxyTargetEventHouse = {
    0x8B, 0x15, 0x4C, 0x3D, 0xA8, 0x00};

static constexpr HookPoint kHpProxyActionHousePointer = {
    0x007007AC, kBytesProxyActionHousePointer.size(),
    kBytesProxyActionHousePointer.data()};
static constexpr HookPoint kHpProxyPlanningHousePointer = {
    0x0070086F, kBytesProxyPlanningHousePointer.size(),
    kBytesProxyPlanningHousePointer.data()};
static constexpr HookPoint kHpProxyMegaMissionCall = {
    0x006FFDE4, kBytesProxyMegaMissionCall.size(),
    kBytesProxyMegaMissionCall.data()};
static constexpr HookPoint kHpProxyMegaMissionHouse = {
    0x00646EE3, kBytesProxyMegaMissionHouse.size(),
    kBytesProxyMegaMissionHouse.data()};
static constexpr HookPoint kHpProxyDirectMegaMissionHouse = {
    0x006FFC80, kBytesProxyDirectMegaMissionHouse.size(),
    kBytesProxyDirectMegaMissionHouse.data()};
static constexpr HookPoint kHpProxyTargetEventHouse = {
    0x006FFE1B, kBytesProxyTargetEventHouse.size(),
    kBytesProxyTargetEventHouse.data()};

inline constexpr std::array<uint8_t, 5> kBytesLocalTechSidebarInfantry = {
    0xE8, 0x13, 0x21, 0x0B, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesLocalTechSidebarUnit = {
    0xE8, 0xCE, 0x20, 0x0B, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesLocalTechSidebarAircraft = {
    0xE8, 0x8D, 0x20, 0x0B, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesLocalTechSidebarBuilding = {
    0xE8, 0x4D, 0x20, 0x0B, 0x00};
inline constexpr std::array<uint8_t, 5> kBytesLocalTechSidebarStatus = {
    0xE8, 0x99, 0xE0, 0xE4, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesLocalTechCameoRemoval = {
    0xE8, 0xEA, 0xD0, 0xE4, 0xFF};
inline constexpr std::array<uint8_t, 5> kBytesLocalTechRecheckCameos = {
    0xE8, 0xC8, 0x28, 0x00, 0x00};
inline constexpr std::array<uint8_t, 6>
    kBytesLocalTechPreventUnlockedCameoRemoval = {0x8B, 0x44, 0x24,
                                                  0x2C, 0x39, 0x38};
inline constexpr std::array<uint8_t, 5> kBytesSingleplayerTechFactorySearch = {
    0xE8, 0xC8, 0xFE, 0xEF, 0xFF};
static constexpr HookPoint kHpLocalTechSidebarInfantry = {
    0x00445758, kBytesLocalTechSidebarInfantry.size(),
    kBytesLocalTechSidebarInfantry.data()};
static constexpr HookPoint kHpLocalTechSidebarUnit = {
    0x0044579D, kBytesLocalTechSidebarUnit.size(),
    kBytesLocalTechSidebarUnit.data()};
static constexpr HookPoint kHpLocalTechSidebarAircraft = {
    0x004457DE, kBytesLocalTechSidebarAircraft.size(),
    kBytesLocalTechSidebarAircraft.data()};
static constexpr HookPoint kHpLocalTechSidebarBuilding = {
    0x0044581E, kBytesLocalTechSidebarBuilding.size(),
    kBytesLocalTechSidebarBuilding.data()};
static constexpr HookPoint kHpLocalTechSidebarStatus = {
    0x006A97D2, kBytesLocalTechSidebarStatus.size(),
    kBytesLocalTechSidebarStatus.data()};
static constexpr HookPoint kHpLocalTechCameoRemoval = {
    0x006AA781, kBytesLocalTechCameoRemoval.size(),
    kBytesLocalTechCameoRemoval.data()};
static constexpr HookPoint kHpLocalTechRecheckCameos = {
    0x006A7D33, kBytesLocalTechRecheckCameos.size(),
    kBytesLocalTechRecheckCameos.data()};
static constexpr HookPoint kHpLocalTechPreventUnlockedCameoRemoval = {
    0x006AA7B6, kBytesLocalTechPreventUnlockedCameoRemoval.size(),
    kBytesLocalTechPreventUnlockedCameoRemoval.data()};
static constexpr HookPoint kHpSingleplayerTechFactorySearch = {
    0x005F79A3, kBytesSingleplayerTechFactorySearch.size(),
    kBytesSingleplayerTechFactorySearch.data()};
inline constexpr uintptr_t kFnStripClassRecheckCameos = 0x006AA600;

inline constexpr uint32_t kAresSupportAction = 0x35A40;
inline constexpr uint32_t kAresSupportRadar = 0x34D00;
inline constexpr std::array<uint8_t, 5> kAresSupportShroudQuery = {
    0xE8, 0x30, 0x2A, 0xFF, 0xFF};
inline constexpr std::array<uint8_t, 7> kAresSupportCursorRead = {
    0x0F, 0xB6, 0x87, 0xE3, 0x01, 0x00, 0x00};
inline constexpr std::array<uint8_t, 7> kAresSupportCursorVisible = {
    0xB8, 0x01, 0x00, 0x00, 0x00, 0x90, 0x90};
inline constexpr std::array<HookPoint, 2> AresSupportChecks(uint32_t base) {
  return {{{base + 0x33F4B, kAresSupportShroudQuery.size(), kAresSupportShroudQuery.data()},
           {base + 0x33F9A, kAresSupportCursorRead.size(), kAresSupportCursorRead.data()}}};
}
inline constexpr std::array<uint8_t, 9> kSupportFromTactical = {
    0xFF, 0x36, 0x8B, 0xC8, 0xE8, 0x4E, 0xE4, 0xFF, 0xFF};
inline constexpr std::array<uint8_t, 8> kSupportFromRadar = {
    0x56, 0x8B, 0xC8, 0xE8, 0x72, 0xF1, 0xFF, 0xFF};
inline constexpr std::array<uint8_t, 34> kSupportTargetValidation = {
    0x84, 0xC0, 0x0F, 0x94, 0xC1, 0x88, 0x4C, 0x24,
    0x13, 0x84, 0xC0, 0x75, 0x1B, 0x85, 0xDB, 0x74,
    0x2D, 0x6A, 0x01, 0x56, 0xFF, 0x35, 0x4C, 0x3D,
    0xA8, 0x00, 0x8B, 0xCB, 0x57, 0xE8, 0xDE, 0x8D, 0x03, 0x00};
inline constexpr std::array<uint8_t, 15> kSupportCursorDispatch = {
    0x6A, 0xFF, 0x50, 0x51, 0xE8, 0x96, 0x3E, 0x02, 0x00,
    0x33, 0xC0, 0x38, 0x44, 0x24, 0x13};
inline constexpr std::array<HookPoint, 4> AresSupportContext(uint32_t base) {
  return {{{base + 0x35A59, kSupportFromTactical.size(), kSupportFromTactical.data()},
           {base + 0x34D36, kSupportFromRadar.size(), kSupportFromRadar.data()},
           {base + 0x33F50, kSupportTargetValidation.size(), kSupportTargetValidation.data()},
           {base + 0x33FA1, kSupportCursorDispatch.size(), kSupportCursorDispatch.data()}}};
}

inline constexpr uint32_t kAresCameoVectors = 0xC1B88;
inline constexpr uint32_t kAresDrawCameo = 0x2C450;
inline constexpr uint32_t kAresRecheckCameos = 0x2C660;
inline constexpr uint32_t kAresDrawItemsOperand = 0x2C464;
inline constexpr uint32_t kAresRecheckItemsOperand = 0x2C69C;
inline constexpr uint32_t kAresRecheckCountOperand = 0x2C6A2;
inline constexpr uint32_t kAresRemovePredicate = 0x2BDD0;
inline constexpr std::array<uint8_t, 8> kAresPredicateEntry = {
    0x83, 0xEC, 0x70, 0x56, 0x8B, 0x74, 0x24, 0x78};
inline constexpr std::array<uint8_t, 5> kAresFirstCheck = {
    0xE8, 0x0A, 0xF7, 0xFF, 0xFF};
inline constexpr std::array<uint8_t, 5> kAresFollowingCheck = {
    0xE8, 0xEA, 0xF6, 0xFF, 0xFF};
inline constexpr std::array<HookPoint, 2> AresCameoChecks(uint32_t base) {
  return {{{base + 0x2C6C1, kAresFirstCheck.size(), kAresFirstCheck.data()},
           {base + 0x2C6E1, kAresFollowingCheck.size(), kAresFollowingCheck.data()}}};
}

}
}
}
