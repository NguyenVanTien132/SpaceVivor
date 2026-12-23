"""Import pixelfx-topdown exports into assets/art/ under the existing manifest ids.

Usage: python scripts/import_pixel_art.py <export-dir> [id-prefix,id-prefix,...]
  With id prefixes only the records whose id starts with one of them are rewritten.
  <export-dir> is the output of:
    node tools/render.mjs <all categories> --sheet --facing up --quantize --out <export-dir>
It overwrites the prepared PNGs, writes `anim` (and `clips`) into assets/art/manifest.json and
adds the records the pixel-art build needs (second/third gem tier, friendly black hole, ...).
Only the exported PNGs and the manifest are committed; the toolkit itself is not.
"""
import copy
import json
import math
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ART = ROOT / "assets" / "art"
MANIFEST = ART / "manifest.json"


def load(export, path):
    base = export / path
    img = Image.open(str(base) + ".png").convert("RGBA")
    meta = json.load(open(str(base) + ".json"))
    px = meta["meta"]["pixelfx"]
    return img, px


def sheet(frames, size, columns):
    fw, fh = size
    rows = math.ceil(len(frames) / columns)
    out = Image.new("RGBA", (columns * fw, rows * fh), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        out.paste(f, ((i % columns) * fw, (i // columns) * fh))
    return out


def anim_record(frames, size, columns, fps, loop=True):
    return {
        "frames": len(frames),
        "fps": fps,
        "loop": loop,
        "columns": columns,
        "frame_size": [size[0], size[1]],
    }


def main():
    export = Path(sys.argv[1])
    manifest = json.load(open(MANIFEST, encoding="utf-8"))
    records = {e["id"]: e for e in manifest["sprites"]}
    only = tuple(sys.argv[2].split(",")) if len(sys.argv) > 2 else None

    def wanted(rec_id):
        return only is None or rec_id.startswith(only)

    def put(rec_id, frames, size, fps, loop=True, clips=None, columns=None, template=None, path=None, native=False):
        if not wanted(rec_id):
            return records.get(rec_id)
        rec = records.get(rec_id)
        # UI icon sheets are one row of square frames: the game finds the frames from width / height.
        cols = columns or (len(frames) if rec and rec["semantics"]["role"].startswith("ui_") else min(len(frames), 5))
        img = sheet(frames, size, cols)
        rec = records.get(rec_id)
        # Existing records keep their folder; new ones land flat in assets/art/ until filed by hand.
        file = path or (rec["prepared"].removeprefix("assets/art/") if rec else f"{rec_id}.png")
        img.save(ART / file)
        if rec is None:
            rec = copy.deepcopy(records[template])
            rec["id"] = rec_id
            manifest["sprites"].append(rec)
            records[rec_id] = rec
        rec["prepared"] = f"assets/art/{file}"
        rec.pop("anim", None)
        rec.pop("clips", None)
        # native: a single frame still gets `anim`, so the game draws it at its own size instead of scaling to the hit radius.
        if len(frames) > 1 or native:
            rec["anim"] = anim_record(frames, size, cols, fps, loop)
        if clips:
            rec["clips"] = clips
        return rec

    def simple(rec_id, src, template=None, loop=None, native=False):
        if not wanted(rec_id):
            return records.get(rec_id)
        img, px = load(export, src)
        frames, size = frames_of_sheet(img, px)
        return put(rec_id, frames, size, px["fps"], px["loop"] if loop is None else loop, template=template, native=native)

    def frames_of_sheet(img, px):
        fw, fh = px["frameSize"]
        cols = px["columns"]
        n = px["frames"]
        n = n if isinstance(n, int) else n.get("count", 1)
        return [img.crop(((i % cols) * fw, (i // cols) * fh, (i % cols) * fw + fw, (i // cols) * fh + fh)) for i in range(n)], (fw, fh)

    # --- hulls and props, 1:1 ---
    one_to_one = {
        "vanguard": "ships/vanguard/vanguard_standard",
        "lancer": "ships/lancer/lancer_standard",
        "demolisher": "ships/demolisher/demolisher_standard",
        "mimic_01": "enemies/mimic/mimic_m01",
        "mimic_02": "enemies/mimic/mimic_m02",
        "mimic_03": "enemies/mimic/mimic_m03",
        "beta_01": "enemies/beta/beta_b01",
        "beta_02": "enemies/beta/beta_b02",
        "gamma_01": "enemies/gamma/gamma_g01",
        "gamma_02": "enemies/gamma/gamma_g02",
        "hollow_01": "enemies/hollow/hollow_h01",
        "hollow_02": "enemies/hollow/hollow_h02",
        "collector_01": "enemies/collector/collector_c01",
        "collector_02": "enemies/collector/collector_c02",
        "carrier_01": "enemies/carrier/carrier_cr01",
        "carrier_02": "enemies/carrier/carrier_cr02",
        "toxic_01": "enemies/toxic/toxic_t01",
        "toxic_02": "enemies/toxic/toxic_t02",
        "health_pickup": "pickups/health-pickup/health-pickup",
        "magnet_pickup": "pickups/magnet-pickup/magnet-pickup",
        "xp_shard": "pickups/xp-shard/xp-shard_t1",
        "poison_smoke": "props/poison-smoke/poison-smoke",
        "decoy_beacon": "props/decoy-beacon/decoy-beacon_normal",
        "engine_plume": "vfx/engine-plume-dash/engine-plume-dash_gold",
        "enemy_projectile": "bullets/enemy-orb/enemy-orb_crimson",
    }
    for rec_id, src in one_to_one.items():
        simple(rec_id, src)

    # extra variants of existing roles
    simple("xp_shard_t2", "pickups/xp-shard/xp-shard_t2", template="xp_shard")
    simple("xp_shard_t3", "pickups/xp-shard/xp-shard_t3", template="xp_shard")
    simple("enemy_projectile_magenta", "bullets/enemy-orb/enemy-orb_magenta", template="enemy_projectile")
    simple("enemy_projectile_violet", "bullets/enemy-orb/enemy-orb_violet", template="enemy_projectile")
    # Boss spray specials: Slow ring, Split orb, Accel comet and the small Split child.
    simple("enemy_projectile_slow", "bullets/enemy-slow/enemy-slow_violet", template="enemy_projectile")
    simple("enemy_projectile_split", "bullets/enemy-split/enemy-split_ember", template="enemy_projectile")
    simple("enemy_projectile_accel", "bullets/enemy-accel/enemy-accel_magenta", template="enemy_projectile")
    simple("enemy_projectile_child", "bullets/enemy-child/enemy-child_ember", template="enemy_projectile")
    simple("sonic_01", "enemies/sonic/sonic_s01", template="bomber_01")
    simple("sonic_02", "enemies/sonic/sonic_s02", template="bomber_02")
    for rid in ("sonic_01", "sonic_02"):
        records[rid]["semantics"]["variant_family"] = "sonic"
        records[rid]["semantics"]["variant_id"] = rid
    simple("enemy_bomb", "bullets/bomb-enemy/bomb-enemy_crimson", template="enemy_projectile")
    # Extra hostile-bullet records are plain presentation art; only `enemy_projectile` is the contract record.
    for rid in (
        "enemy_projectile_magenta",
        "enemy_projectile_violet",
        "enemy_projectile_slow",
        "enemy_projectile_split",
        "enemy_projectile_accel",
        "enemy_projectile_child",
        "enemy_bomb",
    ):
        sem = records[rid]["semantics"]
        sem["role"] = "hostile_projectile_color"
        for key in ("projectile_stage", "projectile_family", "weapon_key", "weapon_id", "semantic_pair"):
            sem.pop(key, None)
        sem["variant_family"] = None
        sem["variant_id"] = None

    # --- player shots ---
    shots = {
        "short_gun": "short-gun",
        "scatter_gun": "scatter-gun",
        "piercing_gun": "piercing-gun",
        "bomb_gun": "bomb-gun",
        "seed_gun": "seed-gun",
        "ricochet_gun": "ricochet-gun",
        "blackhole_gun": "blackhole-gun",
    }
    for key, tk in shots.items():
        simple(f"{key}_normal", f"shots/{tk}/{tk}_normal", native=True)
        simple(f"{key}_ultimate", f"shots/{tk}/{tk}_ultimate", native=True)

    # --- icons ---
    for rec_id, rec in list(records.items()):
        role = rec.get("semantics", {}).get("role", "")
        if role in ("ui_upgrade_icon", "ui_branch_icon", "ui_weapon_icon"):
            name = rec_id.split("_", 1)[1].replace("_", "-")
            prefix = {"ui_upgrade_icon": "upgrade", "ui_branch_icon": "branch", "ui_weapon_icon": "weapon"}[role]
            if rec_id in ("upgrade_all_dmg", "upgrade_all_cdr"):
                prefix = "upgrade"
            src = f"icons/{prefix}-{name}/{prefix}-{name}"
            if not Path(str(export / src) + ".png").exists():
                print("missing icon", rec_id, src)
                continue
            simple(rec_id, src)

    # --- bomber: idle + charge clips ---
    for n in (1, 2):
        if not wanted(f"bomber_0{n}"):
            continue
        img, px = load(export, f"enemies/bomber/bomber_bm0{n}")
        idle, size = frames_of_sheet(img, px)
        img2, px2 = load(export, f"enemies/bomber-charge/bomber-charge_bm0{n}")
        charge, _ = frames_of_sheet(img2, px2)
        put(f"bomber_0{n}", idle + charge, size, px["fps"], True,
            clips={"idle": {"from": 0, "to": len(idle) - 1, "fps": px["fps"], "loop": True},
                   "charge": {"from": len(idle), "to": len(idle) + len(charge) - 1, "fps": px2["fps"], "loop": True}})

    # --- boss: five size tiers x two looks; the game picks the tier closest to the boss's size ---
    if wanted("boss_"):
        template = next(i for i in ("boss_01", "boss_t0_01") if i in records)
        for tier in range(5):
            for look in (1, 2):
                rid = f"boss_t{tier}_0{look}"
                img, px = load(export, f"bosses/overlord-t{tier}/overlord-t{tier}_boss0{look}")
                frames, size = frames_of_sheet(img, px)
                put(rid, frames, size, px["fps"], True, template=template, path=f"enemies/boss/{rid}.png")
        for old in ("boss_01", "boss_02"):
            if old in records:
                manifest["sprites"] = [e for e in manifest["sprites"] if e["id"] != old]
                (ROOT / records[old]["prepared"]).unlink(missing_ok=True)
                del records[old]

    # --- asteroids: 3 size classes x 3 materials x 2 shapes, each drawn at native size ---
    if wanted("asteroid_"):
        template = next(i for i in ("asteroid", "asteroid_s_iron_lump") if i in records)
        for cls in ("s", "m", "l"):
            for mat in ("iron", "rust", "ice"):
                for shape in ("lump", "shard"):
                    rid = f"asteroid_{cls}_{mat}_{shape}"
                    img, px = load(export, f"props/asteroid-{cls}/asteroid-{cls}_{mat}_{shape}")
                    frames, size = frames_of_sheet(img, px)
                    rec = put(rid, frames, size, px["fps"], True, template=template,
                              path=f"hazards/asteroids/{rid}.png", native=True)
                    rec["semantics"]["variant_family"] = "asteroid"
                    rec["semantics"]["variant_id"] = rid
        for old in ("asteroid", "asteroid_02", "asteroid_03"):
            if old in records:
                manifest["sprites"] = [e for e in manifest["sprites"] if e["id"] != old]
                (ROOT / records[old]["prepared"]).unlink(missing_ok=True)
                del records[old]

    # --- carrier: idle / grab / carry / windup clips ---
    for n in (1, 2):
        if not wanted(f"carrier_0{n}"):
            continue
        poses = {}
        for pose, src in (("idle", "carrier"), ("grab", "carrier-grab"), ("carry", "carrier-carry"), ("windup", "carrier-windup")):
            img, px = load(export, f"enemies/{src}/{src}_cr0{n}")
            poses[pose] = (frames_of_sheet(img, px), px["fps"])
        frames, clips, at = [], {}, 0
        for pose, ((fr, size), fps) in poses.items():
            frames += fr
            clips[pose] = {"from": at, "to": at + len(fr) - 1, "fps": fps, "loop": True}
            at += len(fr)
        put(f"carrier_0{n}", frames, size, poses["idle"][1], True, clips=clips, columns=6)

    # --- proximity mine: idle + warn clips ---
    if wanted("proximity_mine"):
        img, px = load(export, "props/proximity-mine/proximity-mine")
        idle, size = frames_of_sheet(img, px)
        img2, px2 = load(export, "props/proximity-mine-warn/proximity-mine-warn")
        warn, _ = frames_of_sheet(img2, px2)
        put("proximity_mine", idle + warn, size, px["fps"], True,
            clips={"idle": {"from": 0, "to": len(idle) - 1, "fps": px["fps"], "loop": True},
                   "warn": {"from": len(idle), "to": len(idle) + len(warn) - 1, "fps": px2["fps"], "loop": True}})

    # --- black holes: one sheet per colour with grow (once), loop, warn and blast (once) clips ---
    for rec_id, tint, sfx in (("black_hole_core", "hostile", ""), ("black_hole_core_friendly", "friendly", ""),
                              ("black_hole_core_ultimate", "friendly", "-ultimate")):
        if not wanted(rec_id.replace("core", "")):
            continue
        parts = []
        for src in (f"props/black-hole-grow{sfx}/black-hole-grow{sfx}_{tint}", f"props/black-hole-core{sfx}/black-hole-core{sfx}_{tint}",
                    f"props/black-hole-warn{sfx}/black-hole-warn{sfx}_{tint}", f"vfx/black-hole-blast{sfx}/black-hole-blast{sfx}_{tint}"):
            img, px = load(export, src)
            fr, size = frames_of_sheet(img, px)
            parts.append((fr, px["fps"]))
        names, loops = ["grow", "loop", "warn", "blast"], [False, True, True, False]
        if rec_id == "black_hole_core":
            # The environment hole lives long (8 s of growth): an opening, then the steady loop at four growing sizes.
            img, px = load(export, "props/black-hole-open/black-hole-open_hostile")
            parts.append((frames_of_sheet(img, px)[0], px["fps"]))
            names.append("open")
            loops.append(False)
            for i in range(4):
                img, px = load(export, f"props/black-hole-tier/black-hole-tier_t{i}")
                parts.append((frames_of_sheet(img, px)[0], px["fps"]))
                names.append(f"t{i}")
                loops.append(True)
        frames, clips, at = [], {}, 0
        for name, (fr, fps), loop in zip(names, parts, loops):
            frames += fr
            clips[name] = {"from": at, "to": at + len(fr) - 1, "fps": fps, "loop": loop}
            at += len(fr)
        put(rec_id, frames, size, parts[1][1], True, template="black_hole_core", clips=clips, columns=6,
            path="projectiles/player/blackhole/black_hole_core_ultimate.png" if sfx else None)
    # The separate blast sheets are gone: the blast is a clip of the core sheet.
    manifest["sprites"] = [e for e in manifest["sprites"] if e["id"] not in ("black_hole_blast", "black_hole_blast_friendly")]
    for gone in ("black_hole_blast", "black_hole_blast_friendly"):
        for path in ART.rglob(f"{gone}.png"):
            path.unlink()

    # --- sonic body effects: charge (loop) + fire (once) ---
    if wanted("sonic_fx"):
        img, px = load(export, "overlays/sonic-charge/sonic-charge_violet")
        ch, size = frames_of_sheet(img, px)
        img2, px2 = load(export, "overlays/sonic-fire/sonic-fire_violet")
        fi, _ = frames_of_sheet(img2, px2)
        put("sonic_fx", ch + fi, size, px["fps"], True, template="black_hole_core",
            clips={"charge": {"from": 0, "to": len(ch) - 1, "fps": px["fps"], "loop": True},
                   "fire": {"from": len(ch), "to": len(ch) + len(fi) - 1, "fps": px2["fps"], "loop": False}})

    # --- generic pixel vfx/ui sprites addressed by id from code (role pixel_vfx) ---
    extras = {}
    for c in ("rust", "steel", "toxic", "violet"):
        extras[f"vfx_enemy_shatter_{c}"] = f"vfx/enemy-shatter/enemy-shatter_{c}"
    extras["vfx_blast_small"] = "vfx/physical-blast/physical-blast"
    extras["vfx_blast_medium"] = "vfx/physical-blast-large/physical-blast-large"
    extras["vfx_blast_boss"] = "vfx/boss-blast/boss-blast"
    for c in ("teal", "heal", "gold"):
        extras[f"vfx_gem_absorb_{c}"] = f"vfx/gem-absorb/gem-absorb_{c}"
        extras[f"vfx_pickup_glow_{'ion' if c == 'teal' else c}"] = f"vfx/pickup-glow/pickup-glow_{'ion' if c == 'teal' else c}"
    for n in ("overclock", "freeze", "dash"):
        extras[f"vfx_aura_{n}"] = f"overlays/aura-{n}/aura-{n}"
    for c in ("boss", "gold", "heal", "ion", "collector"):
        extras[f"vfx_edge_arrow_{c}"] = f"ui/edge-arrow/edge-arrow_{c}"
    for c in ("grey", "rust", "ice"):
        extras[f"vfx_asteroid_break_{c}"] = f"vfx/asteroid-break/asteroid-break_{c}"
    for n in ("kill", "ec", "pause", "dash", "overclock", "freeze", "suppression"):
        extras[f"vfx_glyph_{n}"] = f"icons/hud-glyphs/hud-glyphs_{n}"
    extras["vfx_icon_boss"] = "icons/hud-boss/hud-boss"
    for n in ("vanguard", "lancer", "demolisher"):
        extras[f"vfx_dash_plume_{n}"] = f"vfx/engine-plume-dash/engine-plume-dash_{n}"
    extras["vfx_vignette"] = "world/vignette/vignette"
    # Boss Noise fog: four puff shapes (export these without --quantize: the greys are tinted at runtime).
    for v in "abcd":
        extras[f"vfx_fog_puff_{v}"] = f"world/fog-puff/fog-puff_{v}"
    for rid, src in extras.items():
        rec = simple(rid, src, template="poison_smoke")
        if rec:
            rec["semantics"] = {"role": "pixel_vfx", "variant_family": None, "variant_id": None, "visual_variation_only": False}

    # --- backdrop landmarks: plain PNGs the background renderer loads by path (no manifest record) ---
    if wanted("bg_"):
        (ART / "background" / "objects").mkdir(parents=True, exist_ok=True)
        for name in ("planet_rock", "planet_ocean", "planet_gas", "star_red", "star_blue", "wreck_hull", "wreck_ring", "wreck_spar"):
            img, px = load(export, f"world/bg-objects/bg-objects_{name}")
            frames, size = frames_of_sheet(img, px)
            frames[0].save(ART / "background" / "objects" / f"{name}.png")

    manifest.pop("fixed_backdrop", None)
    # The old 6-frame explosion atlas is replaced by the vfx_blast_* sheets.
    manifest["sprites"] = [e for e in manifest["sprites"] if e["id"] != "physical_explosion_atlas"]
    (ART / "physical_explosion_atlas.png").unlink(missing_ok=True)

    json.dump(manifest, open(MANIFEST, "w", encoding="utf-8"), indent=2, ensure_ascii=False)
    print("manifest records:", len(manifest["sprites"]))


if __name__ == "__main__":
    main()
