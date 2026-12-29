# Project Navigation

This guide maps out the directories and key files introduced or heavily expanded between baseline `6f6527a620494a238fe71af189f088961d79434a` and `v27`.

---

## Repository Layout (`v27`)

In the original Mod SDK v1.2 baseline, only `Code/CryAction`, `Code/CryCommon`, and `Code/CryGame` existed. Everything else below is new in CryMP `v27`:

| Path | Role |
| :--- | :--- |
| `Code/CryMP/Client/` | Client-only multiplayer features (`Client`, `ServerBrowser`, `ServerConnector`, `MapDownloader`, `MapExtractor`, `FileDownloader`, `FileCache`, `WeatherSystem`, `Advertising`, `HealthManager`, `HandGripRegistry`, `DrawTools`, `ParticleManager`, `ScriptCallbacks`, `ScriptCommands`, `FFontHooks`, `SpeedAggregator`) |
| `Code/CryMP/Common/` | Shared client/server utilities (`ScriptBind_CPPAPI`, `Executor`, `HTTP`, `HTTPClient`, `ServerPAK`, `GSMasterHook`, `Utilities`) |
| `Code/CryMP/Server/` | Server host (`Server`), `ISSM` interface (`SSM.h`), and built-in SafeWriting bridge (`SafeWriting/SafeWriting.*`, `API.h`, `APIImpl.*`) |
| `Code/Launcher/` | Executable entry point (`Main.cpp`), DLL loader and memory/vtable patcher (`Launcher.cpp`, `MemoryPatch.cpp`), DSOAL deployer (`DsoalDeployer.cpp`), startup timer |
| `Code/Library/` | Cross-module C++ helpers (`StringTools`, `PathTools`, `PathTree`, `SlotVector`, `StdFile`, `Stlport*`, `Util`, `WinAPI`, `CrashLogger`, `CPUID`, `DigitCount`) |
| `Code/Cry3DEngine/` | Reimplemented `TimeOfDay` with custom XML preset blending and update callbacks |
| `Code/CrySystem/` | Reimplemented `CryPak`, `StreamEngine`, `LocalizationManager`, `HardwareMouse`, `GameWindow`, `Logger`, `RandomGenerator`, etc. |
| `Code/CryAction/` | Full open-source `CryAction` framework layer (baseline only had headers/partial code) |
| `Code/CryGame/` | Expanded game code: CryMP CVars, `CItem::CheckSkin`, `ScriptBind_Actor` additions, `TeamSelectionPreview`, `HUDTeamInstantAction`, `HUDHealthEnergyWeapon`, `ISSM` checks in `GameRulesClientServer.cpp` |
| `Code/CryPhysics/` | Open-source physics engine replacement |
| `Code/CryScriptSystem/` | Open-source Lua script system replacement |
| `Code/CrySoundSystem/` | Open-source sound system replacement (FMOD + OpenAL Soft / DSOAL) |
| `Pak/CryMP/Scripts/` | Embedded client-side Lua runtime (`Client.lua`, `RPC.lua`, `JSON.lua`, `HandGripData.lua`, `Localization.lua`, `common.lua`, entity & gamerule overrides) |
| `SSMs/SafeWriting/` | Integrated SafeWriting server-side mod distribution (`SafeWriting/`, `AdditionalScripts/`, `ChatCommands/`, `AntiCheat/`, `Settings/`, `Storage/`, `server.cfg`) |
| `ThirdParty/` | External dependencies (OpenAL Soft, Tracy, `nlohmann/json`, `picosha2.h`, etc.) |
| `CMakeLists.txt` / `CMakePresets.json` | CMake 20 build defining `Base`, `CryGame`, `CrySoundSystem`, `OpenAL`, `DSOAL`, `${CRYMP_CLIENT_EXE}`, `${CRYMP_SERVER_EXE}` |

---

## Where to Look for Common Tasks

