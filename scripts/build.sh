#!/usr/bin/env sh
# Build TrueSeason from source into build/trueseason.calcite.
# Requires the Calcite WASM toolchain (clang targeting wasm32 + wasm-ld),
# plus python3/zip. Set CALX_TOOLCHAIN to override the clang directory.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

TOOLCHAIN=${CALX_TOOLCHAIN:-"$HOME/.calx/toolchain/bin"}
CLANG=${CLANG:-"$TOOLCHAIN/clang"}
WASM_LD=${WASM_LD:-wasm-ld}
CALCITE=${CALCITE:-calcite}

if [ ! -x "$CLANG" ]; then
    echo "clang not found at $CLANG (set CALX_TOOLCHAIN)" >&2
    exit 1
fi

mkdir -p build

# Regenerate embedded resource packs only when asked or missing.
if [ "${BUILD_PACKS:-0}" = "1" ] || [ ! -f src/packs_data.h ]; then
    python3 packs/build_packs.py
fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

"$CLANG" --target=wasm32 -O2 -nostdlib -c src/mini_libc.c -o "$TMP/rc_mini.o"
"$CLANG" --target=wasm32 -O2 -nostdlib -c src/trueseason.c -Isrc -Iinclude -o "$TMP/rc.o"

"$WASM_LD" --no-entry \
    --export=calcite_v1_plugin_abi \
    --export=calcite_v1_on_load \
    --export=calcite_v1_on_unload \
    --export=calcite_v1_on_call \
    --allow-undefined \
    -o build/plugin.wasm "$TMP/rc.o" "$TMP/rc_mini.o"

rm -f build/trueseason.calcite
mkdir -p "$TMP/package/assets"
cp plugin.toml "$TMP/package/plugin.toml"
cp build/plugin.wasm "$TMP/package/plugin.wasm"
cp docs/DESCRIPTION.md "$TMP/package/assets/description.md"
if command -v "$CALCITE" >/dev/null 2>&1 || [ -x "$CALCITE" ]; then
    "$CALCITE" --pack-plugin "$TMP/package"
    cp "$TMP/package.calcite" build/trueseason.calcite
else
    echo "warning: calcite CLI not found (set CALCITE=/path/to/calcite); using zip fallback — the plugin store requires calcite --pack-plugin" >&2
    (cd "$TMP/package" && zip -q -r "$ROOT/build/trueseason.calcite" plugin.toml plugin.wasm assets/description.md)
fi

echo "Built build/trueseason.calcite"
