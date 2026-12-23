"""Run a balance experiment on a patched copy of data/ without touching the real files.

  balance_experiment.py NAME --set balance_config.json:hazards.asteroid.damage_cap=60 \
      --set enemies.json:enemies[6].hp=120 --policies skilled casual --seeds 24

--set FILE:path=value  value is parsed as JSON (numbers, true/false, strings in quotes).
Path syntax: a.b[2].c . Results go to out/exp/NAME/{data,run}; a table is printed (use --baseline to compare).
"""
import argparse
import json
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]


def set_path(doc, path, value):
    toks = re.findall(r'[^.\[\]]+|\[\d+\]', path)
    cur = doc
    for i, t in enumerate(toks):
        last = i == len(toks) - 1
        key = int(t[1:-1]) if t.startswith('[') else t
        if last:
            cur[key] = value
        else:
            nxt = toks[i + 1]
            if isinstance(cur, dict) and key not in cur:
                cur[key] = [] if nxt.startswith('[') else {}
            cur = cur[key]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('name')
    p.add_argument('--set', action='append', default=[])
    p.add_argument('--policies', nargs='+', default=['skilled', 'casual'])
    p.add_argument('--seeds', type=int, default=24)
    p.add_argument('--seconds', type=int, default=1200)
    p.add_argument('--workers', type=int, default=8)
    p.add_argument('--baseline', type=pathlib.Path)
    p.add_argument('--data', type=pathlib.Path, default=ROOT / 'data', help='start from this data dir')
    p.add_argument('--mark', type=float, default=850.0)
    a = p.parse_args()
    base = ROOT / 'out' / 'exp' / a.name
    if base.exists():
        shutil.rmtree(base)
    data = base / 'data'
    shutil.copytree(a.data, data)
    edits = {}
    for item in a.set:
        target, value = item.split('=', 1)
        fname, path = target.split(':', 1)
        edits.setdefault(fname, []).append((path, json.loads(value)))
    for fname, lst in edits.items():
        f = data / fname
        doc = json.loads(f.read_text())
        for path, value in lst:
            set_path(doc, path, value)
        f.write_text(json.dumps(doc, indent=2))
    cmd = [sys.executable, str(ROOT / 'scripts' / 'balance' / 'balance_sweep.py'), str(base / 'run'), '--data', str(data),
           '--seeds', str(a.seeds), '--seconds', str(a.seconds), '--workers', str(a.workers), '--policies', *a.policies]
    subprocess.run(cmd, stdout=subprocess.DEVNULL, check=True)
    cmd = [sys.executable, str(ROOT / 'scripts' / 'balance' / 'balance_table.py'), str(base / 'run'), '--mark', str(a.mark)]
    if a.baseline:
        cmd += ['--compare', str(a.baseline)]
    subprocess.run(cmd, check=True)


if __name__ == '__main__':
    main()
