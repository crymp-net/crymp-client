# Skins, Health & Entity Triggers

This page covers the lightweight server-controlled features introduced in CryMP `v27` that do not have their own dedicated page: **item/weapon skins**, **remote actor health bars**, the **archetype loader**, **magic spawn entity names**, and the **custom hand grip registry**.

---

## Weapon & Item Skins (`CItem::CheckSkin`)

In `Code/CryGame/Items/Item.cpp` (and called from `ItemView.cpp`), CryMP checks entity-scoped SynchedStorage keys to apply a custom material to any `CItem` (weapon, equipment, etc.):

| Entity Key | View Mode | Description |
| :--- | :--- | :--- |
| `1001` | `eIVM_FirstPerson` | Material path applied when rendered in first-person view |
| `1002` | Third-person / world | Material path applied when rendered in third-person or dropped view |

When the stored material path differs from `m_skin`, the client loads it via `IMaterialManager::LoadMaterial` and applies it with `pEntity->SetMaterial(pMaterial)`. If the material cannot be found, a warning is logged (`Couldn't find material '<path>'`).

### Server-Side Lua Example

```lua
local function SetWeaponSkin(weaponEntityId, fpMaterial, tpMaterial)
    if fpMaterial then
        g_gameRules.game:SetSynchedEntityValue(weaponEntityId, 1001, fpMaterial)
    end
    if tpMaterial then
        g_gameRules.game:SetSynchedEntityValue(weaponEntityId, 1002, tpMaterial)
    end
end

-- Example using a material bundled in the server PAK
local item = player.inventory:GetCurrentItem()
if item then
    SetWeaponSkin(
        item.id,
        "Objects/Weapons/US/SCAR/scar_gold_fp.mtl",
        "Objects/Weapons/US/SCAR/scar_gold_tp.mtl"
    )
end
```

### Creating Dynamic Materials Client-Side

If you only ship a texture (`.dds`) rather than a full `.mtl`, you can create a material at runtime on the client using [CPPAPI](CPPAPI-Reference) (for example, via [RPC `Execute`](RPC-System.md)):

```lua
CPPAPI.CreateMaterialFromTexture("my_custom_skin", "textures/skins/scar_camo.dds")
-- or override a specific character attachment:
CPPAPI.SetAttachmentMaterial(playerId, 0, "helmet", "Objects/Characters/custom_helmet.mtl")
```

> **Note:** `CreateMaterialFromTexture` clones `Materials/Decals/Default` and sets `EFTT_DIFFUSE`. It does not return the material or overwrite an existing material of the same name.

---

## Remote Health Bars (`CHealthManager`)

In vanilla Crysis MP, remote players' exact health values are not serialized to other clients. CryMP `v27` adds `CHealthManager` (`Code/CryMP/Client/HealthManager.h` / `.cpp`), which is queried by `HUDTagNames.cpp` when `mp_healthBars 1` is enabled.

### Resolution Order for `CHealthManager::GetHealth(actor)`

1. Local actor → `pActor->GetHealth()`
2. Dead actor (`pActor->GetHealth() <= 0`) → `0`
3. SynchedStorage entity key **`901`** (`int` first, then `float`)
4. Cached last known value for that actor
5. Default fallback: `100`

### Server-Side Lua Example

The built-in SafeWriting plugin (`SSMs/SafeWriting/CryMP-Server/AdditionalScripts/HealthBars.lua`) shows the canonical pattern:

```lua
HealthBars = {}

function HealthBars:UpdatePlayer(player)
    g_gameRules.game:SetSynchedEntityValue(player.id, 901, math.max(0, player.actor:GetHealth()))
end

LoadPlugin(HealthBars)
```

Remember to also set `mp_healthBars 1` in `server.cfg` (or dynamically via CVar).

---

## Dynamic Entity Archetype Loader

`Client::OnBeforeSpawn` (`Code/CryMP/Client/Client.cpp`) intercepts entity spawns whose name starts with `*`:

