# RPC System

CryMP `v27` provides a JSON-based server-to-client (and reply-back) Remote Procedure Call system split across:
- **Client runtime hook:** `Pak/CryMP/Scripts/Client.lua` (`HookedStartWorking`)
- **Client RPC handlers:** `Pak/CryMP/Scripts/RPC.lua` (`CreateRPC`)
- **Server-side SafeWriting helper:** `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/RPC.lua`

---

## Wire Protocol

```mermaid
sequenceDiagram
    participant S as Server (SafeWriting RPC.lua)
    participant N as Crysis Net (ClStartWorking)
    participant C as Client (Client.lua + RPC.lua)

    S->>N: ClStartWorking(SafeWriting.ChatEntity.id, "@" + JSON)
    N->>C: HookedStartWorking(self, entityId, workName)
    Note over C: workName starts with "@" -> json.decode(workName:sub(2))
    C->>C: ACTIVE_RPC[method](params, id)
    opt If handler sends a reply
        C->>S: SendChatMessage(ChatToTarget, localId, localId, "!rpc " + JSON)
        S->>S: AddChatCommand("rpc") -> invoke RPC:Await callback
    end
```

- **Downlink (Server → Client):** Reuses `g_gameRules.Client.ClStartWorking`. Any `workName` starting with `@` is intercepted and decoded as JSON `{ "id": number, "method": string, "class": string?, "params": table }`.
- **Uplink (Client → Server):** Replies are sent as chat commands to self (`ChatToTarget`):
  - `!rpc <json>` — Standard RPC reply (`RPC:Reply`), handled by `AddChatCommand("rpc", ...)` in SafeWriting's `RPC.lua`.
  - `!rpcm <json>` — Misc replies (`RPC:MiscReply`), used by `GetObjectPosition`, `IsObjectVisible`, `MakeUsable`.
  - `!rpch <json>` — Hook replies (`RPC:HookReply`), used by `FlyModeHooking`.

> **Important:** `Client.lua`'s `OnUpdate` re-checks `g_gameRules.Client.ClStartWorking ~= HookedStartWorking` every frame so gamerule reloads cannot accidentally unhook RPC.

---

## Server-Side API (`SafeWriting/AdditionalScripts/RPC.lua`)

| Method | Signature | Description |
| :--- | :--- | :--- |
| `RPC:Call` | `(method, params)` or `(class, method, params)` | Broadcasts to **all clients**. Returns handle `{ id, nil, true }`. |
| `RPC:CallOne` | `(player, method, params)` or `(player, class, method, params)` | Sends to **one client** (`player.actor:GetChannel()`). Returns handle `{ id, player, false }`. |
| `RPC:CallOther` | `(player, method, params)` or `(player, class, method, params)` | Broadcasts to **all clients except `player`**. Returns handle `{ id, player, true }`. |
| `RPC:Await` | `(handle, callback, timeoutSeconds)` | Registers `callback(player, params)` for replies to `handle`. Defaults to a `5` second timeout; on timeout, `callback(player, nil)` is called. |
| `RPC:SpawnEntity` | `(params)` | Spawns an entity named `RS#<n>`, records it for late-join streaming, and returns a wrapper with `SetPos`, `SetScale`, `SetAngles`, `GetPos`, `GetScale`, `GetAngles`, `GetName`, `GetBase`, `GetSpawnParams`. |
| `RPC:StreamEntitiesForPlayer` | `(player)` | Called automatically from `UpdatePlayer` (once `player.hwid ~= nil`). Streams up to 16 previously spawned `RPC:SpawnEntity` objects per tick (skips vehicles, weapons, and `Player`). |

### Examples

#### 1. Fire-and-Forget Message to One Player
```lua
RPC:CallOne(player, "BigMessage", {
    text = "Welcome to the server!",
    duration = 4,
    x = 300,
    y = 280,
    color = { 0.2, 1.0, 0.2 },
})
```

#### 2. Request-Response with `RPC:Await`
From `SSMs/SafeWriting/CryMP-Server/ChatCommands/Validation.lua`:
```lua
local handle = RPC:CallOne(player, "UUID", { salt = "check" })
RPC:Await(handle, function(sender, resp)
    if not resp then
        -- Timed out after 5 seconds
        return
    end
    -- resp contains: salt, uuid, static_id, static_proof, locale, timezone, version, latest, codewall
    sender.locale = resp.locale
end, 5)
```

#### 3. Broadcast Material Layers to All Clients
```lua
RPC:Call("ApplyLayers", {
    class = "BasicEntity",
    pattern = "^Crate_",
    layers = { frozen = true, wet = false },
})
```

