# CPPAPI Reference (`v27`)

`ScriptBind_CPPAPI` (`Code/CryMP/Common/ScriptBind_CPPAPI.h` / `.cpp`) exposes the global Lua table `CPPAPI` on **both client and dedicated server**, though several methods guard on `gClient` and are effectively client-only.

> **Legacy SafeWriting Mismatch:** Some older code in `SSMs/SafeWriting/CryMP-Server/SafeWriting/SafeWritingMain.lua` references `CPPAPI.LoadSSMScript`, `CPPAPI.LoadScript`, `CPPAPI.FileEncrypt`, and `CPPAPI.SetExplosiveRemovalTime`. **None of these are registered in `v27`'s `ScriptBind_CPPAPI.cpp`.** Always verify against the table below.

---

## Global Constants (Callbacks)

Used with `CPPAPI.SetCallback(callback, handler)`:

- `SCRIPT_CALLBACK_ON_UPDATE` — `fn(deltaTime)`
- `SCRIPT_CALLBACK_ON_DISCONNECT` — `fn(reason, message)`
- `SCRIPT_CALLBACK_ON_SPAWN` — `fn(entityTable)`
- `SCRIPT_CALLBACK_ON_MASTER_RESOLVED` — `fn(true)`
- `SCRIPT_CALLBACK_ON_LOADING_START` — `fn()`
- `SCRIPT_CALLBACK_ON_GAME_RULES_CREATED` — `fn(gameRulesId)`
- `SCRIPT_CALLBACK_ON_BECOME_LOCAL_ACTOR` — `fn(localActorId)`

---

## Registered Functions

### Callbacks, Console & CVars

| Function | Side | Notes |
| :--- | :--- | :--- |
| `CPPAPI.SetCallback(callback, handler)` | Client | One handler per callback slot; returns `false` if already set (cannot be replaced). |
| `CPPAPI.AddCCommand(name, handler)` | Client | Registers a console command (`VF_RESTRICTEDMODE`) passing string args to `handler(...)`. `Client.lua` wraps `System.AddCCommand` to block overriding `login`, `simple_login`, `secu_login`, `auth_login`. |
| `CPPAPI.FSetCVar(cvar, value)` | Both | Force-sets a CVar. On clients, temporarily clears net-sync flags to bypass synced-CVar locks (value resets when the server next changes it). |
| `CPPAPI.GetNumVars()` | Both | Returns total registered console variable count. |
| `CPPAPI.GetVars()` | Both | Returns an array table of all sorted CVar/command names. |

### Networking, HTTP, Crypto & Profiles

| Function | Side | Notes |
| :--- | :--- | :--- |
| `CPPAPI.Request(params, callback)` | Both | Async HTTP/HTTPS via `Executor`. `params = { url, method = "GET", body = "", headers = { ... } }`. Calls `callback(errOrFalse, responseBody, statusCode)`. |
| `CPPAPI.SHA256(text)` | Both | Returns SHA-256 hex digest. |
| `CPPAPI.URLEncode(text)` | Both | URL-encodes a string. |
| `CPPAPI.MakeUUID(salt)` | Both | Returns salted HWID string via `Util::GetHWID(salt)`. |
| `CPPAPI.Random()` | Both | Returns uniform float in `[0, 1]`. |
| `CPPAPI.GetMasters()` | Client | Returns array of configured master server hostnames (empty table on server). |
| `CPPAPI.GetLocaleInformation()` | Both | Returns `(localeString, timezoneBiasMinutes)`. |
| `CPPAPI.HasNetworkConnectivity()` | Both | Proxies `INetwork::HasNetworkConnectivity()`. |
| `CPPAPI.SetProfile(type, profileId, token, playedTime)` | Both | Stores (or clears if empty `id`/`token`) profile info for `type` (e.g., `"real"`, `"static"`). Note: `playedTime` is optional in the `SCRIPT_REG_TEMPLFUNC` string but accepted by the C++ signature. |

### Entities, Materials, Attachments & Effects

