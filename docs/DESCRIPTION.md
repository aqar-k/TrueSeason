# TrueSeason

TrueSeason is a native server plugin for Calcite that adds realistic seasons, wind, moving dunes and temperature. Inspired by RealChunk. Works for both Java and Bedrock (Geyser) players with no client mods.

## Features

- **Seasons** — 7-day seasons / 28-day year by default, configurable length, hold/resume, day override, and `/season timelapse` to fast-forward a full year.
- **Global world simulation** — every loaded chunk is simulated round-robin, not just around players: winter snow stacking, ice, blizzards and freezing; spring snow/ice melt and regrowth; summer drought, pond evaporation and lightning fires; fall leaf thinning; moving dunes, avalanches, snowdrifts and leaf piles; heat-source snow melt, copper heat conduction, campfire smoke, lava-to-glass and Nether heat; skeleton→stray and zombie→husk swaps.
- **Wind model** — drifting wind, gusts, named gales, torches blowing off and restoring, wooden doors, elytra/item/entity wind.
- **Seasonal weather** — winter snow/rain and blizzards, spring showers, summer dry, fall mostly clear.
- **Seasonal visuals** — Java resource packs and Bedrock `.mcpack`s for fall/winter leaves, published at runtime with download links on join and via `/season pack`. Java packs work on vanilla and Sodium.

## Installation

1. Put `trueseason.calcite` in your server's `plugins/` folder.
2. Add `trueseason` to `trusted-plugins` in `calcite.properties`.
3. Grant capabilities in `plugins/capabilities.toml`: `events`, `commands`, `world_write`, `whole_world`, `persistence`.
4. Restart, or run `/plugin reload trueseason`.

## Commands

Use `/season help` in chat. Permission node: `trueseason.use` (op level 2 by default). Covers status, season/day set, season length, hold/resume, storms, blizzards, wind, timelapse, dunes and dune areas, freezing, pack links, reload, and debug simulation.

## Requirements

- Calcite server (plugin API 1.24, tested on MC 26.4.1)
- Java and/or Bedrock (Geyser) clients

## Links

- Source: https://github.com/aqar-k/TrueSeason
- License: MIT

Inspired by RealChunk (https://realchunk.com/). Not affiliated with RealChunk or Mojang.