```text
*<archetypeName>|<actualEntityName>
```

- On **both server and client**, it calls `gEnv->pEntitySystem->LoadEntityArchetype(archetypeName)`.
- On the **client** (`!gEnv->bServer`), it strips the `*<archetypeName>|` prefix so the entity keeps `<actualEntityName>`.
- On the **server**, if the archetype is not found, `OnBeforeSpawn` returns `false` and **cancels the spawn**.

### Lua Example

```lua
System.SpawnEntity({
    class = "BasicEntity",
    name = "*my_arch.props.crate_explosive|Crate_01",
    position = { x = 512, y = 512, z = 40 },
})
```

---

## Magic Spawn Entity Name Triggers (`Pak/CryMP/Scripts/Client.lua`)

The client's `OnSpawn` callback inspects entity names and applies effects automatically (no RPC required):

### Global Triggers
These move the spawned entity to `{ x = 256, y = 256, z = 4096 }` and apply the layer to all existing entities **and** future spawned entities (tracked in `localState.ACTIVE_LAYERS`):

| Exact Entity Name | Effect |
| :--- | :--- |
| `frozen:all` | Applies `MASK_FROZEN` (`1`) — automatically swapped to `MASK_DYNFROZEN` (`8`) on vehicles so they remain drivable |
| `dynfrozen:all` | Applies `MASK_DYNFROZEN` (`8`) |
| `wet:all` | Applies `MASK_WET` (`2`) |
| `cloak:all` | Applies `MASK_CLOAK` (`4`) |

### Per-Entity Triggers

| Entity Name Prefix | Effect |
| :--- | :--- |
| `fx:<effectName>` | Spawns particle effect `<effectName>` at the entity's position/direction (scale `1`) and moves the dummy entity to `{ 256, 256, 4096 }` |
| `frozen:<suffix>` | Applies `MASK_FROZEN` (`1`) to this entity only |
| `dynfrozen:<suffix>` | Applies `MASK_DYNFROZEN` (`8`) to this entity only |
| `wet:<suffix>` | Applies `MASK_WET` (`2`) to this entity only |
| `cloak:<suffix>` | Applies `MASK_CLOAK` (`4`) to this entity only |

Additionally, any entity whose class is `CustomAmmoPickup` automatically has `ENTITY_FLAG_CASTSHADOW` cleared on spawn.

---

## Custom Hand Grip Registry (`HandGripRegistry`)

CryMP `v27` adds `HandGripRegistry` (`Code/CryMP/Client/HandGripRegistry.h` / `.cpp`) to control IK hand placement and first-/third-person hold offsets when players pick up objects or vehicles (`mp_pickupObjects` / `mp_pickupVehicles`).

- Lookup key: CGF file path in entity slot `0`, falling back to entity class name (e.g., `"Asian_aaa"`, `"Asian_apc"`).
- Default definitions are loaded at client startup from `Pak/CryMP/Scripts/HandGripData.lua`.
- Server scripts or client mods can load/append entries via `CPPAPI.CreateHandGripData(entriesTable, dontClear)`:
  - `dontClear` defaults to `false` (clears existing registry before loading). Pass `true` to preserve existing entries and append/override only the specified keys.
- While holding an object, client Lua can tweak offsets live with `actor:SetHeldObjectOffsets({ posOffset_FP = {...}, posOffset_TP = {...} })` (`Code/CryGame/Actors/ScriptBind_Actor.cpp`).

### Example

```lua
CPPAPI.CreateHandGripData({
    {
        key = "objects/library/props/custom_crate.cgf",
        hasL = true,
        hasR = true,
        L = { x = -0.30, y = -0.10, z = 0.25 },
        R = { x =  0.30, y = -0.10, z = 0.25 },
        posOffset_FP = { x = 0.0, y = 0.1, z = 0.0 },
        posOffset_TP = { x = 0.2, y = 0.0, z = 0.0 },
    }
}, true) -- true = keep existing default entries
```