| Goal | Start Here |
| :--- | :--- |
| Add a new Lua API function available to client or server | `Code/CryMP/Common/ScriptBind_CPPAPI.h` & `.cpp` |
| Add a new client-side engine lifecycle callback to Lua | `Code/CryMP/Client/ScriptCallbacks.h` & `.cpp`, plus `Client.cpp` |
| Add a new client-side RPC method | `Pak/CryMP/Scripts/RPC.lua` |
| Add a new server-side SafeWriting RPC helper | `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/RPC.lua` |
| Add or change a synced `mp_*` CVar | `Code/CryGame/GameCVars.h` & `.cpp`, **and** reset it in `ServerConnector::ResetCVars()` |
| Change weather variables, layers, or ToD HUD bars | `Code/CryMP/Client/WeatherSystem.h` & `.cpp`, `Code/Cry3DEngine/TimeOfDay.h` & `.cpp` |
| Change custom weapon/item skins | `Code/CryGame/Items/Item.cpp` (`CItem::CheckSkin`) |
| Change remote actor health bar syncing | `Code/CryMP/Client/HealthManager.cpp` & `SSMs/SafeWriting/CryMP-Server/AdditionalScripts/HealthBars.lua` |
| Change how custom maps or PAKs download/mount | `Code/CryMP/Client/ServerConnector.cpp`, `MapDownloader.cpp`, `FileCache.cpp`, `Code/CryMP/Common/ServerPAK.cpp`, `Code/CrySystem/CryPak.cpp` |
| Add or modify a C++ `ISSM` hook | `Code/CryMP/Server/SSM.h` and `Code/CryMP/Server/SafeWriting/SafeWriting.cpp` |
| Add a built-in client console command | `Code/CryMP/Client/Client.cpp` (native) or `Pak/CryMP/Scripts/Client.lua` (`CPPAPI.AddCCommand`) |

---

## Built-In Diagnostics (`ParticleManager`)

- `ParticleManager` (`Code/CryMP/Client/ParticleManager.h` / `.cpp`) registers the client console command **`emitters`**, which lists all entity-slot particle emitters, their alive/dead state, `IsProbablyVisible()` status, and parent entity name (useful for diagnosing particle leaks). Its `OnTick()` method is currently a no-op in `v27`.
- `dumpbinds` (registered in `Client.cpp`) prints both engine action-map key binds and CryMP Lua/command key binds.

---

## Excluded Large C++ Files (> 100 KB)

Per the analysis criteria, the following C++ files in `v27` exceeded 100 KB and were skipped during documentation generation:

- `Code/CryGame/Actors/Player/Player.cpp` (247 KB)
- `Code/CrySoundSystem/FMOD.cpp` (244 KB)
- `Code/CryPhysics/PhysicalWorld.cpp` (192 KB)
- `Code/CryPhysics/TriMesh.cpp` (190 KB)
- `Code/CryPhysics/UnprojectionChecker.cpp` (168 KB)
- `Code/CryPhysics/RigidEntity.cpp` (166 KB)
- `Code/CryGame/HUD/HUD.cpp` (161 KB)
- `Code/CryAction/Vehicles/Implementations/Asian_truck.cpp` (159 KB)
- `Code/CryGame/GameRules.cpp` (143 KB)
- `Code/CryGame/Items/Weapons/OffHand.cpp` (141 KB)
- `Code/CryAction/Vehicles/Implementations/Asian_ltv.cpp` (137 KB)
- `Code/CryAction/Vehicles/Implementations/US_ltv.cpp` (133 KB)
- `Code/CryPhysics/PhysicalEntity.cpp` (130 KB)
- `Code/CryGame/Actors/Actor.cpp` (129 KB)
- `Code/CryGame/Menus/FlashMenuObject.cpp` (122 KB)
- `Code/CrySoundSystem/SoundSystem.cpp` (118 KB)
- `Code/CryAction/Vehicles/Implementations/Asian_apc.cpp` (112 KB)
- `Code/CryAction/Vehicles/Implementations/Asian_tank.cpp` (111 KB)
- `Code/CryPhysics/ArticulatedEntity.cpp` (108 KB)
