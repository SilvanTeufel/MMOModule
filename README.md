# MMOModule

A Third-Person / First-Person / VR **MMO layer** for the
[RTSUnitTemplate](https://teufel-engineering.com/) framework for **Unreal Engine 5.8**.

It turns the RTS unit stack into a WoW-style online RPG: a persistent player
character with levels, gear, quests, parties, guilds, trading, dungeons and PvP —
all server-authoritative and built on **Mass Entity** locomotion with client
prediction + server reconciliation.

- **Author:** Silvan Teufel — <https://teufel-engineering.com/>
- **Docs / Wiki:** <https://wiki.teufel-engineering.com/>
- **Engine:** UE 5.8.0 · **Platform:** Win64 · Beta
- **License:** Source-available, free for non-commercial use, paid for commercial use — see [`LICENSE.txt`](./LICENSE.txt).

> This repository contains the **`Source/`** tree of the MMOModule plugin (C++).
> The `.uplugin`, `Config/` and `Content/` assets live in the parent plugin
> folder and are required at runtime (see *Installation*).

---

## Requirements

The MMOModule **does not modify** its host plugins — it reuses their public API
and content read-only. You must have these enabled:

| Plugin              | Role                                                        |
|---------------------|-------------------------------------------------------------|
| **RTSUnitTemplate** | Unit/Mass/GAS base (`AUnitBase`, attributes, spawn recipe). |
| **WeaponModule**    | Weapons, gold wallet, store items, abilities.               |
| GameplayAbilities   | GAS abilities & attribute sets.                             |
| MassGameplay        | Entity-driven locomotion & replication.                     |
| XRBase              | VR module (`MMOModuleVR`).                                   |
| ReplicationGraph    | Scalable network relevancy.                                 |
| AnimToTexture       | Vertex animation for distant players.                       |
| Niagara, OpenXR, EnhancedInput | Effects, headsets, input.                       |

Unreal Engine **5.8.0**, Win64. A **source-built engine** is needed to compile a
dedicated **Server** target (the launcher/binary engine cannot).

---

## Modules

| Module          | Type    | Notes                                                  |
|-----------------|---------|--------------------------------------------------------|
| `MMOModule`     | Runtime | Core gameplay — all systems below.                     |
| `MMOModuleVR`   | Runtime | VR pawn/interaction layer (Editor/Client/Game only).   |
| `MMOModuleTests`| DeveloperTool | Automation and load tests, see `Docs/ExampleContent.md`. |

---

## Feature Overview

All systems are implemented as replicated `UActorComponent`s on
`AMMOPlayerCharacter` (or dedicated actors), server-authoritative, with the HUD
(`AMMOHUD`, Canvas) drawing over the verified logic. Source subfolders under
`MMOModule/`:

- **Characters / Controller / PlayerState** — `AMMOPlayerCharacter`
  (→ `AUnitBase`), `AMMOPlayerController` (input; keys are rebindable, see `FMMOControls`).
- **Progression** — XP-on-kill (proximity kill-credit), levels raise
  `DefaultMaxHealth`/`Mana` (survive death), XP/level HUD.
- **Abilities** — each has a `UMMOAbilityVisual`: montages per weapon style and freely combined layers of
  Niagara, mesh material, decal, light and sound, shown by `UMMOEffectSubsystem` on clients.
- **Inventory / Items / Store** — 8 equip slots around a live 3D figure, 30 bag slots (`BaseBagSlots`),
  item rarities, level requirements, tooltips, potions, vendors & sell-back,
  weighted loot drops (`DT_MMOItems`).
- **Quests** — kill / collect / talk-to / escort objectives, quest chains,
  reward choice, escort NPCs, quest markers & compass, optional LLM-generated
  quest text (local or Gemini Flash), quest persistence.
- **Party** — groups, shared quest progress, group loot (Free-for-All /
  Round-Robin distribution).
- **Classes / Talents** — six classes chosen by the weapon (sword, shield, dagger, ranged, mage, healer), each with a
  class bar, a buff/debuff bar and three subclasses; general talents on top (`UMMOClassData`).
- **Status** — buffs, debuffs and crowd control with effects, shown on the target frame (`Status/`).
- **Contracts** — a quest board that builds ranked quests (F–S) from the spawners of the map and the level of their mobs.
- **Guild** — persistent, ranked (Member/Officer/Leader) guilds: create,
  invite, promote, roster, disband; persisted across sessions.
- **Trade** — secure player-to-player **escrow** trading (items + gold, dual
  confirm, safe on cancel/logout).
- **Combat / Duel** — PvP duels between players (shared-team hostility opt-in).
- **Achievements** — kill/quest/duel achievements, unlockable titles.
- **Dungeon** — `AMMODungeon` wave encounter: waves → boss → party reward.
- **Instances** — private dungeons per party and a rated arena (1v1, 2v2, 3v3, Elo matchmaking) in their own layer
  of the same server process (`UMMOInstanceSubsystem`); group finder at the inn.
- **Train** — a clock-driven train with stations that players ride (`AMMOTrain`).
- **Map** — world map and minimap with places, areas and quest targets.
- **Spawning** — `AMMOMobSpawner` zones with respawning mobs (RTS runtime-spawn
  recipe) that return home beyond `LeashRadius` and are removed while no player is within `MobSleepRadius`. Needs a navmesh saved with the map.
- **Mounts** — `AMMOMount`: rideable, drivable (seats for passengers) and flying mounts, predicted on the
  rider's client; abilities are blocked while mounted.
- **Visual** — equipment painted by material data, optionally with 3D parts (`FMMOItemPart`); own and near players are skeletal, the
  rest are instances with vertex animation (`UMMOCrowdSubsystem`). Mobs take part through `UMMOCrowdBodyComponent`.
- **World** — `AMMOItemPickup` (interact with F).
- **Persistence** — `UMMOPersistenceComponent` + `USaveGame`: level, XP, gear,
  bag, quests, talents, guild, achievements/titles restored on login
  (delta-fold / strip+reequip so restore is idempotent). Up to eight characters per account, checksums, timed backups.
- **Net / Mass** — Mass-driven player movement with client prediction & server
  reconciliation; `ReplicationGraph`-friendly. Bodies have no collision: the movement step itself tests
  against static shapes that block pawns, identically on client and server (`bWallsBlock`).
- **Zone / Settings / System / GameModes / GameStates** — zone-per-process
  server setup, project settings, subsystems.

---

## Networking Model

Every mutation goes through a `UFUNCTION(Server, Reliable)` RPC; state is
replicated via `DOREPLIFETIME` (private data — pending invites, bag contents,
trade offers, toasts — via `COND_OwnerOnly`; shared data — party/guild id,
titles, duel opponent — to everyone). Player transforms use Mass client
prediction; **do not** send `FVector2f` over an RPC (serializes incorrectly —
pack as two floats).

> **Multiplayer testing:** a true over-the-wire test needs a networked PIE
> session (**Number of Players ≥ 2**, **Net Mode = Play As Listen Server**), or a
> dedicated server on a source-built engine.

---

## Installation

1. Place the full plugin at `YourProject/Plugins/MMOModule/` (this `Source/`
   tree plus the plugin's `MMOModule.uplugin`, `Config/`, and `Content/`).
2. Ensure `RTSUnitTemplate` and `WeaponModule` are present and enabled.
3. Regenerate project files and build the editor target, e.g.:

   ```
   "…/UE_5.8/Engine/Build/BatchFiles/Build.bat" YourProjectEditor Win64 Development ^
     -Project="…/YourProject.uproject" -WaitMutex -FromMsBuild
   ```

4. Enable **MMOModule** in *Edit → Plugins* and restart the editor.

---

## Repository Layout

```
Source/
├── LICENSE.txt              Source-available license (free non-commercial / paid commercial)
├── README.md                This file
├── MMOModule/               Core runtime module
│   ├── MMOModule.Build.cs
│   ├── Public/…             (Abilities, Achievements, Characters, Combat,
│   │                         Dungeon, Guild, Inventory, Party, Persistence,
│   │                         Progression, Quests, Talents, Trade, UI, …)
│   └── Private/…
├── MMOModuleTests/          Automation and load tests
└── MMOModuleVR/             VR module
    ├── MMOModuleVR.Build.cs
    ├── Public/…
    └── Private/…
```

---

## License

Source-available, the same model as RTSUnitTemplate and WeaponModule. Copyright © 2026 Silvan Teufel / Teufel-Engineering.com.

* **Free for non-commercial use:** personal, educational and other projects that earn nothing.
* **Paid for commercial use:** a project that earns money in any way needs a commercial license.
* **No resale** of the source code or the assets as a plugin, template, asset pack or tool, modified or not.

The complete terms are in [`LICENSE.txt`](./LICENSE.txt). RTSUnitTemplate, WeaponModule and Unreal Engine are licensed separately.
