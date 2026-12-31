# AI Bots

CryMP supports server-driven multiplayer AI bots (`Grunt` entities) synchronized over the network. All AI serialization, navigation, radar, scoreboard, and damage/healthbar extensions are gated behind **`mp_crymp >= 2`** (which is the default; `ServerConnector::ResetCVars()` resets it to `0` when connecting to legacy servers).

> **Note:** `Internals/` (CryEngine 2 and Sandbox source code) is strictly read-only. All AI functionality lives under `Code/`, `Pak/`, and `SSMs/`.

---

## CVars

| CVar | Default | Purpose |
| :--- | :--- | :--- |
| `mp_crymp` | `2` | Must be `>= 2` to enable AI input/health/skin serialization, server AI controller, radar/scoreboard integration, and objective capture. |
| `sv_AISystem` | `0` (engine) | Dedicated servers must set `sv_AISystem 1` at startup so `gEnv->pAISystem` is initialized. |
| `mp_healthBars` | `0` | Must be `1` to display overhead healthbars above player and AI Grunt name tags. |

When `CGame::EnsureAINavigationMesh` runs on a map load (`mp_crymp >= 2` and `sv_AISystem != 0`), it also configures:
- `ai_SteepSlopeUpValue = 0.55`
- `ai_SteepSlopeAcrossValue = 0.45`
- `ai_RadiusForAutoForbidden = 0.8`
- `ai_UpdateAllAlways = 1`

If `<level>/net<mission>.bai` does not exist yet, it automatically runs Sandbox's triangulation pipeline (`FlushSystemNavigation`, `GenerateTriangulation`, `ReconnectAllWaypointNodes`).

---

## Spawning a Bot in Pure CryEngine Lua

On the server (with `mp_crymp >= 2` and `sv_AISystem 1`), you can spawn an AI Grunt using only standard CryEngine / CryAction Lua APIs without any SafeWriting helpers:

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

