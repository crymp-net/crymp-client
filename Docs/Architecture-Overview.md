# Architecture Overview

Compared to the original Crysis Mod SDK v1.2 baseline (which contained only `Code/CryAction`, `Code/CryCommon`, and `Code/CryGame`), **CryMP `v27` is a full custom launcher and reverse-engineered engine replacement platform** for Crysis 1.2.1 (build 6156, 32-bit and 64-bit).

---

## Big-Picture Design

CryMP compiles two Windows executables using CMake and C++20:

- **Client executable** (`${CRYMP_CLIENT_EXE}`, defined in `CMakeLists.txt` with `CLIENT_LAUNCHER`)
- **Dedicated server executable** (`${CRYMP_SERVER_EXE}`)

Both share the `Base` and `CryGame` object libraries and load the original closed-source Crysis 1.2.1 DLLs (`CrySystem.dll`, `Cry3DEngine.dll`, `CryRenderD3D9.dll` / `CryRenderD3D10.dll`, etc.), **patching factory functions and vtables in memory** inside `Code/Launcher/Launcher.cpp` so CryMP's open-source C++ subsystems run in place of the original proprietary ones.

```mermaid
flowchart TD
    Main["Code/Launcher/Main.cpp<br/>WinMain / main"] --> Launcher["Code/Launcher/Launcher.cpp<br/>Loads Crysis 1.2.1 DLLs & applies patches"]
    Launcher --> CrySys["Original CrySystem / Cry3DEngine / CryRenderer"]
    Launcher --> Replaced["Open-Source Replaced Subsystems"]
    Launcher --> Runtime["CryMP Runtime"]

    subgraph Replaced
        CryPak["CryPak (ServerPAK & Redirects)"]
        Stream["StreamEngine"]
        Physics["CryPhysics"]
        Sound["CrySoundSystem (OpenAL Soft / DSOAL)"]
        Script["CryScriptSystem"]
        Mouse["HardwareMouse"]
        Loc["LocalizationManager"]
        ToD["TimeOfDay (Custom XML Blending)"]
    end

    subgraph Runtime
        Client["CryMP/Client (gClient)"]
        Server["CryMP/Server (gServer)"]
        CryAction["CryAction (IGameFramework)"]
        CryGame["CryGame (CGame, Weather, Ads, Health)"]
    end

    Client --> CryGame
    Server --> CryGame
    CryGame --> CryAction
```

### Replaced Engine Subsystems (`Launcher.cpp`)

| Hook / Installer | Subsystem | Notes |
| :--- | :--- | :--- |
| `InstallEarlyEngineInitHook` | `ISystem` | Captures `gEnv` and calls `Launcher::OnEarlyEngineInit` |
| `ReplaceCryPak` | `CryPak` | Loads embedded internal PAK; adds `LoadServerPak`, `UnloadServerPak`, and `AddRedirect` for downloaded maps |
| `ReplaceStreamEngine` | `StreamEngine` | Custom async streaming implementation |
| `ReplacePhysics` | `CryPhysics` | Open-source physics engine replacement |
| `ReplaceSoundSystem` | `CrySoundSystem` | Client-only; integrates OpenAL Soft / DSOAL deployment (`DsoalDeployer`) and supports C1 or Warhead/Wars FMOD |
| `ReplaceScriptSystem` | `CryScriptSystem` | Custom Lua script system |
| `ReplaceHardwareMouse` | `HardwareMouse` | Disabled on dedicated servers |
| `ReplaceLocalizationManager` | `LocalizationManager` | Vtable hook (index 105) + language fallback & `-language` CLI support |
| `ReplaceTimeOfDay` | `TimeOfDay` | Adds `LoadCustomSettings(xmlPath, blendDuration)`, transition state, and update callbacks used by `CWeatherSystem` |

---

## Client Runtime (`CryMP/Client`)

`Client` (`Code/CryMP/Client/Client.h`, global `gClient`) implements:
- `IGameFrameworkListener` (frame updates, action events such as `eAE_disconnected`, `eAE_resetBegin`, `eAE_languageChanged`)
- `ILevelSystemListener` (level start, first progress tick for `ServerPAK`, completion, error)
- `IEntitySystemSink` (archetype loader in `OnBeforeSpawn`, Lua `OnSpawn` callback, physics position sync timer)

### Components Owned by `Client`

| Component | Responsibility |
| :--- | :--- |
| `Executor` | Single background worker thread with `RunAsync` and main-thread `RunOnMainThread` callback queues |
| `HTTPClient` | Async HTTP/HTTPS requests dispatched through `Executor` |
| `FileDownloader` | Streaming downloads with progress/cancellation callbacks |
| `FileCache` | SHA-256-keyed LRU cache under `%USER%/Downloads/Cache` (14-day cleanup at startup) |
| `MapDownloader` | Checks/downloads/extracts custom maps into `%USER%/Downloads/Levels` and registers `CryPak` redirects |
| `HandGripRegistry` | Stores left/right hand IK grip vectors and FP/TP held-object offsets keyed by CGF path or entity class |
| `GSMasterHook` | Hooks GameSpy master hostname CVar |
| `ScriptCommands` | Manages Lua-registered console commands (`CPPAPI.AddCCommand`) |
| `ScriptCallbacks` | Holds one-slot Lua handlers registered with `CPPAPI.SetCallback` |
| `ScriptBind_CPPAPI` | Exposes the global `CPPAPI` Lua table |
| `ServerBrowser` | Implements `IServerBrowser` over HTTP JSON master API (`/ip`, `/servers?all&detailed&json`, `/server`) |
| `ServerConnector` | Orchestrates the 4-step connect pipeline (server info → map → PAK → `StartGameContext`) |
| `ServerPAK` | Manages mounting/unmounting server PAKs, vehicle CGA preloading, shader reload, and subsystem/script resets |
| `ParticleManager` | Registers the `emitters` diagnostic console command |
| `DrawTools` | Renders persistent 2D text, textures, and color boxes every frame from Lua |

