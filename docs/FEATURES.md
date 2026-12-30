# Feature mapping

TrueSeason — a Calcite port of RealChunk (beta 0.8.0, MC 26.3 Fabric) as a
native Calcite WASM plugin.

## Implemented

### Commands / config
- `/season length <days>` runtime season length, persisted
- `/season hold` / `/season resume`
- `/season freezing <on|off>` with config `freezing` key
- Named storms (16 names, broadcast)
- `/season storm off` ends an active gale/blizzard
- `/season status`, `/season help`, `/season set`, `/season wind`,
  `/season timelapse`, `/season reload`, `/season pack`, `/season debug`
- Config/state persisted to `plugins/realchunk/config.toml`

### World simulation
- Biome exclusion via surface-block heuristics (desert/jungle/savanna
  grounds get no seasons)
- Delayed leaf fall: cut trunk drops crown on next gust/gale (2-min ring)
- Snowdrifts (winter) / leaf piles (other seasons) behind fences/walls/iron
  bars
- Summer: grass stays green near water/shade; shallow ponds evaporate
- Greenhouse crops grow under roofs; flat-roof break generalized to any
  plank/slab; roof warning action bar at 7 layers
- Avalanches: snow ≥2 layers on treeless slope with 2+ block drop slides one
  layer downhill (3× chance in blizzard)
- Dunes: sand-only; winter snow also moves when enabled; calm-weather speed
  cut; fences/walls block drift; `/season dunes area <x> <z> <r>|off`
- Lightning-rod protection (radius 4) gates summer fire ignition
- Burned-ground regrowth: scorch marks regrow grass in spring
- Nether heat: shallow water boils to steam with smoke particles
- Wind config completeness: fixed items gated by `en_items`; loose items
  sheltered when no sky above
- Global chunk simulation: all loaded chunks simulated round-robin, not
  player-proximity only

### Crossplay resource packs
- Java packs (`pack_format 104`, MC 26.4.1) + Bedrock `.mcpack`s: fall
  autumn leaves, winter frost leaves (9 species)
- Published via `resource_pack_publish` (zip source), tracked with
  `resource_pack_list`
- On `player_join`: clickable Java + Bedrock download links from
  `resource_pack_url`
- `/season pack [season]` manual links; status shows published packs

### Fix — timelapse stack underflow
- `/season timelapse` used to underflow the 64 KiB wasm stack: the host does
  not restore `__stack_pointer` between `on_call`s, so a trap unwound without
  running epilogues, leaked SP downward, and cascaded into `0x100000XXX`
  out-of-bounds faults. Fixed by restoring wasm global 0 to the stack base
  (`0x10000`) at `calcite_v1_on_call` entry when the entry SP is below the
  healthy baseline.
- Verified: a full 1200-tick year runs Spring→Summer→Fall→Winter→Spring with
  0 traps/panics.

## Feature mapping

| RealChunk feature | Calcite implementation | Status |
| --- | --- | --- |
| 7-day seasons, 28-day year, late-summer start, config length/override | Season clock over `world_state.day`, action-bar season/day/temp/wind display, `/season set`, `/season timelapse` | Supported (action bar replaces client HUD) |
| Wind direction, gusts, gales, fall gales | Global wind model, periodic gusts and 2–4 minute gales, `/season wind`, `/season storm gale` | Supported |
| Wind on elytra, thrown items, ice/blue ice | `entity_set_velocity` from player NBT `FallFlying`; `projectile_launch` velocity drift; ice push unless sneaking | Supported |
| Torches blow off, lanterns stay | Exposed torches removed on gale, saved and restored after storm; lanterns ignored; item drop entity spawned downwind | Supported (item drop depends on vanilla item NBT) |
| Wooden doors open/close, iron doors stay, bells ring | Gale toggles open state of exposed non-iron doors and closes them after storm; bell sound | Supported |
| Cut trunk loses leaves; fall leaves fall | Log break queues leaf removal; fall thins exposed leaves with falling-leaf particles | Supported (block removal, not client color tint) |
| Delayed leaf fall after cutting | `block_break` notes the trunk; the crown drops on the next gust/gale | Supported |
| Snowdrifts / leaf piles behind walls | Lee-side `snow` (winter) or leaf litter behind fences/walls/iron bars in wind | Supported |
| Biome exclusions (desert/jungle/savanna) | Surface-block heuristics (sand/terracotta, coarse dirt/podzol, jungle/acacia logs+leaves) | Supported (approximate) |
| Avalanches | Snow ≥2 layers on treeless slope with 2+ block drop slides one layer downhill, 3× in blizzard | Supported (slope slides only) |
| Greenhouse crops | Crops grow under any roof in winter; roof warning action bar at 7 layers | Supported |
| Summer ponds evaporate; grass green near water | Shallow pond evaporation; `near_water_or_shade` keeps grass green | Supported |
| Lightning-rod protection | Fires only ignite with no rod within radius 4 | Supported |
| Burned ground regrows | Scorch marks regrow grass in spring | Supported |
| Nether water boiling | Shallow water near nether players boils to steam with smoke particles | Supported |
| Seasonal visuals (fall/winter) | Java resource packs + Bedrock `.mcpack`s (autumn/frost leaf textures, 9 species), published at runtime, links offered on join and via `/season pack` | Supported (textures only; no sky/fog restyle) |
| Chickens, loose items, dead bushes in gale | Box entity scan applies wind velocity; dead bushes hop downwind | Supported |
| Snow stacking, roofs breaking at 8 layers, snow melting from sun/spring/heat | `snow[layers=1..8]` accumulation, plank/slab roof collapse, heat/spring melt, snow-block meltwater | Supported |
| Blizzards, freezing damage, hunger drain, warnings | Winter blizzard schedule + weather control, exposed-player `freeze` damage, food drain, shelter/heat/leather check, one-minute warnings | Supported |
| Ice freezing from shore, sprint cracking, magma-open water | Winter water→ice near shore/blizzard with magma check; sprinting on ice cracks it; spring/summer ice→water | Supported |
| Spring floods | Snow blocks melt into water; river/water spreading is vanilla's | Supported (approximate) |
| Summer drought/fires | Grass→dry grass, thunder ignition, wind-driven fire spread through vegetation only; houses/villages protected | Supported |
| Moving dunes/snow/leaf drifts | Windward erosion + downwind lee deposition, 15-block limit, water/obstacle guard, open-sky room guard, `dunes` toggle (off by default) | Supported (`/season dunes`, no custom gamerule API) |
| Temperature model, heat rising through blocks/copper, roofs melt, smoke, thermals, lava/sand glass, magma ocean strips | Local heat-source sampling with vertical weighting, copper flood, roof/snow melt, campfire smoke particles, elytra thermals, lava→glass, Nether heat ambient | Supported (per loaded chunk) |
| Skeleton→stray in blizzard, zombie→husk in summer | Entity box scan converts exposed mobs via spawn/remove | Supported (best effort) |
| Leaf color transition down mountains, custom HUD/world map, custom particles, custom blocks/items, seasonal crop growth blocking | Client-side rendering/game rules not available through server plugin API | Not ported; see `LIMITATIONS.md` |
