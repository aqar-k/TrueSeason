#!/usr/bin/env python3
"""Build TrueSeason seasonal resource packs and emit packs_data.h (C arrays).

Java packs target MC 26.4.1 (resource pack format 104, protocol 779).
Bedrock packs are .mcpack zips with a manifest.
"""
import io
import json
import os
import random
import struct
import uuid
import zipfile
import zlib

OUT = os.path.dirname(os.path.abspath(__file__))

SPECIES = [
    # (name, autumn base rgb, winter base rgb)
    ("oak_leaves", (198, 124, 48), (222, 232, 242)),
    ("birch_leaves", (214, 176, 64), (226, 234, 240)),
    ("spruce_leaves", (110, 116, 58), (206, 220, 232)),
    ("jungle_leaves", (96, 150, 64), (214, 226, 236)),
    ("acacia_leaves", (196, 88, 44), (224, 230, 238)),
    ("dark_oak_leaves", (170, 90, 40), (218, 228, 238)),
    ("mangrove_leaves", (182, 62, 44), (222, 228, 236)),
    ("cherry_leaves", (232, 164, 192), (236, 226, 234)),
    ("azalea_leaves", (200, 120, 50), (220, 230, 240)),
]


def png(w, h, rows):
    raw = b""
    for row in rows:
        raw += b"\x00" + b"".join(struct.pack("4B", *px) for px in row)

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    out = b"\x89PNG\r\n\x1a\n"
    out += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
    out += chunk(b"IDAT", zlib.compress(raw, 9))
    out += chunk(b"IEND", b"")
    return out


def leaf_png(base, seed, transparent=0.12):
    rnd = random.Random(seed)
    rows = []
    for y in range(16):
        row = []
        for x in range(16):
            if rnd.random() < transparent:
                row.append((0, 0, 0, 0))
                continue
            v = rnd.randint(-26, 26)
            r = max(0, min(255, base[0] + v + rnd.randint(-8, 8)))
            g = max(0, min(255, base[1] + v))
            b = max(0, min(255, base[2] + v))
            row.append((r, g, b, 255))
        rows.append(row)
    return png(16, 16, rows)


def java_pack(description, winter):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        meta = {
            "pack": {
                "description": description,
                "pack_format": 104,
                "min_format": 104,
                "max_format": 104,
            }
        }
        z.writestr("pack.mcmeta", json.dumps(meta))
        for i, (name, autumn, winterc) in enumerate(SPECIES):
            base = winterc if winter else autumn
            data = leaf_png(base, seed=1000 + i + (500 if winter else 0),
                            transparent=0.08 if winter else 0.12)
            z.writestr(f"assets/minecraft/textures/block/{name}.png", data)
            # Override the vanilla leaves model (which tints via biome foliage color)
            # with an untinted cube, so the authored seasonal colors render the same
            # on vanilla and Sodium without depending on colormap support.
            model = {
                "parent": "minecraft:block/cube_all",
                "textures": {"all": f"minecraft:block/{name}"},
            }
            z.writestr(f"assets/minecraft/models/block/{name}.json", json.dumps(model))
    return buf.getvalue()


def bedrock_pack(name, description, winter):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        manifest = {
            "format_version": 2,
            "header": {
                "name": name,
                "description": description,
                "uuid": str(uuid.uuid4()),
                "version": [1, 0, 0],
                "min_engine_version": [1, 26, 0],
            },
            "modules": [
                {
                    "type": "resources",
                    "uuid": str(uuid.uuid4()),
                    "version": [1, 0, 0],
                }
            ],
        }
        z.writestr("manifest.json", json.dumps(manifest))
        # Calcite's publish check wants a pack.mcmeta at the root; Bedrock ignores it.
        z.writestr("pack.mcmeta", json.dumps({"pack": {"description": description, "pack_format": 104}}))
        for i, (sp, autumn, winterc) in enumerate(SPECIES):
            base = winterc if winter else autumn
            data = leaf_png(base, seed=2000 + i + (500 if winter else 0),
                            transparent=0.08 if winter else 0.12)
            z.writestr(f"textures/blocks/{sp}.png", data)
    return buf.getvalue()


def c_array(varname, data):
    lines = [f"static const unsigned char {varname}[] = {{"]
    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        lines.append("    " + ",".join(str(b) for b in chunk) + ",")
    lines.append("};")
    lines.append(f"static const unsigned int {varname}_len = {len(data)}u;")
    return "\n".join(lines)


def main():
    packs = {
        "rc_fall_java": java_pack("TrueSeason autumn leaves", False),
        "rc_winter_java": java_pack("TrueSeason winter frost leaves", True),
        "rc_fall_bedrock": bedrock_pack("TrueSeason Fall", "Autumn leaves for Bedrock", False),
        "rc_winter_bedrock": bedrock_pack("TrueSeason Winter", "Frost leaves for Bedrock", True),
    }
    os.makedirs(os.path.join(OUT, "out"), exist_ok=True)
    for key, data in packs.items():
        ext = ".mcpack" if "bedrock" in key else ".zip"
        with open(os.path.join(OUT, "out", key + ext), "wb") as f:
            f.write(data)
        print(key, len(data), "bytes")
    with open(os.path.join(OUT, "..", "src", "packs_data.h"), "w") as f:
        f.write("/* Generated by packs/build_packs.py - do not edit. */\n#ifndef PACKS_DATA_H\n#define PACKS_DATA_H\n\n")
        for key, data in packs.items():
            f.write(c_array(key, data))
            f.write("\n\n")
        f.write("#endif\n")
    print("wrote packs_data.h")


if __name__ == "__main__":
    main()