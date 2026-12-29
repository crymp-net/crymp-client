# Weather System

The CryMP Weather System (`CWeatherSystem` in `Code/CryMP/Client/WeatherSystem.h` / `.cpp`) lets game servers dynamically control TimeOfDay variables, custom TimeOfDay XML presets with smooth blending, wind, world particle effects, and frozen/wet material layers — all driven through **global SynchedStorage keys**.

It polls SynchedStorage once every `1.0` second on the client (and draws optional HUD bars every frame in `PostUpdate()`).

---

## SynchedStorage Key Reference

Base constants from `WeatherSystem.h`:
- `WEATHER_NAMESPACE = 2000`
- `WEATHER_ENV_NAMESPACE = 2100`
- `WEATHER_TOD_PATH_ID = 2300`
- `WEATHER_TOD_BLEND_DURATION_SECONDS_ID = 2301`
- `WEATHER_TOD_SHOW_CLOCK_BAR_ID = 2302`
- `WEATHER_TOD_SHOW_BLEND_BAR_ID = 2303`

| Key | Name | Type | Format / Behavior |
| :--- | :--- | :--- | :--- |
| `2000` | `WEATHER_ENABLED` | `bool` | Master switch. If missing or `false`, `CWeatherSystem::Reset()` restores original ToD values, wind, material layers, and FX. |
| `2001` | `WEATHER_WIND` | `string` | `v<x>,<y>,<z>` sets an absolute wind vector; a plain `<float>` multiplies the original level wind vector; empty string restores original wind. |
| `2002` | `WEATHER_FX` | `string` | Space-separated particle effect specs (see **Particle FX Syntax** below). Prefix an entry with `-` to deactivate/remove it. |
| `2003` | `WEATHER_LAYERS` | `string` | Space-separated material layer names: `frozen`, `wet`, or both (`"frozen wet"`). Applied to brushes (`eERType_Brush`) and vegetation (`IStatInstGroup`). |
| `2100 + id` | `WEATHER_ENV_NAMESPACE + varId` | `string` | Overrides TimeOfDay variable `varId` (see **ToD Variable Overrides** below). Empty string restores the original variable. |
| `2300` | `WEATHER_TOD_PATH_ID` | `string` | Path to a custom TimeOfDay XML preset (loaded via `TimeOfDay::LoadCustomSettings`). Empty string restores the default level ToD settings. |
| `2301` | `WEATHER_TOD_BLEND_DURATION_SECONDS_ID` | `float` / `int` | Blend duration in seconds when switching `2300` (defaults to `10.0` seconds if unset; clamped `>= 0.0`). |
| `2302` | `WEATHER_TOD_SHOW_CLOCK_BAR_ID` | `bool` | Displays a top-center `ToD HH:MM` bar (uses `hud_colorLine` and `hud_colorText`). |
| `2303` | `WEATHER_TOD_SHOW_BLEND_BAR_ID` | `bool` | Displays a top-center blend progress bar (`ToD <xmlName>`) while transitioning. Takes priority over the clock bar. |

---

## ToD Variable Overrides (`2100 + id`)

For each TimeOfDay variable index `0 .. pTOD->GetVariableCount() - 1`, `CWeatherSystem` reads key `2100 + i` as a string:

| Prefix | Example | Behavior |
| :--- | :--- | :--- |
| `i` (or no prefix) | `"i0.5"` or `"0.5"` | **Interpolated** between the variable's original `min` and `max`: `fMax * val + fMin * (1 - val)` |
| `r` | `"r2.5"` | **Raw** value applied directly to both `fValue[1]` and `fValue[2]` |
| `v` | `"v0.8,0.9,1.2"` | **3-component vector** assigned to `fValue[0..2]` |

### Special Color Multipliers (`OnTODUpdate`)

Because float splines cannot easily override day/night color curves directly, `CWeatherSystem` registers an update callback on `TimeOfDay` and treats `v<r>,<g>,<b>` values on three keys as **component-wise multipliers**:
- `2103` — Sun color (`SUN_COLOR`, index 3)
- `2106` — Sky color (`SKY_COLOR`, index 6)
- `2108` — Fog color (`FOG_COLOR`, index 8)

Indices correspond to the enum in `Code/Cry3DEngine/TimeOfDay.h` (e.g., `0` = `HDR_DYNAMIC_POWER_FACTOR`, `10` = `VOLUMETRIC_FOG_GLOBAL_DENSITY`, `42` = `COLOR_SATURATION`, etc.).

---

## Custom TimeOfDay XML Presets (`2300` & `2301`)

When key `2300` changes to a new path, `CWeatherSystem` calls `ITimeOfDay::LoadCustomSettings(todPath, blendDuration)`.

