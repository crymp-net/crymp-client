# AI Bots

CryMP supports server-driven multiplayer AI bots (`Grunt` entities) split cleanly between a **thin C++ sync/physics layer** and a **reload-safe Lua plugin (`BAI.lua`)**.

All AI networking, navmesh, radar, scoreboard, healthbar, and scoring features are gated behind **`mp_ai >= 1`** (defaults to **`1` on server**, **`0` on client**, synced with `OPTIONAL_SYNC`, and reset to **`0` on disconnect** in `ServerConnector::ResetCVars()`).

> **Note:** `Internals/` (CryEngine 2 and Sandbox source code) is strictly read-only. All AI functionality lives under `Code/`, `Pak/`, and `SSMs/`.

---

## Architecture

| Layer | Location | Responsibility |
| :--- | :--- | :--- |
| **C++ Sync & Helpers** | `Code/CryGame/`, `Code/CryMP/` | Network serialization (`INPUT_ASPECT`, uncompressed `aiHealth`/`aiMaxHealth`, `fileModel` in spawn info, weapon RMIs), thin `SetAIControl` executor, vehicle blocking, `EnsureAINavigationMesh`, radar/minimap/scoreboard/healthbar UI, and physics/pathfinding helpers exposed on `actor`. |
| **Lua Brain (`BAI` plugin)** | `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/BAI.lua` | Reload-safe SafeWriting plugin containing **all** bot planning, 3-man squad coordination, role rotation, friendly-player approach, target scanning (cloak filtering), burst-fire timing, separation/stuck recovery, `FillWithAI`, revive cycle, outdoor spawning, Nomad naming, `AISkins`, and PowerStruggle objective capturing. |

---

## CVars

| CVar | Default | Purpose |
| :--- | :--- | :--- |
| `mp_ai` | `1` (server) / `0` (client) | Master switch for multiplayer AI bots (`0` = disabled, `>= 1` = enabled). Resets to `0` on disconnect. |
| `mp_aiMaxSteepAngle` | `20.0` | Maximum walkable slope angle in degrees (converted via `tan(angle)`) used for `ai_SteepSlopeUpValue`/`ai_SteepSlopeAcrossValue` during navmesh generation and for live A\* pathfinding/steering. |
| `mp_crymp` | `0` | Independent high-precision look direction serialization (`0`/`1`). |
| `sv_AISystem` | `0` (engine) | Dedicated servers must set `sv_AISystem 1` at startup so `gEnv->pAISystem` is initialized. |
| `mp_healthBars` | `0` | Set to `1` to display overhead healthbars above player and AI Grunt name tags. |

When `CGame::EnsureAINavigationMesh` runs on a map load (`mp_ai >= 1` and `sv_AISystem != 0`), it configures:
- `ai_SteepSlopeUpValue = tan(clamp(mp_aiMaxSteepAngle, 1, 85))` (`~0.364` at default `20.0°`)
- `ai_SteepSlopeAcrossValue = tan(min(mp_aiMaxSteepAngle + 5, 85))` (`~0.466` at default `20.0°`)
- `ai_RadiusForAutoForbidden = 0.8`
- `ai_UpdateAllAlways = 1`

If `<level>/net<mission>.bai` does not exist yet, it automatically runs Sandbox's triangulation pipeline (`FlushSystemNavigation`, `GenerateTriangulation`, `ReconnectAllWaypointNodes`).

---

## C++ ScriptBind Helpers (`actor:...`)

Exposed in `Code/CryGame/Actors/ScriptBind_Actor.cpp` (server-only, backed by `CPlayer` in `Player.cpp`):

