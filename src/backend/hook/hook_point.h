// Supported Mental Omega 3.3.6 patch catalog.
//
// Every feature patch belongs here so compatibility checks and reviewers can
// see the complete executable ABI surface in one place. `expected` must match
// the unmodified gamemd.exe bytes before MemoryAPI writes anything.
#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace yrtr {
namespace backend {
namespace hook {
// Hook at where and how many instruction bytes the hook occupies. Feature
// hooks also carry the original bytes from the supported Mental Omega
// executable so an incompatible executable or another mod cannot be patched
// silently.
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

// Assume the executable's image base always be 0x00400000.
static constexpr uint32_t kImageBase = 0x00400000;
// RectangleStruct passed by TacticalClass to object renderers.
static constexpr uint32_t kTacticalRenderBounds = 0x00886FA0;

static constexpr HookPoint kHpUpdate = {0x005D4D50, 5};
static constexpr HookPoint kHpExitGame = {0x007E14AC, 4};

// Player building-adjacency scan. Returning through its original success
// epilogue allows remote placement without changing CellClass terrain checks.
inline constexpr std::array<uint8_t, 5> kBytesBuildAnywhereAdjacency = {
    0xA1, 0x4C, 0x3D, 0xA8, 0x00};
static constexpr HookPoint kHpBuildAnywhereAdjacency = {
    0x004A8EB0, kBytesBuildAnywhereAdjacency.size(),
    kBytesBuildAnywhereAdjacency.data()};
// TActionClass::Execute handles the three presentation-only camera actions
// inline. Redirecting their case entries to the function's native success
// epilogue suppresses scripted movement without touching player camera input
// or synchronized trigger state. That epilogue sets AL=true, restores the
// function's four saved registers and 0x240-byte frame, then uses `ret 0x10`
// for Execute's four stack arguments.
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
// The same three TAction implementations also exist as standalone __thiscall
// functions. Ares intercepts TActionClass::Execute before the vanilla inline
// dispatch, so extension or non-inlined paths can reach these entry points.
// Each function receives four stack arguments and returns bool with `ret 0x10`;
// replacing the entry with the shared success stub preserves trigger progress
// while skipping only the local camera presentation.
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
// DisplayClass::SetFollowObject(ObjectClass*) writes ObjectToFollow and derives
// FollowObject from its single stack argument. It is a void __thiscall setter
// ending in `ret 4`. Suppressing the setter while narrative input unlock is
// enabled prevents same-frame campaign reattachment rather than clearing the
// local presentation fields on the trainer's later 50 ms update.
inline constexpr std::array<uint8_t, 6> kBytesNarrativeSetFollowObject = {
    0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0};
static constexpr HookPoint kHpNarrativeSetFollowObject = {
    0x004AEB30, kBytesNarrativeSetFollowObject.size(),
    kBytesNarrativeSetFollowObject.data()};
// Team script action 34 ("Center Map On Team") is separate from trigger
// actions. TeamClass::AI contains an inline handler and also exposes a
// standalone handler used by alternate dispatch paths. The inline hook jumps
// to its native StepCompleted=true epilogue; the standalone entry is replaced
// by a matching helper so team script progress remains synchronized while the
// local camera operation is omitted.
inline constexpr std::array<uint8_t, 7> kBytesNarrativeCenterMapOnTeam = {
    0x8B, 0x4E, 0x34, 0x8D, 0x54, 0x24, 0x2C};
static constexpr HookPoint kHpNarrativeCenterMapOnTeam = {
    0x006E9ACF, kBytesNarrativeCenterMapOnTeam.size(),
    kBytesNarrativeCenterMapOnTeam.data()};
static constexpr uint32_t kNarrativeCenterMapOnTeamComplete = 0x006E9B5C;
inline constexpr std::array<uint8_t, 6>
    kBytesNarrativeCenterMapOnTeamStandalone = {0x83, 0xEC, 0x18,
                                                0x56, 0x8B, 0xF1};
static constexpr HookPoint kHpNarrativeCenterMapOnTeamStandalone = {
    0x006EE100, kBytesNarrativeCenterMapOnTeamStandalone.size(),
    kBytesNarrativeCenterMapOnTeamStandalone.data()};
// CellClass shroud/fog overlay renderer. This is presentation-only and is
// called from TacticalClass rendering paths, not simulation logic.
inline constexpr std::array<uint8_t, 5> kBytesLocalClearShroud = {
    0x53, 0x55, 0x56, 0x8B, 0xF1};
static constexpr HookPoint kHpLocalClearShroud = {
    0x004801F0, kBytesLocalClearShroud.size(), kBytesLocalClearShroud.data()};
// ObjectClass::DrawIfVisible reads its EvenIfCloaked argument here before
// consulting ObjectClass::NeedsRedraw. The replacement preserves the following
// InLimbo and clipping checks and filters the override to special technos.
inline constexpr std::array<uint8_t, 6> kBytesHiddenUnitDisplay = {
    0x8A, 0x44, 0x24, 0x2C, 0x84, 0xC0};
static constexpr HookPoint kHpHiddenUnitDisplay = {
    0x005F4B2C, kBytesHiddenUnitDisplay.size(), kBytesHiddenUnitDisplay.data()};
// UnitClass::DrawIt calls VisualCharacter and exits immediately when the
// result is VisualType::Hidden (5). This is the concrete vehicle renderer
// gate; bypassing it here leaves every non-rendering VisualCharacter caller
// unchanged.
inline constexpr std::array<uint8_t, 9> kBytesHiddenUnitConcreteDraw = {
    0x83, 0xF8, 0x05, 0x0F, 0x84, 0xF9, 0x04, 0x00, 0x00};
static constexpr HookPoint kHpHiddenUnitConcreteDraw = {
    0x0073CF3D, kBytesHiddenUnitConcreteDraw.size(),
    kBytesHiddenUnitConcreteDraw.data()};
// TacticalClass::RenderLayers reaches this block after each of its five layer
// lists. EAX is the current Layer value; zero is Underground and two is
// Ground. The hook adds read-only underground and fully-hidden-infantry render
// passes before reproducing the native increment, comparison and local update.
inline constexpr std::array<uint8_t, 8> kBytesUndergroundUnitRenderPass = {
    0x40, 0x83, 0xF8, 0x05, 0x89, 0x44, 0x24, 0x2C};
static constexpr HookPoint kHpUndergroundUnitRenderPass = {
    0x006D95A1, kBytesUndergroundUnitRenderPass.size(),
    kBytesUndergroundUnitRenderPass.data()};
// UnitClass::DrawIt has the real UnitType in EDI, then replaces it with
// GetDisguise(true) before deciding whether to use the VXL or SHP renderer.
// Skipping this earlier draw-time replacement is required for Mirage units:
// a tree disguise otherwise selects the SHP path before DrawAsVXL is reached.
inline constexpr std::array<uint8_t, 14> kBytesDisguisedUnitTypeSelection = {
    0x8B, 0x16, 0x6A, 0x01, 0x8B, 0xCE, 0xFF,
    0x92, 0xCC, 0x00, 0x00, 0x00, 0x8B, 0xF8};
static constexpr HookPoint kHpDisguisedUnitTypeSelection = {
    0x0073D2E4, kBytesDisguisedUnitTypeSelection.size(),
    kBytesDisguisedUnitTypeSelection.data()};
// Ares' UnitClass_DrawVXL_WaterType hook at 0x0073B4A0 selects the effective
// art type in EBX and resumes directly at 0x0073B4DA. Hook that continuation,
// after Ares has preserved deployed/water/custom art, rather than the vanilla
// disguise block at 0x0073B4AD that Ares never executes.
inline constexpr std::array<uint8_t, 6> kBytesDisguisedUnitAresContinuation = {
    0x8B, 0x85, 0x38, 0x05, 0x00, 0x00};
static constexpr HookPoint kHpDisguisedUnitAresContinuation = {
    0x0073B4DA, kBytesDisguisedUnitAresContinuation.size(),
    kBytesDisguisedUnitAresContinuation.data()};
// ProcessClickCoords has already computed its shroud and fog booleans here.
// Clear only these two input-path outputs. Cell/house visibility is untouched.
// This hook is installed transactionally with kHpLocalClearShroud and is not
// exposed as a separate feature.
inline constexpr std::array<uint8_t, 9> kBytesLocalShroudInteraction = {
    0x80, 0x3E, 0x00, 0x0F, 0x85, 0xEB, 0x00, 0x00, 0x00};
static constexpr HookPoint kHpLocalShroudInteraction = {
    0x006924FC, kBytesLocalShroudInteraction.size(),
    kBytesLocalShroudInteraction.data()};
// FootClass's shared MouseOverCell wrapper checks actual shroud after its
// concrete techno resolver has returned an Action in EBX. Preserve Attack
// instead of entering the vanilla Move/NoMove downgrade. The native
// ReturnAction block moves EBX to EAX and performs `ret 0x0C`.
inline constexpr std::array<uint8_t, 6> kBytesShroudForceAttackAction = {
    0x84, 0xC0, 0x74, 0x4A, 0x85, 0xDB};
static constexpr HookPoint kHpShroudForceAttackAction = {
    0x004DDE73, kBytesShroudForceAttackAction.size(),
    kBytesShroudForceAttackAction.data()};
static constexpr uint32_t kFootMouseOverCellReturnAction = 0x004DDEC1;
// Address operands read by the TacticalClass camera clamp at 0x006D8640.
// Repoint only these reads from VisibleRect to MapRect. No map state changes.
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

// ObjectClass::IsSelectable reads ObjectTypeClass::Selectable after all
// instance checks have passed. The hook reproduces this read and overrides a
// false result only for FootClass objects from verified local Display/Tactical
// selection callers. Buildings, targeting, AI and simulation callers continue
// to receive the native value.
inline constexpr std::array<uint8_t, 6> kBytesLocalSelectAllUnits = {
    0x8A, 0x80, 0x30, 0x02, 0x00, 0x00};
static constexpr HookPoint kHpLocalSelectAllUnits = {
    0x005F6C66, kBytesLocalSelectAllUnits.size(),
    kBytesLocalSelectAllUnits.data()};
// The drag-box callback performs a second CanBeSelectedNow virtual call after
// its IsSelectable, ownership and rectangle checks. Campaign objects can fail
// this instance-level gate even though the click-selection path now accepts
// them. Override only for FootClass candidates in this UI callback; buildings
// replay the original virtual call and command validation remains native.
inline constexpr std::array<uint8_t, 6> kBytesLocalSelectAllUnitsRectangle = {
    0xFF, 0x90, 0x3C, 0x01, 0x00, 0x00};
static constexpr HookPoint kHpLocalSelectAllUnitsRectangle = {
    0x004AC2D9, kBytesLocalSelectAllUnitsRectangle.size(),
    kBytesLocalSelectAllUnitsRectangle.data()};

// DisplayClass::DecideAction's repair-mode path has already verified that the
// hovered object is a BuildingClass. This is its second GetOwningHouse call,
// immediately before the local-control predicate. The replacement may return
// CurrentPlayer only for a neutral building containing CurrentPlayer-owned
// infantry; the subsequent CanBeRepaired/IsStrange checks and native REPAIR
// event remain untouched.
inline constexpr std::array<uint8_t, 5> kBytesGarrisonRepairOwner = {
    0x8B, 0xCE, 0xFF, 0x52, 0x3C};
static constexpr HookPoint kHpGarrisonRepairOwner = {
    0x006929DE, kBytesGarrisonRepairOwner.size(),
    kBytesGarrisonRepairOwner.data()};

// Experimental unit proxy control stays inside local selection/action input
// and the caller-side construction of native battlefield events. None of
// these hooks replaces HouseClass::IsControlledByCurrentPlayer globally or
// writes HouseClass::CurrentPlayer.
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

// UnitClass overrides both object and cell action resolution. These calls are
// additional source-owner control checks performed before or around the
// shared TechnoClass resolver. In particular, 0x007404BF otherwise returns
// Action::None before a foreign vehicle can reach the native Move path.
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

// Sidebar enumeration/status and cameo-removal validation calls to
// HouseClass::CanBuild. The final call is ObjectTypeClass::FindFactory's
// requireCanBuild check; its callback only bypasses the check in singleplayer.
// Hook the call sites, not CanBuild itself, so Ares and AI callers remain
// untouched.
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
// SidebarClass::RecheckCameos calls StripClass::RecheckCameos once for each
// tab. The call wrapper records the native refresh without changing its
// return value.
inline constexpr std::array<uint8_t, 5> kBytesLocalTechRecheckCameos = {
    0xE8, 0xC8, 0x28, 0x00, 0x00};
// Every StripClass::RecheckCameos rejection converges here before the native
// Abandon/removal block. Hook the complete mov/cmp pair so an explicitly
// retained BuildType can take the native keep path without touching its
// CurrentFactory, progress or queue.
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

}  // namespace hook
}  // namespace backend
}  // namespace yrtr
