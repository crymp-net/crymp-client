# SafeWriting SSM & Server CVars

In CryMP `v27`, **SafeWriting** (v3.0.0 integration) is compiled directly into the dedicated server executable behind the `ISSM` interface (`Code/CryMP/Server/SSM.h`) and selected by default via `-ssm SafeWriting`.

---

## `ISSM` Interface (`Code/CryMP/Server/SSM.h`)

To support custom C++ Server-Side Mods, `Server::Init` installs an `ISSM*` on `CGame`. The engine calls:

| Method | Purpose |
| :--- | :--- |
| `OnGameRulesLoad(IGameRules*)` | Locates and executes `SafeWritingGameRules.lua` (sets global `SAFEWRITING_ROOTDIR`). |
| `OnGameRulesUnload(IGameRules*)` | Called on game rules teardown (no-op in `CSafeWriting`). |
| `Update(float dt)` | Calls Lua global `SafeWriting_OnUpdate(dt)`. |
| `OnClientConnect(IGameRules*, int channelId, bool isReset)` | Extracts player IP/hostname/profileId and invokes `g_gameRules:GatherClientData(channelId, hostName, profileId, ip)`. |
| `OnChatMessage(...)` | Calls `g_gameRules:OnChatMessage(type, sourceId, targetId, msg)`; returning a string rewrites the message, returning `nil`/`false` blocks it. |
| `OnPlayerRename(...)` | Calls `g_gameRules:OnPlayerRename(actorId, name)`; returning a string rewrites the name, returning `nil`/`false` blocks it. |
| `IsRMILegitimate(INetChannel*, EntityId sourceId)` | Verifies that the sending channel owns `sourceId` (enforced in `GameRulesClientServer.cpp`). |
| `IsHitRMILegitimate(INetChannel*, EntityId sourceId, EntityId weaponId)` | Same as `IsRMILegitimate`, except it **allows** hits when `weaponId` is not an `AACannon` (stationary/turret edge case). |
| `CanReceiveChatMessage(...)` | Filters chat delivery (returns `true` in `CSafeWriting`). |

### SafeWriting Search Paths

On first `OnGameRulesLoad`, `CSafeWriting` searches in order:
1. `<root>/SafeWriting/SafeWritingGameRules.lua`
2. `<root>/../SafeWriting/SafeWritingGameRules.lua`
3. `<root>/../Mods/SafeWriting/Game/Scripts/ModFiles/SafeWritingGameRules.lua`
4. `<root>/../Mods/SafeWriting/Files/SafeWritingGameRules.lua`

### Server CLI Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `-pak <path>` | *(none)* | Loads a server PAK at startup via `CryPak::LoadServerPak` and resets `GameObjectSystem`. |
| `-ssm <name>` | `SafeWriting` | Selects the SSM implementation (only `SafeWriting` is recognized in `v27`). |

### `DLLAPI` Plugin Bridge (`Code/CryMP/Server/SafeWriting/API.h` & `APIImpl.cpp`)

SafeWriting still exposes a lightweight `DLLAPI` Lua table for native C++ plugins:
- `DLLAPI.LoadDLL(path)` — Calls `LoadLibraryA(path)` and invokes exported `Init(SafeWritingAPI*)`.
- `DLLAPI.RunFunc(name)` — Calls a function previously registered via `SafeWritingAPI::RegisterLuaFunc`.
- `DLLAPI.Is64Bit()` — Returns `true` on 64-bit builds.

---

## Client Authentication Handshake (`!validate` + `UUID`)

1. On startup, `Pak/CryMP/Scripts/Client.lua` requests a **static profile** from `<master>/api/id?export=json` (or logs into a real account via `login` / `simple_login` / `secu_login`).
2. When entering a multiplayer server (`OnBecomeLocalActor` and `ClSetupPlayer`), the client sends:
   ```text
   !validate <profileId> <token> <displayName>
   ```
   as a `ChatToTarget` message to itself.