| Method | Signature | Description |
| :--- | :--- | :--- |
| `SetAIControl` | `(moveDir, lookPos, aimPos, firePos, hasFireTarget, wantFire, wantSprint, wantJump)` | Pushes desired movement/look/aim/fire state to the C++ executor (`UpdateServerAI`). |
| `ClearAIControl` | `()` | Clears active AI control and stops movement/firing. |
| `FindAIPath` | `(goalPos, teamId [, roadSpeed [, isVehicle]])` → `{ {x,y,z}, ... }` | Receding-horizon 2D A\* using terrain slope, water, player-collision raycasts, physical tunnel/bridge floor probing, enemy AutoTurret soft penalties, and speed-weighted roads at any distance (normal paths = speed `1`; roads/tunnels/bridges = `roadSpeed` on foot [default `3`] or `roadSpeedVehicles` in vehicles [default `10`]). Reconstructs tunnel floors from `roundtunnel` brushes (bbox center below terrain) and bridge decks from `bridge` brushes (bbox center `>= 1.5m` above terrain). When inside a tunnel (`pos.z < terrainElevation - 0.5`), strictly constrains navigation to the road/tunnel floor network. |
| `SteerAI` | `(desiredDir, preferSign, probeDist)` → `steerDir, blocked, wallNormal` | Multi-height obstacle & slope steering with wall-normal tangent sliding and corner fallback (uses linked vehicle bounds/physics when driving). |
| `FindAIEscapeDir` | `(preferredDir, preferSign)` → `escapeDir` | Picks the longest clear ray across 12 directions (360°), biased toward `preferredDir`. |
| `ApplyAITurretAvoidance` | `(moveDir, teamId)` → `adjustedDir` | Actively pushes bots away from cached enemy `AutoTurret` / `AutoTurretAA` kill zones. |
| `IsPointGuardedByEnemyTurret` | `(pos, teamId)` → `bool` | Returns `true` if `pos` is inside an active enemy turret's hazard radius. |
| `HasAILOS` | `(targetPos, maxDist, targetId)` → `bool` | Fast physics raycast line-of-sight check skipping self and `targetId`. |
| `SetAIAllowVehicles` | `(allow)` | Server-side gate controlling whether this AI actor may enter/link to vehicles (synced from `BAI.config.driveVehicles`). |
| `EnterAIVehicle` | `(vehicleId, driverOnly)` → `bool` | Enters an unlocked driver seat (or passenger seat when `driverOnly == false`) on a usable, unlocked, same/neutral-team land/amphibious vehicle and starts the engine. |
| `ExitAIVehicle` | `(force)` → `bool` | Exits the bot's current vehicle seat and clears driving state. |
| `SetAIDriveControl` | `(targetPos, desiredSpeed, wantExit)` | Sends target world position and desired speed (negative reverses) to `IVehicleMovement::RequestMovement` inside `UpdateServerAI`. |
| `GetAIVehicleInfo` | `(vehicleId)` → `{ isLand, isDestroyed, isFlipped, isLocked, teamId, driverId, hasFreeDriverSeat, hasFreePassengerSeat, speed } \| nil` | Queries live vehicle type, status, owner lock, team, driver entity handle (`nil` if empty), seat availability, and speed. |

---

## Spawning a Bot in Pure CryEngine Lua

On the server (with `mp_ai >= 1` and `sv_AISystem 1`), you can spawn an AI Grunt using only standard CryEngine / CryAction Lua APIs without any SafeWriting helpers:

```lua
--- Spawn an AI Grunt on the given team (1 = NK, 2 = US, 0 = none).
-- @param teamId number Team ID (1, 2, or 0)
-- @param pos table World position { x = ..., y = ..., z = ... }
-- @param dir table|nil Optional facing direction { x = ..., y = ..., z = ... }
-- @param name string|nil Optional entity name (shown on HUD/scoreboard)
-- @param model string|nil Optional .cdf skin path (replicated to clients)
-- @return table|nil Spawned Grunt entity
function SpawnAIGrunt(teamId, pos, dir, name, model)
    local props = {
        equip_EquipmentPack = "NK_Rifle",
        bAutoGenAIHidePts = 0,
    }
    if model then
        props.fileModel = model
    end

    local orientation = dir
        and { x = -dir.x, y = -dir.y, z = 0 }
        or  { x = 0, y = 1, z = 0 }

    local bot = System.SpawnEntity({
        class = "Grunt",
        position = pos,
        orientation = orientation,
        name = name or "AI_Grunt",
        properties = props,
    })
    if not bot then
        return nil
    end

    -- Give and select a primary weapon
    local weaponClass = (teamId == 2) and "SCAR" or "FY71"
    ItemSystem.GiveItem(weaponClass, bot.id, false)
    if bot.actor and bot.actor.SelectItemByName then
        bot.actor:SelectItemByName(weaponClass)
    end

    -- Enable AI on the entity
    if bot.TriggerEvent then
        bot:TriggerEvent(AIEVENT_ENABLE)
    end

    -- Assign team and sync AI species (keeps friendly turrets/AI aligned)
    if teamId == 1 or teamId == 2 then
        g_gameRules.game:SetTeam(teamId, bot.id)
        if AI and AI.ChangeParameter then
            AI.ChangeParameter(bot.id, AIPARAM_SPECIES, teamId)
        end
    end

    return bot
end

-- Example: spawn a US bot with a custom skin 5m ahead of a player
local pos = player:GetWorldPos()
local dir = player:GetDirectionVector(1)
pos.x = pos.x + dir.x * 5.0
pos.y = pos.y + dir.y * 5.0

local bot = SpawnAIGrunt(
    2,
    pos,
    dir,
    "Neon",
    "Objects/Characters/Human/US/Marine/marine_caucasian_05.cdf"
)

-- Optional: drive the bot manually via C++ executor helpers:
-- bot.actor:SetAIControl(moveDir, lookPos, aimPos, firePos, hasFireTarget, wantFire, wantSprint, wantJump)
-- bot.actor:ClearAIControl()

-- Later, to remove the bot:
-- if bot then System.RemoveEntity(bot.id) end
```

