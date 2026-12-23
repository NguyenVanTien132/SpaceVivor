"""Compact table of a balance_sweep.py output folder per policy x ship.

Columns: survival percentiles, share that reached the TL30 mark (default 850 s), restricted mean survival time up to
that mark, kills, boss kills, upgrades, damage taken. Usage: balance_table.py out/<folder> [--mark 850]
"""
import argparse
import collections
import json
import pathlib
import statistics

SHIPS = {0: 'Vanguard', 2: 'Lancer', 3: 'Demolisher'}


def load(folder):
    return [json.loads(p.read_text()) for p in sorted(folder.glob('run-*.json'))]


def pct(a, q):
    a = sorted(a)
    return a[min(len(a) - 1, int(q * len(a)))]


def table(rows, mark):
    out = collections.OrderedDict()
    for policy in sorted({r['policy'] for r in rows}):
        for ship in SHIPS:
            r = [x for x in rows if x['policy'] == policy and x['ship'] == ship]
            if not r:
                continue
            s = [x['survival_s'] for x in r]
            reached = [x['survival_s'] >= mark for x in r]
            out[(policy, ship)] = dict(
                n=len(r), p10=pct(s, .1), med=statistics.median(s), p90=pct(s, .9),
                reach=sum(reached) / len(r), rmst=statistics.mean(min(v, mark) for v in s),
                kills=statistics.median(x['kills'] for x in r),
                boss=statistics.mean(x['boss_kills'] for x in r),
                upg=statistics.median(x['upgrades'] for x in r),
                dmg=statistics.median(x['damage_taken'] for x in r))
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument('folder', type=pathlib.Path)
    p.add_argument('--mark', type=float, default=850.0)
    p.add_argument('--compare', type=pathlib.Path)
    a = p.parse_args()
    cur = table(load(a.folder), a.mark)
    base = table(load(a.compare), a.mark) if a.compare else None
    print(f'{"policy":9}{"ship":11}{"n":>3}{"p10":>6}{"med":>6}{"p90":>6}{"reach%":>7}{"rmst":>6}{"kills":>7}{"boss":>6}{"upg":>4}{"dmg":>6}' + ('  | base reach% rmst' if base else ''))
    for (policy, ship), v in cur.items():
        line = f'{policy:9}{SHIPS[ship]:11}{v["n"]:>3}{v["p10"]:>6.0f}{v["med"]:>6.0f}{v["p90"]:>6.0f}{v["reach"]*100:>7.0f}{v["rmst"]:>6.0f}{v["kills"]:>7.0f}{v["boss"]:>6.1f}{v["upg"]:>4.0f}{v["dmg"]:>6.0f}'
        if base and (policy, ship) in base:
            b = base[(policy, ship)]
            line += f'  | {b["reach"]*100:.0f} {b["rmst"]:.0f}'
        print(line)


if __name__ == '__main__':
    main()
