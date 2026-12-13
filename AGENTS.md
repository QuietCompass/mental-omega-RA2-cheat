# AI coding guide

## Scope

This repository targets exactly Mental Omega 3.3.6 running the English Yuri's
Revenge 1.001 `gamemd.exe` documented in `MENTAL_OMEGA.md`. Preserve the
supported local-assist features and their documented behavior.

## Language boundaries

- Keep the injected backend in C++23/MSVC x86. It depends on YRpp object
  layouts, fixed 32-bit addresses, calling conventions, and MSVC inline
  assembly. A Rust rewrite would add an FFI/assembly boundary without removing
  these risks.
- Keep the desktop shell in Rust/Tauri. Rust owns native configuration,
  shortcuts, logging, and window state.
- Keep DOM and WebSocket session logic in browser-native JavaScript. Do not add
  a frontend framework unless the UI becomes materially more complex.
- PowerShell is the supported Windows build, verification, and deployment
  language. Python is only for dependency bootstrapping.

## Repository map

- `src/backend/features/`: one module per game feature.
- `src/backend/hook/trainer.*`: feature-state coordinator only.
- `src/backend/hook/hook_point.h`: complete supported executable patch catalog.
- `src/backend/hook/memory_api.*`: verified patch install/restore primitive.
- `src/protocol/`: WebSocket model and loopback server.
- `src/frontend/desktop/src/`: feature catalog, WebSocket session, and DOM.
- `src/frontend/desktop/src-tauri/src/`: native desktop responsibilities.
- `scripts/`: reproducible build checks and deployment.
- `docs/ARCHITECTURE.md`: process and module design.
- `MENTAL_OMEGA.md`: reverse-engineering evidence and safety notes.

## Hard invariants

1. Configure C++ as Win32. Never build or inject an x64 backend.
2. Put every fixed executable address and expected instruction sequence in
   `hook_point.h`; do not scatter patch addresses through feature code. A
   verified jump-back or non-hook runtime byte may remain beside the code that
   explains it.
3. Check original bytes before patching. Multi-point features must install and
   restore transactionally.
4. Do not alter `CellClass` visibility, house discovery, scenario actions,
   pathfinding, economy, combat, or other synchronized multiplayer state.
   The sole explicit exception is `features/house_control.*`: it may switch
   the local `HouseClass::CurrentPlayer` pointer for experimental native
   command generation, but must never change unit ownership, human/AI flags,
   missions, production queues, or remote-client memory.
   `features/garrisoned_building_repair.*` may only relax the local repair-mode
   ownership lookup and must leave owner, occupants, health, repair flags,
   economy, and native REPAIR-event processing untouched.
   `features/unit_proxy_control.*` may relax verified local selection/action
   checks and substitute the source owner's ArrayIndex only at native
   battlefield-event creation sites. It must not write CurrentPlayer, Owner,
   missions, health, AI state, production, repair, sell, placement, or
   superweapon state.
   `features/aircraft_recall.*` may enumerate live on-map enemy aircraft plus
   active neutral `AirLift` paradrop transports. It may enqueue native
   `EventType::IDLE` then `EventType::DEPLOY` target events for transports, and
   a native `DEPLOY` target event for other aircraft, always with each
   aircraft owner's ArrayIndex. It must not select objects or write Owner,
   missions, passengers, health, AI state, or locomotor state.
   Faction technology may read the current map's explicit `Owner=` sections
   and the merged runtime `GetOwners()` masks. It must not write type owner
   masks or retain temporary map IDs across scenario lifetimes.
5. Keep protocol numeric IDs stable. Update both `protocol/model.h` and
   `feature_catalog.js`, then run `check_source_contracts.ps1`.
6. Comments on reverse-engineered code must explain evidence, calling
   convention, stack cleanup, and multiplayer-locality. Avoid comments that
   merely restate syntax.
7. Do not restore removed upstream cheats or the embedded HTTP/HTML server.

## Required verification

```powershell
cmake --preset windows-x86
cmake --build --preset release --parallel
.\build\Release\test_json.exe
.\build\Release\test_config.exe .\build\Release
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\check_source_contracts.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\scripts\check_mental_omega_compatibility.ps1 `
  -GameDirectory 'D:\Games\Mental Omega'
```

For desktop changes:

```powershell
cd .\src\frontend\desktop\src-tauri
cargo fmt -- --check
cargo check
cd ..
npx.cmd --yes '@tauri-apps/cli@2' build
```

Deploy configured game copies with `scripts/deploy_mental_omega.ps1`. Both
release scripts auto-detect `Mental Omega` and `Mental Omega safe` under the
current user's Documents directory, or accept explicit `-GameDirectories`
paths.
Running games keep their already-loaded DLL; a staged `.pending` file applies
after exit.
