"""Check and inspect the engine sockets of every hull sheet in assets/art/manifest.json.

  python scripts/inspect_hull_sockets.py           contact sheets in out/engine-trail/, accent colour table
  python scripts/inspect_hull_sockets.py --check   exit 1 if a hull has no socket, more than 3, or one outside its frame
  python scripts/inspect_hull_sockets.py --write-colors   write `trail_color` on every enemy and boss hull

Sockets are `engine_sockets.texel_xy`: [x, y] in texels of one animation frame, origin at the top-left corner.
A socket marks the horizontal centre and top edge of the topmost row of a baked flame in frame 0 of the idle clip.
On the contact sheets each socket is a cyan cross on a frame scaled 8x (4x for bosses), with a texel ruler.
`trail_color` is the hull's accent (see `accent`) pushed to full brightness and at least 0.6 saturation, so an
additive trail in that hue does not look dull. Player hulls have none: they keep their own drawn dash plumes.
Run from the repo root.
"""
import colorsys
import json
import sys
from pathlib import Path

MANIFEST = Path("assets/art/manifest.json")
OUT = Path("out/engine-trail")
MAX_SOCKETS = 3
TRAIL_MIN_SATURATION = 0.6


def load_hulls():
    manifest = json.load(open(MANIFEST, encoding="utf-8"))
    return [r for r in manifest["sprites"] if "engine_sockets" in r]


def check(hulls):
    errors = []
    for r in hulls:
        sockets = r["engine_sockets"].get("texel_xy")
        anim = r.get("anim")
        if not anim:
            errors.append(f"{r['id']}: hull is not an animated sheet")
            continue
        fw, fh = anim["frame_size"]
        if not isinstance(sockets, list) or not sockets:
            errors.append(f"{r['id']}: no engine socket")
            continue
        if len(sockets) > MAX_SOCKETS:
            errors.append(f"{r['id']}: {len(sockets)} sockets, at most {MAX_SOCKETS}")
        for s in sockets:
            if not (isinstance(s, list) and len(s) == 2 and all(isinstance(v, (int, float)) for v in s)):
                errors.append(f"{r['id']}: socket {s!r} is not [x, y]")
            elif not (0 <= s[0] <= fw and 0 <= s[1] <= fh):
                errors.append(f"{r['id']}: socket {s} is outside its {fw}x{fh} frame")
    for e in errors:
        print("error:", e)
    print(f"{len(hulls)} hull sheets, {len(errors)} errors")
    return not errors