Notes:
- When `BAI.lua` is loaded on SafeWriting, it automatically picks up and drives all spawned `Grunt` entities on every tick.
- Setting `properties.fileModel` before spawn replicates to all clients via `CActor::GetSpawnInfo()` / `SerializeSpawnInfo()`. `SetTeam` replicates team ownership via `NetSetTeamId`.
- Zero friendly fire between same-team `Grunt` entities is enforced in `SafeWritingGameRules.lua`; if you run without SafeWriting, replicate that check in your own `Server.OnHit`.

---

## `BAI.lua` SafeWriting Plugin

Located at `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/BAI.lua`.

### Reload-Safe Structure

- Uses `BAI = BAI or {}` so runtime state (`managedBots`, `botState`, `squads`, `nextSquadId`, `captureState`, `spawnCounter`, `lastFillTick`, `lastCaptureTime`, `lastLevelName`) **survives script reloads**.
- `BAI.config = { ... }` and all `function BAI:...()` methods are refreshed on every reload.
- Registers once via `LoadPlugin(BAI)`; on subsequent reloads it updates function references inside `SafeWriting.FuncContainer.Funcs` in-place so `OnTimerTick` is never duplicated.

### Settings & Commands

Configured in `SSMs/SafeWriting/CryMP-Server/Settings/Settings.lua`:

```lua
FillWithAI = false, -- fills empty slots with AI bots (requires mp_ai 1 and sv_AISystem 1)
AISkins = {
    [1] = { "Objects/Characters/Human/Asian/NK_Soldier/nk_soldier_jungle_cover_light_01.cdf" };
    [2] = { "Objects/Characters/Human/US/Marine/marine_caucasian_05.cdf" };
},
```

- **Names:** Picks a random unused name from `SafeWriting.Settings.PlayerNames` (Nomad pool), checking both `GetPlayerByName` and `System.GetEntityByName`. Falls back to `AI_Grunt_<counter>`.
- **Skins:** Picks a random `.cdf` from `SafeWriting.Settings.AISkins[teamId]` (falling back to `BAI.config.defaultSkins[teamId]`).
- **Weapons:** Gives and selects `FY71` (team 1 / NK) or `SCAR` (team 2 / US).
- **Chat command:** `!ai [1|2]` in `ChatCommands.lua` calls `BAI:SpawnBot(teamId, pos, dir)`.

### Auto-Fill, Team Cap & Revive Cycle

Handled by `BAI:UpdateFillWithAI()` (every `1.0s`):

- Each team's bot cap is **50% of team capacity**: `maxBots = math.floor(teamCap * 0.5)`.
- Every real player on the team reduces the bot count 1-for-1 (and adds back when leaving or switching teams):
  ```lua
  targetBots = math.max(0, maxBots - realCounts[teamId])
  ```
  Example with `sv_maxplayers = 32` (`teamCap = 16`, `maxBots = 8`): `0` players → `8` bots, `1` player → `7` bots, `8+` players → `0` bots.
- Dead bots are **revived in place** via `BAI:ReviveBot` → `g_gameRules.game:RevivePlayer` on the PowerStruggle revive cycle (`GetRemainingReviveCycleTime() <= 1.0` after `>= 2.5s` dead, or `4.0s` in other modes), preserving name, skin, entity ID, and scoreboard K/D.
- Setting `FillWithAI = false` or `mp_ai 0` removes all managed bots.

---

## Squads, Behavior & Combat

