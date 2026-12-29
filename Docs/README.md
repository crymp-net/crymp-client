# CryMP Wiki (`v27`)

Welcome to the CryMP developer wiki documenting **what is new in tag `v27`** compared against the original Crysis Mod SDK v1.2 baseline commit `6f6527a620494a238fe71af189f088961d79434a`.

This wiki is written primarily for **game server developers** (Lua / SafeWriting SSM / custom PAKs) and secondarily for **client developers** (architecture and big-picture design). Features that already existed in the original Mod SDK v1.2 baseline are intentionally omitted.

> **Analysis Scope**
> - **Compared revisions:** `6f6527a620494a238fe71af189f088961d79434a` (baseline) → `v27` (`84b121f2`)
> - **File types analyzed:** `.cpp`, `.h`, and `.lua` (`.xml` only where referenced by new code, such as custom TimeOfDay presets)
> - **Excluded large C++ files (> 100 KB):** 19 `.cpp` files in `v27` exceeded 100 KB and were skipped as requested (including `Player.cpp`, `HUD.cpp`, `GameRules.cpp`, `Actor.cpp`, `OffHand.cpp`, `FlashMenuObject.cpp`, `FMOD.cpp`, `SoundSystem.cpp`, several `CryPhysics` files, and large vehicle implementation files).

---

## Quick Navigation

### For Game Server Developers
- [Weather System](Weather-System.md) — Dynamic TimeOfDay presets, blending, HUD bars, wind, particle FX, and frozen/wet layers
- [Advertising System](Advertising-System.md) — Sign material replacement, JSON format, and viewership tracking
- [Skins, Health & Entity Triggers](Skins-Health-and-Entity-Triggers.md) — Weapon skins, remote health bars, archetype loader, magic spawn names, and custom hand grips
- [RPC System](RPC-System.md) — Server-to-client Lua RPC over `ClStartWorking`, callbacks, entity streaming, and known quirks
- [CPPAPI Reference](CPPAPI-Reference.md) — Every C++ function and constant actually bound to Lua in `v27`
- [SafeWriting SSM & Server CVars](SafeWriting-SSM-and-Server-CVars.md) — Integrated `ISSM` / SafeWriting hooks, auth flow, `DLLAPI`, and new `mp_*` / `hud_*` CVars
- [Server PAK & Downloads](Server-PAK-and-Downloads.md) — How clients fetch maps, cache PAKs, and reset subsystems on connect/disconnect

### For Client & Engine Developers
- [Architecture Overview](Architecture-Overview.md) — Hybrid launcher, DLL patching, subsystem replacements, and connection lifecycle
- [Project Navigation](Project-Navigation.md) — Repository map of new modules since baseline and where to make changes
- [Coding Practices & Don'ts](Coding-Practices-and-Donts.md) — Conventions, safety rules, and real `v27` gotchas

---

## New SynchedStorage Key Registry (`v27`)

Many CryMP features are controlled from the server via `g_gameRules.game:SetSynchedGlobalValue(key, value)` or `g_gameRules.game:SetSynchedEntityValue(entityId, key, value)`:

| Scope | Key | Type | System | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| Entity | `901` | `int` / `float` | `CHealthManager` | Synced actor health for HUD health bars |
| Entity | `1001` | `string` | `CItem::CheckSkin` | First-person weapon/item material path |
| Entity | `1002` | `string` | `CItem::CheckSkin` | Third-person weapon/item material path |
| Global | `2000` | `bool` | `CWeatherSystem` | Enable/disable weather system |
| Global | `2001` | `string` | `CWeatherSystem` | Wind vector (`v<x>,<y>,<z>`) or scalar multiplier |
| Global | `2002` | `string` | `CWeatherSystem` | Space-separated particle FX specs (prefix `-` to remove) |
| Global | `2003` | `string` | `CWeatherSystem` | Space-separated material layers (`frozen`, `wet`) |
| Global | `2100 + varId` | `string` | `CWeatherSystem` | TimeOfDay variable override (`i`, `r`, or `v` prefix) |
| Global | `2300` | `string` | `CWeatherSystem` | Custom TimeOfDay XML path |
| Global | `2301` | `float` / `int` | `CWeatherSystem` | Custom TimeOfDay blend duration in seconds (default `10.0`) |
| Global | `2302` | `bool` | `CWeatherSystem` | Show top-center TimeOfDay clock bar |
| Global | `2303` | `bool` | `CWeatherSystem` | Show top-center TimeOfDay blend progress bar |
| Global | `3000` | `string` | `CAdManager` | Advertising server token |
| Global | `3001` | `string` | `CAdManager` | Advertising JSON response (local/SSS mode) |

> **Warning:** In `v27`, `CScriptBind_GameRules::SetSynchedGlobalValue` and `SetSynchedEntityValue` **assert on `nil`**. See [Coding Practices & Don'ts](Coding-Practices-and-Donts.md) before attempting to clear a key from Lua.