-- Later, to remove the bot:
-- if bot then System.RemoveEntity(bot.id) end
```

Notes:
- **Spawning outdoors:** If spawning near buildings or interiors, ensure `pos` has clear sky overhead and horizontal clearance around it so the bot doesn't start wedged inside geometry.
- **Friendly fire:** Zero friendly-fire damage between same-team `Grunt` entities is handled in `SafeWritingGameRules.lua`; if you run without SafeWriting, replicate that check in your own `Server.OnHit`.
- **Objective capture:** PowerStruggle objective capture for Grunts is currently driven by SafeWriting's `UpdateAIObjectiveCapture` (and `LevelDesigner.lua` for LD bunkers).
- **Network replication:** Setting `properties.fileModel` before spawn replicates to all clients via `CActor::GetSpawnInfo()` / `SerializeSpawnInfo()`. `SetTeam` replicates team ownership via `NetSetTeamId`.

---

## SafeWriting Settings & Commands

Configured in `SSMs/SafeWriting/CryMP-Server/Settings/Settings.lua`:

```lua
FillWithAI = false, -- fills empty slots with AI bots (requires mp_crymp 2 and sv_AISystem 1)
AISkins = {
    [1] = { "Objects/Characters/Human/Asian/NK_Soldier/nk_soldier_jungle_cover_light_01.cdf" };
    [2] = { "Objects/Characters/Human/US/Marine/marine_caucasian_05.cdf" };
},
```

- **Names:** `SafeWriting:SpawnAIBot` picks a random unused name from `SafeWriting.Settings.PlayerNames` (the same pool used for Nomad players), checking both `GetPlayerByName` and `System.GetEntityByName` to avoid collisions. Falls back to `AI_Grunt_<counter>` if exhausted.
- **Skins:** Picks a random `.cdf` from `AISkins[teamId]` and assigns `properties.fileModel`. `CActor::GetSpawnInfo()` / `SerializeSpawnInfo()` replicate the model to all clients (including late-joiners), and `CActor::CacheFileModels()` preserves it during client `PostInit`.
- **Weapons:** Gives and selects `FY71` (team 1 / NK) or `SCAR` (team 2 / US).
- **Chat command:** `!ai` (in `SSMs/SafeWriting/CryMP-Server/ChatCommands/ChatCommands.lua`) spawns a Grunt in front of the caller:
  - `!ai 1` — spawns on team 1 (NK)
  - `!ai 2` — spawns on team 2 (US)

### Auto-Fill & Team Cap (`FillWithAI`)

Handled by `SafeWriting:UpdateFillWithAI(mapChanged)` (runs every `1.0s` from `OnTimerTick`):

- Each team's bot cap is **50% of team capacity**: `maxBots = math.floor(teamCap * 0.5)`.
- Target bot count shrinks 1-for-1 as real players join:
  ```lua
  targetBots = math.max(0, maxBots - realCounts[teamId])
  ```
  Example with `sv_maxplayers = 32` (`teamCap = 16`, `maxBots = 8`):
  - `0` real players → `8` bots per team
  - `1` real player joins → `7` bots (`1` removed immediately, preferring dead bots)
  - `8+` real players → `0` bots
  - Real player leaves or switches teams → bot is spawned back on the next tick
- Non-team modes apply the same rule across `sv_maxplayers`: `targetBots = math.max(0, math.floor(maxPlayers * 0.5) - realCount)`.
- Dead bots stay as ragdolls and are **revived in place** (instead of being removed and respawned) via `SafeWriting:ReviveAIBot` → `g_gameRules.game:RevivePlayer` on the PowerStruggle revive cycle (`GetRemainingReviveCycleTime() <= 1.0` after at least `2.5s` dead, or `4.0s` in other modes). This preserves each bot's name, skin, entity ID, and scoreboard K/D while respawning it outdoors at a random team-owned bunker/factory or base (`FindAISpawnPos`).
- Setting `FillWithAI = false` at runtime removes all managed bots.

---

## Behavior & Squads

Implemented in `CPlayer::UpdateServerAI` (`Code/CryGame/Actors/Player/Player.cpp`):

- **3-man squads (`kMaxAISquadSize = 3`):** Bots on a team join the smallest existing squad with room or create a new one as leader. Dead, removed, or team-switched bots are pruned automatically, promoting the next member to leader. Squad state resets on level change.
- **Roles (`Capture` / `Offensive`):**
  - Squads never defend; they balance between capturing uncaptured/enemy objectives (`eSR_Capture`) and pushing enemies & enemy-owned objectives (`eSR_Offensive`, `-120` bonus for enemy-owned objectives, closer `14m` engage range vs. `22m`).
  - Friendly squads penalize objectives targeted by other friendly squads (`+400`) and prioritize `Factory` (`-80`).
  - Orders re-evaluate immediately when an objective is captured or after a staggered `22–31s` timer.
- **Approach friendly player:** If any squad member sees a living, visible, same-team real player within **`25m`**, the squad sets an approach goal **`20m`** toward that player (`SAISquad::followGoalPos`, clamped to stay at least `1.8m` away), walking with spread formation offsets before resuming capturing/offense (with a `10s` cooldown and `12s` safety timeout).
- **Minimum `1.5m` spacing:** Squad formation slots keep bots spaced `>= 2.0m` apart (`backOff = 2.0m`, `sideOff = ±1.8m` behind squad leader; `±2.0m` around a player-approach goal), wingmen rejoin when `> 16m` from the leader, and an active actor-separation pass keeps every Grunt at least **`1.5m`** from all other living bots and players.
- **No vehicles:** AI Grunts never search for or board vehicles. `CActor::LinkToVehicle` refuses non-zero vehicle links for non-players (`mp_crymp >= 2`), and `UpdateServerAI` immediately ejects a Grunt if it ever ends up linked to one.
- **Cloak invisibility:** Players in `NANOMODE_CLOAK` are filtered out in `isHostileActor`, so Grunts cannot acquire them, immediately drop lock if they cloak, and cannot track them as `nearestEnemyPos`.

---

## Navigation & Hazard Avoidance

- **Receding-horizon 2D A\* (`BuildLocalAIPath`):** `cellSize = 3.5m`, `kRadius = 22`, up to `480` expansions. Checks terrain slope, water depth, and multi-height (`+0.35m`, `+0.65m`, `+1.15m`, `+1.65m`) plus shoulder-width rays.
- **Player collision raycasts:** Uses `(geom_colltype_player << rwi_colltype_bit) | rwi_stop_at_pierceable | rwi_ignore_noncolliding` so foliage, triggers, and ray-only proxies do not cause false wall deflections.
- **Wall-normal sliding & escape:** `SteerAroundObstaclesAndSlopes` slides along the wall tangent pushed off the wall normal, checks tighter clearance (`1.5m`) in corners, and fans out up to `150°`. If A\* returns empty (start-node shoulder margin relaxed to `0.15m`) or a bot moves `< 0.7m` in `0.85s`, `FindClearestEscapeDir` picks the longest open ray across 360° and walks out for `~1.0–1.1s` before replanning.
- **Enemy AutoTurret avoidance:** `RefreshTurretHazards` caches active, non-destroyed `AutoTurret` and `AutoTurretAA` entities every `1.0s` (reading `Properties.GunTurret.MGRange` / `RocketRange` + margin, defaulting to `55m` / `42m`). Enemy turret zones add a soft A\* cost penalty (`+28` / `+65`), a `+120` objective selection penalty, and active repulsion steering (`ApplyTurretAvoidance`).
- **Same-team turrets:** `CGunTurret::IsTargetHostile` ignores same-team Grunts in multiplayer regardless of `species`.

---

## Combat, Objectives & Rules

- **Network sync:** `CPlayer::Update` creates `CNetPlayerInput` on remote clients for non-players; the server calls `BuildAISerializedInput` / `NetSerialize` and marks `IPlayerInput::INPUT_ASPECT` dirty. `WeaponClientServer.cpp` broadcasts AI weapon events with `eRMI_ToRemoteClients`.
- **Damage & crashes:**
  - `SafeWritingGameRules.lua` overrides `GetDamageTable` to `self.DamagePlayerToPlayer`, sets `hit.damage = 0` (early return) when a `Grunt` shoots a same-team `Grunt`, and fires the `OnAIKill` SafeWriting plugin event (`MakePluginEvent("OnAIKill", hit)`) whenever a `Grunt` is killed (by a player, another AI bot, or any other damage source).
  - `InstantAction.lua` aliases `DamagePlayerToAI`, `DamageAIToPlayer`, and `DamageAIToAI` to `DamagePlayerToPlayer`.
  - `ShotValidator.cpp` bypasses validation for `channelId == 0` and guards `m_pendinghits.end()`.
  - `PlayerMovement.cpp` guards `pSuit` before `pSuit->GetMode()`.
- **Objective capturing:** Because stock `Factory.lua` / `SpawnGroup.lua` in `GameData.pak` only check `actor:IsPlayer()`, `SafeWriting:UpdateAIObjectiveCapture` scans capturable `Factory` and `SpawnGroup` entities every `0.25s`, skipping default HQs, vehicles, `bCapturable == 0`, and LD bunkers. Leaves player-only captures untouched; when Grunts are inside, handles uncapture/capture/contested states and invokes `ClStart*` / `ClStep*` / `ClCancel*` / `ClCapture` / `ClUncapture` RMIs and `g_gameRules.Server:On*` callbacks. `LevelDesigner.lua` also includes alive `Grunt` entities in LD bunker capture scans (guarding `GivePoints` with `v.host`).
- **Team / species isolation:** `CGameRules::SetTeam` and `ClSetTeam` keep Grunts in `m_entityteams` (for team checks and replication) while excluding `channelId == 0` from `m_channelteams` / `m_playerteams`. `SyncAITeamSpecies` keeps `AIPARAM_SPECIES` aligned with team ID.
- **Channel `0` RMI guards:** `PowerStruggle.lua` guards `ClReviveCycle`, `ClEnterBuyZone`, `ClEnterServiceZone`, and `OnTeamKill` against `channelId <= 0`.

---

## HUD, Healthbars, Radar & Scoreboard

- **Healthbars:** `CPlayer::NetSerialize` (`ASPECT_HEALTH`) serializes uncompressed `aiHealth` and `aiMaxHealth` for non-players (`mp_crymp >= 2`). `CActor::SetMaxHealth` marks `eEA_GameServerStatic` dirty. `CHealthManager::GetHealth` returns `pActor->GetHealth()` directly for non-players. `CHUDTagNames::NeedsHealthBar` always shows healthbars for living AI Grunts when `mp_healthBars 1` is enabled (and guards `maxArmor > 0` / `maxHealth > 0`).
- **Radar & minimap:** `CHUDRadar::UpdateRadarEntities` adds living same-team non-player actors to `m_teamMates` (with `!mate` guarding AI hostility checks) so friendly Grunts appear on both the corner radar and PDA minimap.
- **Scoreboard & K/D:** `CHUDScore::Render` includes Grunts (`mp_crymp >= 2`) with `strRank = "AI"` and `m_currentRank = 0`. `InstantAction:ProcessScores`, `TeamInstantAction:ProcessScores`, and `TeamInstantAction:IsTeamKill` award kills, deaths, teamkills, and team score for Grunts (while keeping PowerStruggle PP/CP player-only).

---

## Key Files

| File | Role |
| :--- | :--- |
| `Code/CryGame/Actors/Player/Player.h` / `.cpp` | Server AI loop, input serialization, squads, A\*, wall escape, turret avoidance, uncompressed `aiHealth`/`aiMaxHealth` |
| `Code/CryGame/Actors/Actor.cpp` | `LinkToVehicle` AI block, `SetMaxHealth` sync, `fileModel` spawn replication |
| `Code/CryGame/Actors/Player/PlayerMovement.cpp` | `CNanoSuit` null guard |
| `Code/CryGame/Game.h` / `.cpp`, `Code/CryMP/Server/Server.h` / `.cpp`, `Code/CryMP/Client/Client.cpp` | Automatic AI navmesh check/generation on level load |
| `Code/CryGame/GameCVars.cpp` | `mp_crymp` default set to `2` |
| `Code/CryGame/GameRules.h` / `.cpp`, `GameRulesClientServer.cpp` | Team/species sync and `channelId == 0` separation |
| `Code/CryGame/Items/Weapons/GunTurret.cpp` | Same-team Grunt immunity for `AutoTurret` / `AutoTurretAA` |
| `Code/CryGame/Items/Weapons/WeaponClientServer.cpp` | Remote client weapon RMI broadcasts for AI |
| `Code/CryGame/ShotValidator.cpp` | AI hit validation bypass and iterator guards |
| `Code/CryGame/HUD/HUDRadar.cpp` | Friendly Grunts on radar & minimap |
| `Code/CryGame/HUD/HUDScore.cpp` | Grunts in scoreboard with rank `"AI"` |
| `Code/CryGame/HUD/HUDTagNames.cpp`, `Code/CryMP/Client/HealthManager.cpp` | AI Grunt overhead healthbars |
| `Pak/CryMP/Scripts/GameRules/InstantAction.lua`, `TeamInstantAction.lua`, `PowerStruggle.lua` | AI damage tables, K/D/teamkill scoring, channel `0` RMI guards |
| `SSMs/SafeWriting/CryMP-Server/Settings/Settings.lua` | `FillWithAI` and `AISkins` configuration |
| `SSMs/SafeWriting/CryMP-Server/ChatCommands/ChatCommands.lua` | `!ai [1|2]` spawn command |
| `SSMs/SafeWriting/CryMP-Server/SafeWriting/SafeWritingGameRules.lua` | Damage table fallback and `0` friendly fire between same-team Grunts |
| `SSMs/SafeWriting/CryMP-Server/SafeWriting/SafeWritingMain.lua` | Outdoor spawning, Nomad names, `AISkins`, `UpdateFillWithAI`, `UpdateAIObjectiveCapture` |
| `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/LevelDesigner.lua` | LD bunker capture support for Grunts |