- **3-man squads (`maxSquadSize = 3`):** Bots join the smallest squad with room or create a new one as leader. Dead, removed, or team-switched bots are pruned automatically.
- **Roles (`capture` / `offensive`, team modes):** Never defend. Balance between capturing uncaptured/enemy objectives and pushing enemies & enemy-owned objectives (`-120` bonus for enemy-owned objectives, `14m` vs. `22m` engage range, `-80` `Factory` bonus, `+120` enemy AutoTurret penalty, `+400` spread penalty). **At most `2` squads (`maxSquadsPerObjective = 2`) may target the same objective**; excess squads switch to `offensive` and hunt enemies directly.
- **`InstantAction` (FFA):** Bots still form cooperating 3-man squads (`teamId = 0`), protect their squadmates (zero same-squad friendly fire), fight all other squads and real players, disable friendly-player approach, and roam randomly from `SpawnGroup` to `SpawnGroup` (falling back to `SpawnLocation` entities if none exist).
- **Approach friendly player:** Spotting a living, visible, same-team real player within **`25m`** (inside `visionFOV` with LOS) for **`BAI.config.followConfirmationTimer`** sequential seconds (default **`5s`**; any break resets the timer) sets a goal **`20m`** toward that player (clamped to stop `>= 1.8m` away), with a `12s` timeout and `10s` cooldown.
- **Minimum `1.5m` spacing:** Formation offsets and an active separation pass keep every Grunt at least **`1.5m`** from all other living bots and players. Wingmen rejoin their leader when `> 16m` away.
- **Vehicles (`BAI.config.driveVehicles`, default `false`):** When `false`, `CActor::LinkToVehicle` blocks server-side vehicle entry and `CPlayer::UpdateServerAI` ejects any linked Grunt. When `true`, bots board nearby usable, unlocked, same-team or neutral land/amphibious vehicles (cars, trucks, tanks; never enemy-team or locked vehicles) only when their goal is farther than `BAI.config.vehicleMinTripDist` (default **`350m`**) and their team is below `BAI.config.maxVehiclesPerTeam` (default **`1`** distinct vehicle occupied/claimed per team; wingmen joining their leader's passenger seats share the same vehicle slot). Bots navigate along road-weighted A\* paths (`roadSpeedVehicles`, default **`10`**), reverse/exit if stuck or flipped/destroyed/submerged, and disembark near objectives (`<= 20m`). Clients always accept server-replicated vehicle links.
- **Road speed weight (`BAI.config.roadSpeed`, default `3`; `BAI.config.roadSpeedVehicles`, default `10`):** In `BuildLocalAIPath`, normal off-road cells have speed `1` (cost `dist / 1`) while road/tunnel/bridge cells have speed `roadSpeed` on foot or `roadSpeedVehicles` when driving (cost `dist / speed`), with an admissible heuristic `h / max(1, speed)`.
- **Vision FOV & cloak invisibility:** Bots only see targets within `BAI.config.visionFOV` (default **`190.0°`** horizontal cone, half-angle `95°`) for both enemy acquisition/tracking and friendly-player spotting, so players can flank or approach from behind without triggering an instant turn. Players in `NANOMODE_CLOAK` remain completely invisible.
- **Same-team turrets:** `CGunTurret::IsTargetHostile` ignores same-team Grunts in multiplayer regardless of `species`.
- **Zero friendly fire & `OnAIKill`:** `SafeWritingGameRules.lua` sets `hit.damage = 0` between same-team Grunts and fires `MakePluginEvent("OnAIKill", hit)` whenever a `Grunt` is killed (including AI-vs-AI kills).
- **Objective capturing:** `BAI:UpdateObjectiveCapture()` integrates directly with Crysis's native `MakeCapturable` system (`Internals/GameRules/PowerStruggleUtils.lua`): it syncs living team Grunts into each objective's `entity.inside` via `OnEnterArea`/`OnLeaveArea` (and sets `ENTITY_FLAG_TRIGGER_AREAS` on spawn), letting native `entity:UpdateCapture` handle `captureTime`, `captureRequirement`, `SetContested`, links, flags, Flash status boards, and alerts symmetrically for any mix of Players and Grunts. `BAI:EnsureGameRulesGuards()` wraps `AwardPPCount`/`AwardCPCount` to skip `channelId <= 0` so Grunts inside `entity.inside` never trigger `ClPP`/`ClRank` channel-0 RMIs. `LevelDesigner.lua` also counts alive `Grunt` entities in LD bunker capture zones.

---

## HUD, Healthbars, Radar & Scoreboard

- **Healthbars:** `CPlayer::NetSerialize` (`ASPECT_HEALTH`) serializes uncompressed `aiHealth` and `aiMaxHealth` (`mp_ai >= 1`). `CActor::SetMaxHealth` marks `eEA_GameServerStatic` dirty. `CHealthManager::GetHealth` returns `pActor->GetHealth()` directly for non-players. `CHUDTagNames::NeedsHealthBar` always shows healthbars for living AI Grunts when `mp_healthBars 1` is enabled.
- **Radar & minimap:** `CHUDRadar::UpdateRadarEntities` adds living same-team non-player actors to `m_teamMates` (with `!mate` guarding AI hostility checks).
- **Scoreboard & K/D:** `CHUDScore::Render` displays Grunts (`mp_ai >= 1`) with rank `"AI"` and `m_currentRank = 0`. `InstantAction.lua` and `TeamInstantAction.lua` award kills, deaths, teamkills, and team score for Grunts (`mp_ai >= 1`).
- **Channel `0` RMI guards:** `PowerStruggle.lua` guards `ClReviveCycle`, `ClEnterBuyZone`, `ClEnterServiceZone`, and `OnTeamKill` against `channelId <= 0`.

---

## Key Files

| File | Role |
| :--- | :--- |
| `Code/CryGame/GameCVars.h` / `.cpp`, `Code/CryMP/Client/ServerConnector.cpp` | `mp_ai` CVar (`1` server / `0` client, reset to `0` on disconnect) |
| `Code/CryGame/Actors/Player/Player.h` / `.cpp` | Network sync, thin `UpdateServerAI` executor, pathfinding/steering/turret/LOS helpers |
| `Code/CryGame/Actors/ScriptBind_Actor.h` / `.cpp` | Lua bindings (`SetAIControl`, `FindAIPath`, `SteerAI`, etc.) |
| `Code/CryGame/Actors/Actor.cpp` | Server-gated `LinkToVehicle` (driven by `driveVehicles`), `SetMaxHealth` sync, `fileModel` spawn replication |
| `Code/CryGame/Actors/Player/PlayerMovement.cpp` | `CNanoSuit` null guard |
| `Code/CryGame/Game.h` / `.cpp`, `Code/CryMP/Server/Server.h` / `.cpp`, `Code/CryMP/Client/Client.cpp` | Automatic AI navmesh check/generation on level load |
| `Code/CryGame/GameRules.h` / `.cpp`, `GameRulesClientServer.cpp` | Team/species sync, `maxHealth` preservation on revive, `channelId == 0` separation |
| `Code/CryGame/Items/Weapons/GunTurret.cpp` | Same-team Grunt immunity for `AutoTurret` / `AutoTurretAA` |
| `Code/CryGame/Items/Weapons/WeaponClientServer.cpp` | Remote client weapon RMI broadcasts for AI |
| `Code/CryGame/ShotValidator.cpp` | AI hit validation bypass and iterator guards |
| `Code/CryGame/HUD/HUDRadar.cpp`, `HUDScore.cpp`, `HUDTagNames.cpp`, `Code/CryMP/Client/HealthManager.cpp` | Radar/minimap, scoreboard (`"AI"` rank), overhead healthbars |
| `Pak/CryMP/Scripts/GameRules/InstantAction.lua`, `TeamInstantAction.lua`, `PowerStruggle.lua` | AI damage tables, K/D/teamkill scoring, channel `0` RMI guards |
| `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/BAI.lua` | Reload-safe SafeWriting AI plugin (all bot planning, squads, fill, revive, capture) |
| `SSMs/SafeWriting/CryMP-Server/Settings/Settings.lua` | `FillWithAI` and `AISkins` configuration |
| `SSMs/SafeWriting/CryMP-Server/ChatCommands/ChatCommands.lua` | `!ai [1|2]` spawn command calling `BAI:SpawnBot` |
| `SSMs/SafeWriting/CryMP-Server/SafeWriting/SafeWritingGameRules.lua` | Damage table fallback, `0` Grunt friendly fire, `OnAIKill` event |
| `SSMs/SafeWriting/CryMP-Server/SafeWriting/SafeWritingMain.lua` | `OnAIKill` event category registration (all bot logic moved to `BAI.lua`) |
| `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/LevelDesigner.lua` | LD bunker capture support for Grunts |
