# Coding Practices & Don'ts

Practical guidelines and pitfalls drawn directly from CryMP `v27` source code.

---

## For Game Server Developers (Lua / SafeWriting / PAKs)

### Do's
- **Use SynchedStorage for persistent state** (weather `2000–2303`, weapon skins `1001–1002`, health bars `901`, local ads `3000–3001`) instead of spamming RPCs — late-joining clients automatically receive current values.
- **Version your map and PAK URLs** (append `|<version>` to maps and a version/hash to `pak` URLs) so `MapDownloader` and `FileCache` invalidate stale downloads cleanly.
- **Bundle custom ToD XMLs, skins, and ad textures in the server PAK** so clients have them mounted before loading completes (especially since remote ad fetching is disabled in `v27`).
- **Use `RPC:SpawnEntity` for server-spawned custom props** if late joiners need to see them; `StreamEntitiesForPlayer` automatically replays them in batches of 16.
- **Use `""` (empty string) to clear string SynchedStorage keys** like `2001` (wind), `2002` (FX), `2003` (layers), and `2300` (custom ToD path).
- **Use `dontClear = true`** when calling `CPPAPI.CreateHandGripData(entries, true)` unless you intentionally want to wipe all built-in vehicle grips from `HandGripData.lua`.
- **Keep `RPC:Call` JSON payloads small** and handle `resp == nil` timeouts inside `RPC:Await` callbacks.

### Don'ts
- **Don't pass `nil` to `g_gameRules.game:SetSynchedGlobalValue` or `SetSynchedEntityValue`:** In `v27` (`Code/CryGame/ScriptBind_GameRules.cpp`), anything other than `string`, `EntityId` handle, `bool`, or `number` hits `default: assert(0)`. (Even though `SafeWritingMain.lua` attempts `SetSynchedGlobalValue(i, nil)`, avoid relying on it.)
- **Don't call removed/legacy `CPPAPI` methods** like `CPPAPI.LoadSSMScript`, `CPPAPI.LoadScript`, `CPPAPI.FileEncrypt`, or `CPPAPI.SetExplosiveRemovalTime` — they are not bound in `v27`'s `ScriptBind_CPPAPI.cpp`.
- **Don't try to override auth console commands** (`login`, `simple_login`, `secu_login`, `auth_login`) — `Client.lua` blocks them in `SafeAddCCommand`.
- **Don't pass untrusted player input to `RPC:Call*("Execute", ...)`:** It invokes `loadstring`/`load` directly on the client.
- **Don't assume `AddHook("OnUpdate", fn)` receives `dt`:** In `v27`, `Client.lua`'s `CallHooks(name, ...)` passes an out-of-scope `dt` (always `nil`).
- **Don't leave spaces inside a single weather FX spec** (`2002`) — `SyncEffects` splits on whitespace.
- **Don't use `class`-scoped `RPC:Call(class, method, params)`** — `HookedStartWorking` in `Client.lua` reads `ACTIVE_RPC[what.class].method` (literal `"method"`), not `what.method`.
- **Don't rely on `StartMovement` without supplying both `speed` and `duration`** (`len` is undefined in `RPC.lua`).
- **Don't ship custom entity scripts named `GUI` expecting `ServerPAK::ResetSubSystems` to reload them** — `GUI` is explicitly skipped because reloading it corrupts the Lua environment.

---

## For Client & Engine Developers (C++)

### Do's
- **Use `Executor` / `HTTPClient` for blocking I/O or network work** so the main game thread never stalls; return results via `Callback()` or `RunOnMainThread()`.
- **Guard client-only or server-only code in shared `Code/CryMP/Common/` files:** `ScriptBind_CPPAPI` is instantiated on both `Client` and `Server`, so always null-check `gClient` / `gServer` (and `gEnv->bClient` / `gEnv->bServer`).
- **Keep `ServerConnector::ResetCVars()` in sync with new `OPTIONAL_SYNC` CVars:** Any gameplay CVar added in `GameCVars.cpp` should be reset in `ResetCVars()` so settings from one server do not leak into the next.
- **Use `Client::FixCVars()` for non-net-synced engine CVars** that break multiplayer visuals when abused (`r_ATOC`, `e_decals`, `r_WaterReflections`, `e_detail_materials_view_dist_*`, `e_lod_min`).
- **Use the `m_contractID` pattern for async client workflows** (as in `ServerConnector` and `ServerBrowser`) so disconnect/reconnect cancels obsolete callbacks cleanly.
- **Keep `TimeOfDay` visual presets separate from world clock settings** when touching `LoadCustomSettings` (preserve `m_speed`, `m_startTime`, `m_endTime`).
- **Test both 32-bit and 64-bit builds** — `Launcher.cpp` and `MemoryPatch.cpp` contain architecture-specific RVAs and shellcode patches (`#ifdef BUILD_64BIT`).

### Don'ts
- **Don't hardcode raw struct offsets** (like the legacy `INetChannel` IP reads `0xd0` / `0x78` in `SafeWriting.cpp`) when adding new features — use documented interfaces instead.
- **Don't forget preprocessor macro consistency:** `Advertising.cpp` defines `// #define ADS_REMOTE` while checking `#ifdef REMOTE_ADS`, silently keeping remote ads compiled out.
- **Don't mutate Lua globals from server scripts or client hooks unexpectedly:** `Client.lua` snapshots `_G` into `_L` and restores modified functions on `ResetState()`.
- **Don't assume `Release` / `Optional` mods with custom DLLs work:** CryMP explicitly does not support third-party Crysis mods that ship their own game DLLs.
- **Don't mix `v27` docs/assumptions with newer commits on `HEAD`:** Verify against the target tag when maintaining release branches.