3. SafeWriting's `ChatCommands/Validation.lua` catches `!validate`, validates the profile against `/api/validate.php?prof=...&uid=...`, and triggers `RPC:CallOne(player, "UUID", { salt = "check" })` to collect `hwid`, `locale`, `timezone`, and client version before calling `CheckPlayer(player)`.

---

## New Server & Client CVars (`Code/CryGame/GameCVars.cpp`)

`GameCVars.cpp` adds two groups of CryMP CVars. Note that **`OPTIONAL_SYNC` is `0` in `v27`**, meaning CVars registered with `OPTIONAL_SYNC` are server-configurable (reset on client disconnect/reconnect by `ServerConnector::ResetCVars()`), whereas `VF_NOT_NET_SYNCED` CVars are purely local.

### Server-Configurable Gameplay CVars (`OPTIONAL_SYNC`)

| CVar | Default | Description |
| :--- | :--- | :--- |
| `mp_crymp` | `0` | High-precision look direction serialization |
| `mp_circleJump` | `0.0` | Enable circle jumping as in build 5767 |
| `mp_wallJump` | `1.0` | WallJump multiplier |
| `mp_strafeJump` | `1` | Enable/disable strafe jumping |
| `mp_flyMode` | `0` | Enable fly mode |
| `mp_pickupObjects` | `0` | Allow picking up and throwing objects in DX10 |
| `mp_pickupVehicles` | `0` | Allow picking up and throwing vehicles (requires `mp_pickupObjects 1`) |
| `mp_pickupMassLimit` | `0.0` | Max object mass allowed (`0` = unlimited) |
| `mp_pickupThrowMult` | `1.0` | Throw multiplier for grabbed objects |
| `mp_pickupMaxVehicleCollisions` | `0` | Max vehicle collisions before throwing held object |
| `mp_weaponsOnBack` | `0` | Attach holstered weapons to player's back (SP-style) |
| `mp_thirdPerson` | `1` | Allow third-person mode (`F1`) |
| `mp_animationGrenadeSwitch` | `0` | Enable FP animations for grenade switching |
| `mp_ragdollUnrestricted` | `1` | Unrestricted ragdolls |
| `mp_killMessages` | `1` | Kill feed messages |
| `mp_rpgMod` | `0` | RPG mod behavior toggle |
| `mp_tiaScoreLimit` | `300` | Team Instant Action score limit (`0` = none) |
| `mp_tiaScoreLead` | `1` | Required lead to win TIA round |
| `mp_aaLockOn` | `0` | Air lock-on for AA Rocket Launcher |
| `mp_C4StrengthThrowMult` | `1.0` | Strength throw multiplier for C4 |
| `mp_netSerializePhysVel` | `0` | Serialize player physics velocity for higher speed accuracy |
| `mp_netSerializeMaxSpeed` | `9.0` | Max serialized character speed |
| `mp_netSerializeHolsteredItems` | `0` | Serialize holstered items |
| `mp_radioTagging` | `0` | Tag positions using radio |
| `mp_healthBars` | `0` | Display remote player health bars (uses entity SSS key `901`) |
| `mp_ogCloakEffect` | `1` | Use original cloak effect |
| `mp_deadPlayersOnMinimap` | `0` | Show dead players on minimap |
| `mp_suitHitReaction` | `0` | Activate NanoHitReaction |
| `mp_chat` | `1` | Chat feature level (`0` old, `1` new w/o server support, `2` partial, `3` full) |
| `mp_fpsLimit` | `0` | Upper FPS cap (`0` = disabled) |
| `mp_soundSpeed` | `0.0` | Speed of sound (`0` = infinite) |
| `mp_cloakVisibility` | `1.0` | Cloak visibility shader parameter (`0.0` least, `1.0` original, `2.0` most) |
| `hud_teamUSAnim` | `"combat_idle_nw_01"` | US 3D team preview idle clip (or comma-separated pool) |
| `hud_teamNKAnim` | `"combat_idle_nw_01"` | NK 3D team preview idle clip (or comma-separated pool) |
| `hud_teamUSHover` | `"combat_weaponPunchIdleUB_nw_01"` | US 3D team preview hover clip (or comma-separated pool) |
| `hud_teamNKHover` | `"combat_weaponPunchIdleUB_nw_01"` | NK 3D team preview hover clip (or comma-separated pool) |