| Function | Side | Notes |
| :--- | :--- | :--- |
| `CPPAPI.ApplyMaskOne(entityId, mask, apply)` | Both | Sets or clears material layer bits on one entity's render proxy (`1` frozen, `2` wet, `4` cloak, `8` dynfrozen). |
| `CPPAPI.ApplyMaskAll(mask, apply)` | Both | Sets or clears material layer bits across all entities (automatically maps `MTL_LAYER_FROZEN` → `MTL_LAYER_DYNAMICFROZEN` on vehicles when `apply` is `true`). Returns count of affected entities. |
| `CPPAPI.SetOpacity(entityId, fAmount)` | Both | Sets render proxy opacity. |
| `CPPAPI.GetLastSeenTime(entityId)` | Both | Returns render proxy's last-seen timestamp (or `-1`). |
| `CPPAPI.GetModelFilePath(entityId, slot)` | Both | Returns character or `IStatObj` file path for `slot`. |
| `CPPAPI.CreateMaterialFromTexture(materialName, texturePath)` | Both | Clones `Materials/Decals/Default` with `MTL_FLAG_NON_REMOVABLE` and sets `EFTT_DIFFUSE`. No-op if `materialName` already exists. |
| `CPPAPI.SetAttachmentMaterial(entityId, characterSlot, attachmentName, materialName)` | Both | Loads `materialName` and assigns it to the named character attachment. |
| `CPPAPI.GetCharacterAttachments(entityId, characterSlot)` | Both | Returns array of attachment names. |
| `CPPAPI.GetCharacterJoints(entityId, characterSlot)` | Both | Returns table of joint names indexed by joint ID. |
| `CPPAPI.CreateCharacterDecal(entityId, characterSlot, params)` | Both | Creates a decal on a character (`material`, optional `bone`, `pos`, `normal`, `dir`, `adjust`, `skipoverlaptest`, `size`, `angle`, `time`). |
| `CPPAPI.FOVEffect(goalFOV, speed)` | Client | Starts a linear FOV blend effect on the local actor (`goalFOV <= 0` clears it). |

### Key Binds & Action Filters

| Function | Side | Notes |
| :--- | :--- | :--- |
| `CPPAPI.GetKeyName(action)` | Both | Looks up the primary bound key name for `action`. |
| `CPPAPI.IsKeyUsed(key)` | Both | Returns `true` if `key` is bound in any action map. |
| `CPPAPI.CreateKeyBind(key, command)` | Client | Binds `key` to execute console `command`. Cleared on disconnect if created while in-game. |
| `CPPAPI.CreateKeyFunction(key, fn)` | Client | Binds `key` to `fn(event)` (`1` = press, `2` = release). |
| `CPPAPI.ClearKeyBinds()` | Client | Removes all key binds created while in-game. |
| `CPPAPI.CreateActionFilter(name, actionsTable)` | Both | Creates an `eAFT_ActionFail` filter containing valid action IDs. |
| `CPPAPI.EnableActionFilter(name, enable)` | Both | Enables/disables the named action filter. |
| `CPPAPI.IsActionFilterEnabled(name)` | Both | Returns whether the filter is enabled. |
| `CPPAPI.IsActionFilterAvailable(name)` | Both | Returns whether the filter exists. |

### DrawTools (Client 2D Overlays)

All DrawTools elements persist across frames and are automatically cleared on disconnect (`DrawTools::OnDisconnect`).

| Function | Side | Notes |
| :--- | :--- | :--- |
| `CPPAPI.DrawText(x, y, xscale, yscale, r, g, b, a, text [, replaceId])` | Client | Draws 2D text (optional 10th arg updates an existing element in place). Returns element `id`. |
| `CPPAPI.DrawImage(x, y, width, height, texturePath)` | Client | Draws 2D texture (`FT_FROMIMAGE`). Returns `id` (or `-1`/`-2` on error). |
| `CPPAPI.DrawColorBox(x, y, width, height, r, g, b, opacity)` | Client | Draws a solid/translucent 2D rectangle. Returns `id`. |
| `CPPAPI.RemoveTextOrImageById(id)` | Client | Removes a specific text/image/box and frees its texture if applicable. |
| `CPPAPI.RemoveTextOrImageAll()` | Client | Clears all DrawTools elements. |

### Localization, Maps & Misc

