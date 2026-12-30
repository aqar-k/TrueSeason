# TrueSeason

A native server plugin for [Calcite](https://calcitemc.com) that adds realistic
seasons, wind, moving dunes and temperature. Inspired by
[RealChunk](https://realchunk.com/). Works for both **Java** and **Bedrock
(Geyser)** players with no client mods.

![preview](assets/thumbnail.png)

## Features

- **Seasons** — 7-day seasons / 28-day year by default, configurable length,
  hold/resume, override by day, and a `/season timelapse` that fast-forwards a
  full year while boosting the world simulation.
- **Global world simulation** — every loaded chunk is simulated round-robin
  (spawn chunks, force-loaded chunks, player-loaded chunks), not just around
  players. Includes:
  - winter snow stacking, ice freezing, blizzards, freezing damage, roof snow
    collapse at 8 layers, snowmelting in spring and near heat
  - spring ice/snow melt, burned-ground regrowth, stripped-tree crown regrowth
  - summer drought grass, shallow-pond evaporation, lightning fires
  - fall leaf thinning/falling leaves
  - moving dunes/snow/leaf drifts (off by default; per-area confinement for
    map makers)
  - avalanches on steep snow slopes, snowdrifts/leaf piles behind walls
  - heat sources melting nearby snow, copper heat conduction, campfire smoke,
    lava→glass, Nether heat ambient
  - mob swaps (skeleton→stray in blizzards, zombie→husk in summer)
- **Wind model** — drifting wind direction, gusts, named gales, exposed
  torches blowing off (restored after the storm), wooden doors blowing
  open/closed, elytra/entity/item wind effects.
- **Seasonal weather** — winter snow/rain and blizzards, spring showers,
  summer dry, fall mostly clear.
- **Seasonal visuals** — generated Java resource packs (zip) and Bedrock
  `.mcpack`s for fall and winter leaf textures. Published at runtime with
  download links offered on join and via `/season pack`.

See [`docs/FEATURES.md`](docs/FEATURES.md) for the full feature list and
[`docs/LIMITATIONS.md`](docs/LIMITATIONS.md) for what the Calcite WASM API
does not allow.

## Requirements

- Calcite server (plugin API version 1.24, tested on MC 26.4.1).
- Java and/or Bedrock (Geyser) clients.

## Installation

1. Download `build/trueseason.calcite` from this repository (or build it — see
   below).
2. Copy it into your Calcite server's `plugins/` folder as
   `trueseason.calcite` (plugin id `trueseason`).
3. Allow the plugin to run globally:
   - add `trueseason` to `trusted-plugins` in `calcite.properties`
   - grant the declared capabilities in `plugins/capabilities.toml`
     (`events`, `commands`, `world_write`, `whole_world`, `persistence`)
4. Restart the server, or run `/plugin reload trueseason`.

On first tick the plugin writes its config/state to
`plugins/trueseason/config.toml`.

## Commands

`/season` — permission node `trueseason.use` (op level 2 by default):

| Command | Description |
| --- | --- |
| `/season status` | Current season, day, year, weather, chunk count, published packs |
| `/season help` | In-game command help |
| `/season set <spring\|summer\|fall\|winter> [0-100]` | Jump to a season/day |
| `/season length <days>` | Days per season (year = 4×) |
| `/season hold` / `/season resume` | Freeze or resume the season clock |
| `/season storm <gale\|blizzard> [seconds]` | Trigger a storm |
| `/season storm off` | End an active storm |
| `/season blizzards <on\|off>` | Toggle blizzards (off ends one immediately) |
| `/season wind <north\|east\|south\|west\|degrees>` | Set wind direction |
| `/season timelapse` | Fast-forward one year |
| `/season dunes <on\|off>` | Enable/disable moving dunes |
| `/season dunes area <x> <z> <radius>\|off` | Confine dunes to an area |
| `/season freezing <on\|off>` | Toggle player freezing damage |
| `/season pack [season]` | Download links for seasonal resource packs |
| `/season reload` | Reload config/state from disk |
| `/season debug <x> <z> [passes]` | Admin diagnostic: simulate a loaded chunk |

## Resource packs

`packs/build_packs.py` generates the fall/winter leaf texture packs for Java
(`pack.mcmeta`, resource pack format 104 for MC 26.4.1) and Bedrock
(`.mcpack` manifest; a root `pack.mcmeta` is included because Calcite's
publish check requires it and Bedrock ignores it), and embeds them into
`src/packs_data.h` as C arrays. The plugin publishes all four at startup
(`resource_pack_publish`), tracks them with `resource_pack_list`, and offers
per-season download links on join via `resource_pack_url`. `/season pack
[season]` resends the links; `/season status` shows which packs are published.

Prebuilt packs are checked into `packs/out/`. Java packs ship untinted leaf
models (`cube_all` overrides) so authored colours render identically on
vanilla and Sodium without relying on colormap support.

## Building from source

Requires the Calcite WASM toolchain (`clang` targeting wasm32 + `wasm-ld`),
plus `python3` and `zip`. Set `CALX_TOOLCHAIN` if clang is not under
`~/.calx/toolchain/bin`.

```sh
./scripts/build.sh            # builds build/trueseason.calcite
BUILD_PACKS=1 ./scripts/build.sh  # also regenerate packs_data.h + packs/out
```

The script runs:

```sh
clang --target=wasm32 -O2 -nostdlib -c src/mini_libc.c -o rc_mini.o
clang --target=wasm32 -O2 -nostdlib -c src/trueseason.c -Isrc -Iinclude -o rc.o
wasm-ld --no-entry \
  --export=calcite_v1_plugin_abi --export=calcite_v1_on_load \
  --export=calcite_v1_on_unload --export=calcite_v1_on_call --allow-undefined \
  -o build/plugin.wasm rc.o rc_mini.o
mkdir -p package
cp plugin.toml package/ && cp build/plugin.wasm package/plugin.wasm
calcite --pack-plugin package          # writes package.calcite (rename to trueseason.calcite)
```

The bundle is packed with `calcite --pack-plugin`, which produces the archive
layout the Calcite plugin store expects. Set `CALCITE=/path/to/calcite` if the
CLI is not on `PATH`.

### Plugin manifest

`plugin.toml` declares:

```toml
id = "trueseason"
name = "TrueSeason"
version = "0.1.0"
api_version = "1.24"
capabilities = ["events", "commands", "world_write", "whole_world", "persistence"]
```

## Project layout

```
src/trueseason.c      plugin implementation
src/mini_libc.c      minimal libc shim for wasm32
src/packs_data.h     embedded resource-pack arrays (generated)
include/calcite_v1.h Calcite plugin API header
packs/build_packs.py seasonal pack generator
packs/out/           generated Java + Bedrock packs
scripts/build.sh     build script
docs/                feature list and limitations
build/               built plugin artifacts
assets/              README media
```

## Credits & license

Inspired by [RealChunk](https://realchunk.com/). Released under the
[MIT License](LICENSE).
