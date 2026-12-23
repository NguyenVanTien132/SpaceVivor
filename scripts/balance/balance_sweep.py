"""Run production ECS CLI probes. Each process has isolated globals and no saves/UI."""
import argparse
import concurrent.futures
import json
import hashlib
import pathlib
import statistics
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]

def summarize(folder):
    rows = [json.loads(p.read_text()) for p in sorted(folder.glob('run-*.json'))]
    groups = {}
    for ship in (0, 2, 3):
        for policy in sorted({x['policy'] for x in rows}):
            r = [x for x in rows if x['ship'] == ship and x['policy'] == policy]
            if not r:
                continue
            def dist(key):
                a = sorted(x[key] for x in r)
                return {'min': a[0], 'median': statistics.median(a), 'max': a[-1]}
            boss = [b['elapsed_s'] for x in r for b in x['bosses'] if b['killed']]
            groups[f'{ship}-{policy}'] = {
                'n': len(r), 'survivors': sum(x['alive'] for x in r),
                **{k: dist(k) for k in ('survival_s','kills','boss_kills','upgrades','xp','peak_enemies','peak_bullets','peak_vfx_cues','peak_texts','cpu_ms_per_step')},
                'boss_ttk': {'n': len(boss), 'min': min(boss) if boss else None,
                             'median': statistics.median(boss) if boss else None,
                             'max': max(boss) if boss else None},
                'pool_failures': sum(x['pool_failures'] for x in r),
            }
    result = {'runs': len(rows), 'groups': groups}
    (folder / 'summary.json').write_text(json.dumps(result, indent=2))
    return result

def main():
    p=argparse.ArgumentParser()
    p.add_argument('output',type=pathlib.Path)
    p.add_argument('--exe',type=pathlib.Path,default=ROOT/'build/Release/spacevivor_balance.exe')
    p.add_argument('--data',type=pathlib.Path,default=ROOT/'data')
    p.add_argument('--seeds',type=int,default=8)
    p.add_argument('--seconds',type=int,default=600)
    p.add_argument('--workers',type=int,default=3)
    p.add_argument('--seed-start',type=int,default=1)
    p.add_argument('--policies',nargs='+',choices=['slow','regular','optimal','aware','expert','skilled','casual','idle'],default=['slow','regular','optimal'])
    p.add_argument('--profile',choices=['fresh','stress'],default='fresh')
    p.add_argument('--resume',action='store_true',help='keep existing run files and only run the missing jobs (same conditions)')
    p.add_argument('--timeout',type=int,default=2400,help='wall seconds per run; a run that exceeds it is logged and skipped')
    args=p.parse_args(); args.output.mkdir(parents=True,exist_ok=True)
    if list(args.output.glob('run-*.json')) and not args.resume:
        p.error('output already has run files; use a new output directory to avoid mixing cohorts')
    args.exe=args.exe.resolve(); args.data=args.data.resolve()
    seeds=list(range(args.seed_start,args.seed_start+args.seeds))
    conditions={'exe':str(args.exe),'data':str(args.data),'seeds':seeds,'seconds':args.seconds,'dt':'1/60','ships':[0,2,3],'policies':args.policies,'profile':args.profile,
                'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
                'data_sha256':{p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(args.data.glob('*.json'))}}
    (args.output/'conditions.json').write_text(json.dumps(conditions,indent=2))
    def run(job):
        ship,policy,seed=job; stem=args.output/f'run-{ship}-{policy}-{seed}'
        if stem.with_suffix('.json').exists():
            return stem.name+' (kept)'
        try:
            with stem.with_suffix('.log').open('w') as log:
                subprocess.run([str(args.exe),str(stem.with_suffix('.json').resolve()),str(seed),str(args.seconds),str(ship),policy,str(args.data)+'/',args.profile],cwd=ROOT,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=args.timeout)
        except (subprocess.TimeoutExpired,subprocess.CalledProcessError) as e:
            return stem.name+' FAILED '+type(e).__name__
        return stem.name
    jobs=[(ship,policy,seed) for ship in (0,2,3) for policy in args.policies for seed in seeds]
    # Longest runs first so the last worker is not left alone on a 15-minute run; casual/idle runs end early.
    jobs.sort(key=lambda j: j[1] in ('casual','idle'))
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as pool:
        for name in pool.map(run,jobs): print(name,flush=True)
    print(json.dumps(summarize(args.output),indent=2))

if __name__=='__main__': main()