def frame(r, index=0):
    from PIL import Image

    im = Image.open(r["prepared"]).convert("RGBA")
    a = r["anim"]
    fw, fh = a["frame_size"]
    c = a["columns"]
    return im.crop(((index % c) * fw, (index // c) * fh, (index % c) * fw + fw, (index // c) * fh + fh))


def idle_frame(r):
    return r.get("clips", {}).get("idle", {}).get("from", 0)


def tile(r, index, scale):
    from PIL import Image, ImageDraw

    f = frame(r, index)
    fw, fh = f.size
    bg = Image.new("RGBA", f.size, (16, 20, 36, 255))
    bg.alpha_composite(f)
    t = bg.resize((fw * scale, fh * scale), Image.NEAREST)
    d = ImageDraw.Draw(t)
    for k in range(0, max(fw, fh) + 1, 4):  # ruler: a tick every 4 texels, numbered every 8
        d.line([(k * scale, fh * scale - 6), (k * scale, fh * scale - 1)], fill=(120, 120, 120, 255))
        d.line([(0, k * scale), (5, k * scale)], fill=(120, 120, 120, 255))
        if k % 8 == 0:
            d.text((k * scale + 2, fh * scale - 18), str(k), fill=(150, 150, 150, 255))
            d.text((8, k * scale - 5), str(k), fill=(150, 150, 150, 255))
    for x, y in r["engine_sockets"]["texel_xy"]:
        cx, cy = x * scale, y * scale
        d.line([(cx - 9, cy), (cx + 9, cy)], fill=(0, 255, 255, 255))
        d.line([(cx, cy - 9), (cx, cy + 9)], fill=(0, 255, 255, 255))
    d.text((3, 2), f"{r['id']} f{index} {fw}x{fh}", fill=(255, 255, 255, 255))
    return t


def contact_sheet(tiles, name, per=4):
    from PIL import Image

    w = max(t.width for t in tiles)
    h = max(t.height for t in tiles)
    n = len(tiles)
    o = Image.new("RGBA", (w * min(per, n), h * ((n + per - 1) // per)), (0, 0, 0, 255))
    for k, t in enumerate(tiles):
        o.paste(t, ((k % per) * w, (k // per) * h))
    OUT.mkdir(parents=True, exist_ok=True)
    o.save(OUT / name)
    print(OUT / name, o.size)


def draw_sheets(hulls):
    by = {r["id"]: r for r in hulls}
    small = [r for r in hulls if not r["id"].startswith("boss_")]
    tiles = [tile(r, idle_frame(r), 8) for r in small]
    # Every clip start of the sheets that swap clips, to see whether the flames move.
    for r in small:
        for name, clip in r.get("clips", {}).items():
            if name != "idle":
                tiles.append(tile(r, clip["from"], 8))
    for k in range(0, len(tiles), 8):
        contact_sheet(tiles[k:k + 8], f"texel_sockets_{k // 8 + 1}.png")
    bosses = [by[i] for i in sorted(by) if i.startswith("boss_")]
    for k in range(0, len(bosses), 4):
        contact_sheet([tile(r, idle_frame(r), 4) for r in bosses[k:k + 4]], f"texel_sockets_boss_{k // 4 + 1}.png")


def accent(r):
    """Mean colour of the largest of 12 hue bins over the saturated, bright, opaque texels of the whole sheet."""
    from PIL import Image

    bins = {}
    total = 0
    im = Image.open(r["prepared"]).convert("RGBA")
    for px in im.get_flattened_data() if hasattr(im, "get_flattened_data") else im.getdata():
        if px[3] < 128:
            continue
        total += 1
        h, s, v = colorsys.rgb_to_hsv(px[0] / 255, px[1] / 255, px[2] / 255)
        if s < 0.45 or v < 0.45:
            continue
        b = bins.setdefault(int(h * 12) % 12, [0, 0, 0, 0])
        b[0] += 1
        b[1] += px[0]
        b[2] += px[1]
        b[3] += px[2]
    n, rs, gs, bs = max(bins.values(), key=lambda b: b[0])
    return (rs // n, gs // n, bs // n), round(100 * n / total, 1)


def hex_colour(rgb):
    return "#%02x%02x%02x" % rgb


def trail_colour(rgb):
    h, s, _v = colorsys.rgb_to_hsv(*(c / 255 for c in rgb))
    r, g, b = colorsys.hsv_to_rgb(h, max(s, TRAIL_MIN_SATURATION), 1.0)
    return round(r * 255), round(g * 255), round(b * 255)


def write_colours():
    manifest = json.load(open(MANIFEST, encoding="utf-8"))
    print("id            accent   trail")
    written = 0
    for k, r in enumerate(manifest["sprites"]):
        if "engine_sockets" not in r or r["semantics"]["role"] != "enemy_hull":
            continue
        rgb, _share = accent(r)
        colour = hex_colour(trail_colour(rgb))
        print(r["id"].ljust(13), hex_colour(rgb), colour)
        # Keep the field next to engine_sockets so a record reads in one place.
        record = {}
        for key, value in r.items():
            if key != "trail_color":
                record[key] = value
            if key == "engine_sockets":
                record["trail_color"] = colour
        manifest["sprites"][k] = record
        written += 1
    json.dump(manifest, open(MANIFEST, "w", encoding="utf-8"), indent=2, ensure_ascii=False)
    print(f"wrote trail_color on {written} hull sheets")


def main(argv):
    if "--write-colors" in argv:
        write_colours()
        return 0
    hulls = load_hulls()
    if "--check" in argv:
        return 0 if check(hulls) else 1
    if not check(hulls):
        return 1
    draw_sheets(hulls)
    print("id            sockets  accent   % of opaque texels")
    for r in hulls:
        rgb, share = accent(r)
        print(r["id"].ljust(13), str(len(r["engine_sockets"]["texel_xy"])).ljust(8), hex_colour(rgb), share)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