Key behavior in `Code/Cry3DEngine/TimeOfDay.cpp`:
- Passing `""` restores the level's default ToD settings (with blending if `blendDuration > 0`).
- Passing `blendDuration <= 0` applies immediately.
- Passing `blendDuration > 0` smoothly transitions **visual variables only** while preserving the active world clock (`m_speed`, `m_startTime`, `m_endTime`).
- The XML file must be accessible in the client's virtual filesystem (e.g., bundled inside the server PAK or the game).

---

## Particle FX Syntax (`2002`)

Key `2002` holds space-separated effect specifications parsed by `CWeatherSystem::GetEffectInfo`:

```text
<effect_name>[;key=value;key=value...]
```

| Key | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `x` | `float` | `1.0` | Scale |
| `i` | `unsigned` | `1` | Number of emitter instances (subsequent instances jitter ±2 m on X/Y) |
| `p` | `x,y,z` | `512,512,64` | Spawn position (`z` is snapped to terrain elevation via `GetTerrainElevation`) |
| `d` | `x,y,z` | `0,0,1` | Direction vector |

- **Remove an effect:** Omit it from the space-separated list, or prefix it with `-` (e.g., `"-ambient.rain.heavy"`).
- **Avoid spaces** inside a single effect specification because `SyncEffects` splits on whitespace via `std::stringstream >> item`.

---

## Material Layers (`2003`)

Supported tokens in key `2003`:
- `frozen` — Applies `MTL_LAYER_FROZEN` to all `eERType_Brush` nodes and all `IStatInstGroup` vegetation groups, sets vegetation `fBending = 0.0f`, and swaps `/nicegrass*` → `/frozen_nicegrass*` and `/bigpatch*.cgf` → `/bigpatch*_frozen.cgf`.
- `wet` — Applies `MTL_LAYER_WET` to brushes and vegetation groups.

When cleared or disabled, original `IStatInstGroup` entries are restored from `m_originalGroups`.

---

## Lua Examples (Server-Side)

### Enable a Rainy / Dark Storm Preset

```lua
local gr = g_gameRules.game

-- Enable weather system
gr:SetSynchedGlobalValue(2000, true)

-- Blend into a custom ToD preset bundled in the server PAK over 15 seconds
gr:SetSynchedGlobalValue(2301, 15.0)
gr:SetSynchedGlobalValue(2300, "Libs/TimeOfDay/storm.xml")

-- Show blend progress bar and ToD clock bar
gr:SetSynchedGlobalValue(2302, true)
gr:SetSynchedGlobalValue(2303, true)

-- Tint sky (2106) and fog (2108) darker/cooler
gr:SetSynchedGlobalValue(2106, "v0.6,0.65,0.8")
gr:SetSynchedGlobalValue(2108, "v0.7,0.75,0.85")

-- Strong wind vector
gr:SetSynchedGlobalValue(2001, "v12.0,4.0,0.0")

-- Wet material layer on brushes & vegetation
gr:SetSynchedGlobalValue(2003, "wet")

-- Spawn scaled rain emitter (no spaces inside each entry)
gr:SetSynchedGlobalValue(2002, "weather.rain.heavy;x=1.5;i=3;p=512,512,0")
```

### Switch to Frozen Mode & Then Reset

```lua
local gr = g_gameRules.game

-- Switch to frozen world + clear wind override
gr:SetSynchedGlobalValue(2003, "frozen")
gr:SetSynchedGlobalValue(2001, "")
gr:SetSynchedGlobalValue(2002, "")

-- Later, disable the entire weather system and restore defaults
gr:SetSynchedGlobalValue(2000, false)
```

---

## Known `v27` Implementation Notes & Gotchas

1. **`m_activeValues` is not updated for keys `2001`–`2003`:** In `WeatherSystem.cpp`, `WEATHER_WIND`, `WEATHER_FX`, and `WEATHER_LAYERS` check `m_activeValues` against the current SSS string, but only erase empty values rather than writing non-empty values back to `m_activeValues`. As a result, non-empty `2001`/`2002`/`2003` entries are re-evaluated on every 1-second tick (for `2001` wind, `m_originalWind` is already saved so it's idempotent; for `2002`/`2003`, `m_activeEffects` and `m_activeMask` prevent redundant re-spawns/re-applications).
2. **Use `""`, not `nil`, to clear a value from Lua:** `SetSynchedGlobalValue` asserts on `nil`. See [Coding Practices & Don'ts](Coding-Practices-and-Donts.md).
3. **Only `eERType_Brush` and `IStatInstGroup` get weather layers:** Dynamic entities/vehicles are not modified by `2003`. Use [RPC `ApplyLayers`](RPC-System) or [magic entity name prefixes](Skins-Health-and-Entity-Triggers.md) to apply `frozen` / `dynfrozen` / `wet` to entities.