| Function | Side | Notes |
| :--- | :--- | :--- |
| `CPPAPI.GetLanguage()` | Both | Returns active language name from `LocalizationManager`. |
| `CPPAPI.LocalizeText(text)` | Both | Localizes a `@label` string via `LocalizationManager`. |
| `CPPAPI.AddLocalizedLabel(name, params)` | Both | Adds/updates a localization entry (`english_text`, `localized_text`, `english_subtitle`, `localized_subtitle`, `character_name`, `sound_event`, `sound_volume`, `sound_ducking`, `sound_radio_ratio`, `sound_radio_background`, `sound_radio_squelch`, `use_subtitle`, `keep_existing`, and per-language `languages = { german = { ... } }` using **lowercase** language names). |
| `CPPAPI.GetMapName()` | Both | Returns current level name from `IGameFramework`. |
| `CPPAPI.GetLoadingScreenMapPicturePath(level)` | Both | Reads `<level>.xml` `<LoadingScreens>` and returns a random loading screen path (fallback `loading.dds`). |
| `CPPAPI.GetRenderType()` | Both | Returns integer `ERenderType` from `IRenderer`. |
| `CPPAPI.GetLP()` | Both | Returns a table mapping lowercased open PAK file paths to `nUsedMem`. |

### SSM Polyfills & HandGripData

| Function | Side | Notes |
| :--- | :--- | :--- |
| `CPPAPI.GetIP(host)` | Both | Resolves hostname to IP string via `WinAPI::GetIP`. |
| `CPPAPI.GetLocalIP()` | Both | Returns local IP string via `WinAPI::GetLocalIP`. |
| `CPPAPI.GetTime([futureSeconds])` | Both | Returns local timestamp formatted as `YYYYMMDDHHMMSS`, optionally offset by `futureSeconds`. |
| `CPPAPI.CreateHandGripData(entries [, dontClear])` | Client | Loads hand grip IK entries into `HandGripRegistry`. Clears existing entries unless `dontClear` is `true`. Returns count loaded. |

---

## Example: Async HTTP Request from Server or Client Lua

```lua
local ok, err = CPPAPI.Request({
    url = "https://example.com/api/status",
    method = "POST",
    headers = { ["Content-Type"] = "application/json" },
    body = json.encode({ map = CPPAPI.GetMapName() }),
}, function(reqErr, response, code)
    if reqErr then
        System.LogAlways("$4HTTP failed: " .. tostring(reqErr))
        return
    end
    System.LogAlways("$3HTTP " .. tostring(code) .. ": " .. response)
end)
```

---

## Example: Persistent HUD Overlay with `DrawTools`

`DrawTools` (`Code/CryMP/Client/DrawTools.cpp`) redraws all active items each frame and automatically clears them on disconnect:

```lua
-- Draw a semi-transparent box and text label
local boxId = CPPAPI.DrawColorBox(20, 20, 180, 28, 0.0, 0.0, 0.0, 0.65)
local textId = CPPAPI.DrawText(30, 26, 1.0, 1.0, 0.2, 1.0, 0.2, 1.0, "Score: 0")

-- Update existing text in place by passing its id as the 10th argument
CPPAPI.DrawText(30, 26, 1.0, 1.0, 0.2, 1.0, 0.2, 1.0, "Score: 42", textId)

-- Remove individual elements (or call CPPAPI.RemoveTextOrImageAll())
CPPAPI.RemoveTextOrImageById(textId)
CPPAPI.RemoveTextOrImageById(boxId)
```

---

## Localization System (`LocalizationManager` & `Localization.lua`)

CryMP replaces the engine's `ILocalizationManager` with `LocalizationManager` (`Code/CrySystem/LocalizationManager.h` / `.cpp`, hooked at vtable index 105 in `Launcher.cpp`).

- **Startup Language Resolution (`ChooseLanguage` in `Launcher.cpp`):**
  1. `-language <name>` CLI flag
  2. `g_language` CVar
  3. `Game/Localized/Default.lng`
  4. OS system locale (`LocalizationManager::GetLanguageFromSystem()`), then fallback to `English`
- **Live Reload:** Whenever the language changes (`eAE_languageChanged`), `Client` re-executes `CryMP/Scripts/Localization.lua`.
- **Adding Custom Labels Safely:** Language keys inside `languages = { ... }` must be **lowercase** (e.g., `czech`, `french`, `german`, `hungarian`, `italian`, `japanese`, `polish`, `russian`, `spanish`, `turkish`). Pass `keep_existing = true` if you do not want to overwrite an existing label:

```lua
CPPAPI.AddLocalizedLabel("ui_myserver_welcome", {
    english_text = "Welcome!",
    keep_existing = true,
    languages = {
        german = { localized_text = "Willkommen!" },
        czech  = { localized_text = "Vítejte!" },
    },
})
```
