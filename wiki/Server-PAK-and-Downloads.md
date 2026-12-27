# Server PAK & Downloads

CryMP `v27` replaces GameSpy discovery and manual map/mod installs with an HTTP-driven **Server Browser**, **Map Downloader**, **File Cache**, and **ServerPAK** hot-mounter.

---

## Master Server Discovery (`ServerBrowser`)

`Code/CryMP/Client/ServerBrowser.cpp` implements `IServerBrowser` using `HTTPClient` against the configured master server(s):

- `GET /api/ip` — Detects the client's public IP (used to set `server.is_local` when connecting over LAN/hairpin NAT).
- `GET /api/servers?all&detailed&json` — Fetches the server list (`name`, `map`, `mapnm`, `rules`, `numpl`, `maxpl`, `pass`, `ranked`, `ver`, `public_ip`, `public_port`, `local_ip`, `local_port`, `mapdl`, `pak`, `available`, `teams`).
- `GET /api/server?ip=<host>&port=<port>&json` — Fetches detailed server info including player list and `map` / `mapdl` / `pak`.

Note: Master URLs use `http://` when the master hostname is an IPv4 address or `localhost`, and `https://` otherwise.

---

## 4-Step Connect Pipeline (`ServerConnector`)

When a player connects (via the server browser or `connect [HOST] [PORT]`), `ServerConnector` runs:

1. **`Step1_RequestServerInfo()`** — Queries `/api/server?ip=...&port=...&json`, parses `map` (splitting optional `|<version>` suffix via `SplitMapVersion()`), `mapdl`, and `pak` URLs. If the master lookup fails, it still attempts Step 4 directly.
2. **`Step2_DownloadMap()`** — Delegates to `MapDownloader`.
3. **`Step3_DownloadPAK()`** — If `pak_url` is set, downloads/retrieves it from `FileCache` and mounts it via `ServerPAK::Load`.
4. **`Step4_TryConnect()`** — Calls `ServerPAK::ResetSubSystems()`, `ServerConnector::ResetCVars()`, and `StartGameContext(&params)`.

Every new connect/disconnect increments `m_contractID`, automatically cancelling any stale in-flight HTTP or download callbacks.

---

## Custom Maps (`MapDownloader`)

- Maps are stored under **`%USER%/Downloads/Levels/<mapName>`**.
- Version tracking is stored in `%USER%/Downloads/Levels/<mapName>/crymp_version` (matches the `|<version>` suffix in the master API's `map` field).
- On startup and after extraction, `MapDownloader` rescans `%USER%/Downloads/Levels` and calls `CryPak::GetInstance().AddRedirect("Levels/" + mapName, "%USER%/Downloads/Levels/" + mapName)` so the engine opens downloaded maps transparently.
- Temporary `.zip` downloads are deleted after extraction.

> **For Server Developers:** Always bump the version suffix (`map|2`, `map|3`, …) when publishing an updated version of a custom map so clients re-download instead of skipping via `CheckMapExists && CheckMapVersion`.

---

## Cached Server PAKs (`FileCache` & `ServerPAK`)

### `FileCache` (`Code/CryMP/Client/FileCache.cpp`)
- Cache directory: **`%USER%/Downloads/Cache`**.
- Files are indexed in `%USER%/Downloads/Cache/index` (JSON with `files` map and `lru` array) and named by the **SHA-256 hash** of the URL/path.
- Downloads write to a unique temporary file first, then atomically rename upon HTTP `200 OK` with matching `Content-Length`.
- On client startup, entries older than **14 days** (`14 * 86400` seconds) are evicted.

> **Tip:** Put a version or hash in your `pak` URL (e.g., `?v=12` or `mypak-v12.pak`) whenever you update a server PAK, otherwise clients will reuse the cached copy until evicted.

### `ServerPAK` Lifecycle (`Code/CryMP/Common/ServerPAK.cpp`)
- **Mount (`Load`)** — Calls `CryPak::LoadServerPak(path)` (and unloads any previously mounted server PAK first).
- **Pre-connect (`ResetSubSystems`)** — Resets `GameObjectSystem`, post effects, particles/decals, broken game objects, dynamic entities, `ItemSharedParamsList`, `ItemSystem`, `WeaponSystem`, `MaterialEffects`, `VehicleSystem`, and reloads all registered entity class Lua scripts (loading `BasicEntity` and `Chickens` first, and explicitly **skipping `GUI`** because reloading it corrupts the Lua environment).
- **First loading progress (`OnFirstLoadingProgress`)** — Preloads vehicle `.cga` character instances into `m_cgaCache`, calls `CNanoSuit::ResetCachedMaterials()`, and forces shader reload via `r_ReloadShaders = 0x10` (`FRO_FORCERELOAD`).
- **Disconnect (`OnDisconnect`)** — Resets script timers, clears item geometry/sound caches, and unmounts the server PAK.

### Hosting a Server PAK on the Server
Pass `-pak <path/to/server.pak>` on the dedicated server command line. `Server::Init` loads it before `CGame::Init` and resets `GameObjectSystem`.

---

## `CryPak` Priority & Path Redirects

The custom `CryPak` replacement (`Code/CrySystem/CryPak.h` / `.cpp`) resolves overlapping files using three priority tiers (lowest → highest):

1. `Priority::NORMAL` — Standard game/mod PAKs
2. `Priority::CLIENT_PAK` — Embedded CryMP client PAK (`RESOURCE_INTERNAL_PAK`)
3. `Priority::SERVER_PAK` — Active server PAK (**highest priority**; mounted under root `"Game"`)

Because `SERVER_PAK` has the highest priority, files inside a server PAK override both base game assets and embedded CryMP assets (for example, overriding default scripts, materials, or `Libs/TimeOfDay/*.xml` presets).

### Virtual Path Redirects
- `CryPak::AddRedirect(path, newPath)` maps a virtual path (e.g., `"Levels/multiplayer/ps/mymap"`) to another location (e.g., `"%USER%/Downloads/Levels/multiplayer/ps/mymap"`).
- `AddRedirect` refuses to replace a more specific existing redirect node and logs an error; `RemoveRedirect(path)` cleans one up.
- Remember that paths inside a server PAK are rooted at `"Game"`, so reference them without a leading `Game/` prefix (e.g., `"textures/ads/banner.dds"` or `"Libs/TimeOfDay/storm.xml"`).