### Client Boot Sequence (`Client::Init`)

1. Construct all components above and patch CryFont (`PatchCryFont()`).
2. Register `IGameFrameworkListener`, `ILevelSystemListener`, and `IEntitySystemSink`.
3. Replace console commands `connect`, `reconnect`, `disconnect`, `bind`, and add `dumpbinds`.
4. Disable legacy GameSpy reporting (`sv_gs_report 0`, `sv_gs_trackstats 0`, clear `sv_password` callback).
5. Generate a random 20-character CD-Key unless `-keepcdkey` is passed.
6. Export `CRYMP_CLIENT`, `CRYMP_CLIENT_STRING`, and `CRYMP_CLIENT_BITS` globals to Lua.
7. Execute client Lua bootstrap scripts in order:
   - `CryMP/Scripts/JSON.lua`
   - `CryMP/Scripts/RPC.lua`
   - `CryMP/Scripts/Client.lua`
   - `CryMP/Scripts/HandGripData.lua`
   - `CryMP/Scripts/Localization.lua` (reloaded on `eAE_languageChanged`)
8. Resolve master servers (`-masters` CLI flag, or `crymp.org` / `proxy.crymp.org` for `ru-RU`), query public IP, initialize `CGame`, clean up `FileCache` entries older than 14 days, and run `WarmupRendererTextPath()`.

---

## Server Runtime (`CryMP/Server`)

`Server` (`Code/CryMP/Server/Server.h`, global `gServer`) is intentionally thinner and focused on hosting:

1. Creates `Executor` and `HTTPClient`.
2. Loads `-pak <path>` via `CryPak::LoadServerPak` before `CGame::Init` (and resets `GameObjectSystem` if a PAK was loaded).
3. Removes the 32-player hard cap on `sv_maxplayers` (enforcing only a minimum of `2`).
4. Selects the Server-Side Mod via `-ssm` (defaults to `SafeWriting` and installs `CSafeWriting` as `CGame`'s `ISSM`).
5. Instantiates `ScriptBind_CPPAPI` so server Lua scripts can call shared `CPPAPI` methods (`Request`, `SHA256`, `FSetCVar`, `GetIP`, `GetLocalIP`, `GetTime`, etc.).
6. Executes `autoexec.cfg` and ticks `Executor::OnUpdate()` and `ISSM::Update(deltaTime)` in `OnPostUpdate`.

---

## Per-Game CryMP Managers (`CGame`)

Unlike `Client` and `Server`, three managers are instantiated directly inside `CGame` (`Code/CryGame/Game.cpp`):

| Manager | Header | Lifecycle |
| :--- | :--- | :--- |
| `CWeatherSystem` | `Code/CryMP/Client/WeatherSystem.h` | Created in `CGame` ctor; `Update()` + `PostUpdate()` each frame; `Reset()` on teardown |
| `CAdManager` | `Code/CryMP/Client/Advertising.h` | Created in `CGame` ctor; `Update()` each frame; `Reset()` on teardown |
| `CHealthManager` | `Code/CryMP/Client/HealthManager.h` | Created in `CGame` ctor; queried by `HUDTagNames.cpp` when rendering health bars |
| `ISSM` (`m_ssm`) | `Code/CryMP/Server/SSM.h` | Set by `Server::Init`; `GetSSM()` returns `NULL` unless `gEnv->bServer` |

---

## Client-to-Server Connection Lifecycle

```mermaid
sequenceDiagram
    participant UI as ServerBrowser / connect cmd
    participant SC as ServerConnector
    participant MS as Master Server API
    participant MD as MapDownloader
    participant FC as FileCache
    participant SP as ServerPAK
    participant GF as GameFramework

    UI->>SC: Connect(ServerInfo)
    SC->>GF: Disconnect & EndGameContext
    SC->>MS: GET /api/server?ip=...&port=...&json
    MS-->>SC: name, map|version, mapdl, pak
    SC->>MD: Request(map, mapURL, mapVersion)
    MD-->>SC: OK (cached or downloaded + redirect added)
    opt pak_url present
        SC->>FC: Request(pak_url, "PAK")
        FC-->>SC: local cached filePath
        SC->>SP: Load(filePath)
    end
    SC->>SP: ResetSubSystems() (reloads entity scripts)
    SC->>SC: ResetCVars()
    SC->>GF: StartGameContext(eGSF_Client | ...)
    GF-->>SP: First OnLoadingProgress -> CGA cache + shader reload
```
