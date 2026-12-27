# Advertising System

CryMP `v27` includes `CAdManager` (`Code/CryMP/Client/Advertising.h` / `.cpp`), which replaces diffuse textures on in-world sign brushes (`objects/library/props/signs/*`) with dynamic ad materials and collects viewership telemetry.

It runs only on clients when `ADS_ENABLED` is `true` and the session is multiplayer (or dev mode).

> **Important `v27` Build Caveat (`REMOTE_ADS` vs `ADS_REMOTE`)**
> `Advertising.cpp` has `// #define ADS_REMOTE` commented out, and the conditional compilation blocks check `#ifdef REMOTE_ADS` (a different macro name). As a result, in standard `v27` builds **remote HTTP ad fetching and remote ad PAK downloading are inactive**. Only **local SynchedStorage mode** (key `3001`) is active, and ad texture files referenced by `path` must already be available locally (typically bundled in the server PAK).

---

## SynchedStorage Keys

| Key | Constant | Type | Purpose |
| :--- | :--- | :--- | :--- |
| `3000` | `ADVERTISING_SERVER_TOKEN` | `string` | Identifier attached to collected viewership records and remote requests (when `REMOTE_ADS` is enabled) |
| `3001` | `ADVERTISING_SERVER_RESPONSE` | `string` | JSON payload defining ad groups and versions (used in standard `v27` builds) |

---

## JSON Payload Format (Key `3001`)

`CAdManager::LoadAds` parses the following JSON structure using `nlohmann::json`:

```json
{
  "resources": "",
  "groups": [
    {
      "id": "promo_summer",
      "viewId": "view_01",
      "versions": [
        {
          "id": "wide",
          "path": "textures/ads/promo_2x1.dds",
          "aspectRatio": 2.0
        },
        {
          "id": "square",
          "path": "textures/ads/promo_1x1.dds",
          "aspectRatio": 1.0
        }
      ]
    }
  ]
}
```

- `resources` is **required** (even if empty in local mode) because `LoadAds` unconditionally reads `ads["resources"].get<std::string>()`.
- `aspectRatio` is matched against the sign prop's expected ratio (must be within `< 0.5`).
- `path` is assigned to `EFTT_DIFFUSE` on a dynamically created material named `ad_<group.id>_<version.id>` (cloned from `Materials/Presets/MaterialTypes/clean/mat_wood` with `m_GlowAmount = 0.4f` and `MTL_FLAG_NON_REMOVABLE`).

### Server-Side Lua Example

```lua
local payload = json.encode({
    resources = "",
    groups = {
        {
            id = "myserver",
            viewId = "v1",
            versions = {
                { id = "banner", path = "textures/ads/myserver_2x1.dds", aspectRatio = 2.0 },
                { id = "square", path = "textures/ads/myserver_1x1.dds", aspectRatio = 1.0 },
            }
        }
    }
})

g_gameRules.game:SetSynchedGlobalValue(3000, "my-server-token")
g_gameRules.game:SetSynchedGlobalValue(3001, payload)
```

---

## How Signs Are Matched

`CAdManager::FindMaterialMapping` inspects `eERType_Brush` objects whose lowercase name starts with `objects/library/props/signs/`:

| Brush Prefix | Expected Aspect Ratio |
| :--- | :--- |
| `sign_` (excluding `sign_mp`), `de_zone`, `gas_station` | `2.0` |
| `auto_defense` | `4.0` |
| `corporate`, `advertising_sign_big_` | `1.0` |

Within the brush's multi-material, it searches sub-material names against the known ad layer list:
`usmilbaseb`, `usmilbase`, `rynsville`, `newfield`, `bordercontrol`, `bordercheck`, `forward`, `right`, `left`, `sign`, `research`.

Materials already prefixed with `ad_` are skipped during discovery. Every **30 seconds** (`AD_CYCLE_MAIN`), `CAdManager` re-cycles ads onto discovered signs in shuffled order.

---

## Viewership Collection Rules

Every **1 second** (`AD_CYCLE_VIEW_CHECK`) while displaying, `CollectViewership` checks each placed sign (skipped if the player's camera has been idle for `> 5.0` seconds):
1. Distance from camera must be `<= 65.0` meters.
2. Projected screen coordinates must lie inside `[0, 100]` and `z <= 1.0`.
3. Sign must face the camera (`dot <= -0.1`, with an exception for two-sided `sign_big_b.cgf`).
4. A raycast (`RayWorldIntersection`, skipping the local player and their vehicle) must hit that exact static render node.

In non-`REMOTE_ADS` builds, collected records are cleared on the next fetch cycle instead of being POSTed to `ADS_SERVER` (`https://crymp.org/adserve/api/v1/public/ads`).

---

## Client CVar

- `ads` (default `1`, `VF_NOT_NET_SYNCED`) — Used only inside `#ifdef REMOTE_ADS` blocks to let accounts with over 100 hours played opt out of remote ads.
