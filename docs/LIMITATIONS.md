# Limitations — not portable through the Calcite WASM API

These are features of the original RealChunk mod that cannot be reproduced by
a server-side WASM plugin. Each lists the reason and the approximation used instead (where
one exists).

## World / API limits
- **`live_biome` / biome-accurate rules** — WASM plugins cannot be granted the
  `live` capability ("only a native plugin can have the capability live").
  Surface-block heuristics are used instead.
- **Windswept biomes** (wind never stops there) — needs biome lookup; wind is
  global.
- **True per-block/air temperature field and numbers** — no temperature
  storage in the ABI; local heat-source sampling is used.
- **Full simulation of unloaded chunks** — simulation runs per loaded /
  force-loaded chunk only.
- **`/gamerule realchunk:moving_dunes`** — no gamerule registration API;
  `/season dunes` + `area` are used instead.
- **Advancement triggers** (blizzards, avalanches, thin ice, chimneys) — no
  custom advancement registration found.
- **Leather-boots-specific effects** — needs an equipment provider; any
  leather armor counts.
- **Crop dormancy in winter** — no control over vanilla random-tick growth;
  greenhouse growth is additive instead.

## Mob / entity behaviour
- **Cows seek shade at noon** — no mob AI control.
- **Bell rings → villagers flee home** — no villager AI control.
- **Entities ride up dunes instead of suffocating** — no dune-riding physics;
  sand placement simply avoids suffocating players where possible.
- **Saplings glide and plant in a row downwind on landing** — no item-entity
  landing hook.
- **Chicken on lead behaves like a kite** — no lead/ride control.
- **Two open doors draft blowing torches inside** — door-state pairing across
  walls is not feasible cheaply.
- **Avalanche triggers from snowball/explosion/sprint, melts-into-pond,
  buries house** — only slope-based slides are implemented.
- **Grain-by-grain dune growth/merging/splitting, small catching big** —
  erosion + lee deposition model instead (15-block travel limit).

## Client-side visuals / UI
- **Corner season HUD, press-N snow depth, settings GUI, credits screen,
  custom animations/rendering** — client-side mod features; action-bar display
  used instead.
- **Fall leaf color transition from mountain tops down** — needs client-side
  rendering; whole-world seasonal texture-pack swap is the crossplay-safe
  approximation.
- **Winter white overcast sky/fog** — Bedrock packs can't reliably restyle
  sky/fog; Java would need a core shader/data pack. Skipped; snow/leaf
  textures carry the winter look.
- **Stone near lava turns red visually** — client-side texture tint.
- **Village-specific torch/monster rules** — torches restore world-wide at
  gale end.
- **Preserve plants/rails under sand** — torches restore after storms; plants
  under sand are not restored.
- **Spring river/farm flooding row by row** — snowmelt water only; row-by-row
  flood is vanilla's job.

## Approximations kept
- Snowdrifts/leaf piles behind walls: single-block lee-side placement.
- Greenhouse crops: growth tick under any roof, not glass-specific.
- Roof warning: action bar at 7 layers ("1 more layer").
- Summer fires: vegetation-only spread, lightning-rod protected, dry-grass look.
- Blizzards: scheduled + random, named, endable via `/season blizzards off`.
- Seasonal look: fall/winter leaf texture packs (Java zip + Bedrock mcpack),
  offered on join and via `/season pack`.
- Chimney smoke accumulation: particles approximate.
- Steep roofs shedding snow to the front door: roof collapse at 8 layers only.

## Bedrock-compatible visuals approach
- Keep gameplay server-side; no custom blocks/items so Geyser works.
- Java pack: `pack.mcmeta` (`pack_format 104`) + `assets/minecraft/textures/block/*.png` overrides.
- Bedrock pack: `manifest.json` + `textures/blocks/*.png` (plus a root
  `pack.mcmeta`, which Calcite's publish check requires and Bedrock ignores).
- Packs built by `packs/build_packs.py` into `src/packs_data.h` (embedded in
  the wasm), published at runtime.
- Swap on join via clickable `resource_pack_url` links; mid-session swap needs
  a reconnect or manual download.