#### 4. Dynamic Method Invocation on Entities (`EntityCall`) / Globals (`GlobalCall`)
`EntityCall` and `GlobalCall` accept either a single call table or an array of chained calls supporting `returnTo` and `{ ref = "key", member = "field" }` or `{ ent = "EntityName", member = "field" }`:
```lua
RPC:CallOne(player, "EntityCall", {
    { name = "TargetProp", method = "SetScale", params = { 2.0 } },
})
```

---

## Notable Built-In Client RPC Methods (`Pak/CryMP/Scripts/RPC.lua`)

| Category | Methods |
| :--- | :--- |
| **Execution & Auth** | `Execute` (`{ code }` or `{ url }`), `UUID` (`{ salt, validate?, auth? }`), `GetLocale`, `Ping` |
| **Entities & Transforms** | `SpawnEntity`, `RemoveEntity`, `RemoveEntitiesByClass`, `MoveEntity`, `StartMovement`, `StopMovement`, `HideEntity`, `EntityDrawSlot`, `EntityLoadModel`, `SetViewDist`, `AddImpulse`, `Child`, `MakeUsable`, `MakeUnusable` |
| **Characters & Attachments** | `SetPlayerModel`, `PlayerLoadModel`, `SetNanoSuitMode`, `DisableNanoSuit`, `EnableNanoSuit`, `SetCloakType`, `ResetFreeFall`, `CreateBoneAttachment`, `SetBoneAttachment`, `SetAttachmentObject`, `CreateSetAttachmentObject`, `FreeSlot`, `UpdateAmmoCapacity` |
| **Material Layers & Visual FX** | `ApplyLayers`, `SetScreenFx`, `DelScreenFx`, `MakeBloodSplats`, `SpawnParticle`, `LoadParticleEffect`, `LoadMultiplyParticleEffects`, `ParticleMan`, `CreateDecal`, `SetupFog`, `ClearFog`, `SpawnLight`, `CameraShake`, `PlayAnimationEvent`, `ShowDeathFX`, `DrawPersistantDebugArrow` |
| **HUD, Audio & Input** | `BigMessage`, `DrawText`, `ShowWarningMessage`, `BattleLogEvent`, `DamageIndicator`, `ShowHudCenterIconMessage`, `HideHudCenterIconMessage`, `OpenPDA`, `ShowMainMenu`, `ShowInGameMenu`, `ShowHUD`, `HideHUD`, `FixHUD`, `ConsoleShow`, `ConsoleHide`, `ClearConsole`, `DisableSound`, `EnableSound`, `FixSound`, `PlaySound`, `PlaySoundEvent`, `SetMusicTheme`, `SetMusicMood`, `BindCommand`, `ResetBindings` |
| **Game Rules & Misc** | `UpdateBuyLists`, `UpdateVehicleList`, `PauseGame`, `UnpauseGame`, `GetLocalActorPosition`, `GetObjectPosition`, `IsObjectVisible`, `EntityCall`, `GlobalCall`, `FlyModeHooking`, `EnableKeyHooking`, `DisableKeyHooking` |

---

## Security Restrictions & Known `v27` Bugs

### Security Notes
- `GlobalCall` blocks `_G`, `self`, and the following censored methods: `SendChatMessage`, `RenamePlayer`, `ExecuteCommand`, `BrowseURL`, `LoadScript`, `ReloadScript`, `UnloadScript`, `SetTimer`.
- **However**, `Execute` runs arbitrary Lua code (`loadstring`/`load`) directly from `params.code` or fetched via HTTP from `params.url` (note: only `http://` and `https://` URLs with `[a-zA-Z0-9_.]+` hostnames match). Servers should treat `Execute` as powerful/trusted and never forward untrusted player input into it.

### Known Bugs in `v27`
- **`StartMovement`:** Computes `params.speed = len / params.duration` / `params.duration = len / params.speed` where `len` is undefined — always pass **both** `speed` and `duration`, or interpolate via your own update logic.
- **`MakeUsable`:** Inside `UpdateIsUsable`, it calls `Self:GetWorldPos()` instead of `ent:GetWorldPos()`, and inside `UpdateOnUsed`, it references `id` which is not a parameter of `MakeUsable(p)`.
- **`AddInfoMessage`:** Logs `entity:GetName()` where `entity` is undefined.
- **`FlyModeHooking`:** Calls `Self:UseEntity(...)` instead of `self:UseEntity(...)` inside the hooked `OnAction`.
- **`Client.lua` `CallHooks`:** Calls `pcall(v, dt)` without accepting `dt` in `CallHooks(name, ...)`, so `AddHook("OnUpdate", fn)` receives `nil` for `dt`.
- **`RPC:Call` payload size:** Because payloads travel through `ClStartWorking` string parameters, keep JSON messages compact and batch carefully.
- **`Client.lua` `HookedStartWorking` class dispatch:** `if what.class then method = ACTIVE_RPC[what.class].method` looks up literal key `"method"` rather than `what.method`, so avoid relying on `class`-scoped RPC calls in `v27`.