### Local / Unsynced CVars (`VF_NOT_NET_SYNCED`)

`mp_newSpectator` (`1`), `mp_usePostProcessAimDir` (`1`), `mp_messageCenterColor` (`1`), `mp_animationWeaponMult` (`1.5`), `mp_animationWeaponMultSpeed` (`3.0`), `mp_animationModelMult` (`1.0`), `mp_animationModelMultSpeed` (`1.0`), `mp_menuSpeed` (`3.0`), `mp_hitIndicator` (`1`), `mp_chatHighResolution` (`0`), `mp_spectatorSlowMult` (`0.15`), `mp_buyPageKeepTime` (`30`), `mp_attachBoughtEquipment` (`0`), `mp_netAimLerpFactor` (`20.0`), `mp_netAimLerpFactorCrymp` (`42.0`), `mp_explosiveSilhouettes` (`0`), `mp_recycleProjectiles` (`1`), `mp_abandonTime` (`10.0`), `mp_explosiveRemovalTime` (`30.0`), `mp_explosion_mfx` (`1`), `mp_missileApproachSound` (`1`), `mp_language` (`""`), `cl_hud_chat` (`1`), `ads` (`1`), `hud_teamPreview3D` (`1`), `hud_teamPreviewDistance` (`3.5`), `hud_scale` (`1.0`, clamped `0.4–1.2`, adjustable live with `Left Alt + Up/Down/Right`).

Also note: `sv_maxplayers` has its 32-player upper cap removed on CryMP servers (minimum enforced is `2`).

---

## Live 3D Team Selection Previews (`TeamSelectionPreview`)

In multiplayer, `TeamSelectionPreview` (`Code/CryGame/HUD/TeamSelectionPreview.h` / `.cpp`) renders standalone 3D US and NK nanosuit characters (`nanosuit_us_multiplayer.cdf` / `nanosuit_asian_multiplayer.cdf`) inside the team selection screen instead of static Flash animations:

- **Lifecycle:** Preloaded on `Client::OnLoadingComplete`, kept dormant (`Suspend()`) until the team selection menu opens, and cleared on level start/error (`Reset()`). Cached characters survive HUD reloads.
- **Fallback:** Setting `hud_teamPreview3D 0` (or failing to load/validate either character's base idle clip) hides the 3D preview and restores the original Flash `Root.Animation1` / `Root.Animation2` clips.
- **Animation Pools:** `hud_teamUSAnim`, `hud_teamNKAnim`, `hud_teamUSHover`, and `hud_teamNKHover` accept either a single clip name or a **comma-separated list**. Unknown clip names are ignored; empty/invalid pools fall back to `combat_idle_nw_01` (idle) or `combat_weaponPunchIdleUB_nw_01` (hover).
- **Hover Behavior:** Hovering over a team region smoothly blends in a hover animation on layer 2 (avoiding repeating the previous clip when multiple choices exist) and fades `Root.FlagUS._alpha` / `Root.FlagNK._alpha`.
- **Rendering:** Uses independent portrait lighting (key + rim lights, `FOB_NO_FOG`) so previews look consistent regardless of map sunlight or weather, and removes `Bip01` root translation so characters stay planted in frame.
- **Camera Distance:** `hud_teamPreviewDistance` (default `3.5`, clamped `>= 1.0`) controls the camera distance — increase it for wide animations.

### Example (`server.cfg`)

```text
hud_teamUSAnim "combat_idle_nw_01,relaxed_idle_nw_01"
hud_teamNKAnim "combat_idle_nw_01"
hud_teamUSHover "combat_weaponPunchIdleUB_nw_01"
hud_teamNKHover "combat_weaponPunchIdleUB_nw_01"
```
