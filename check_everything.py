"""Rebuild every public test, then score every saved plan with Futuriti's own checker.

It does not run our solver. It answers one question: are the plans valid, and are
the distances what we say they are?   Run: python check_everything.py
Add --all to score the 40 one-round plans made with more computing time as well.
"""
import concurrent.futures as cf, csv, gzip, hashlib, json, os, shutil, subprocess, sys, tempfile
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / 'futuriti'))
WORK = HERE / 'data'

def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''): h.update(block)
    return h.hexdigest()

def make_single(name):
    """All five cases of a type come from one random stream, so they are built together."""
    if not all((WORK / f'{name}-1-{i}.bin').exists() for i in range(5)):
        subprocess.run([sys.executable, str(HERE / 'futuriti/single.py'), '1', '5', name], cwd=HERE, check=True, stdout=subprocess.DEVNULL)

def make_many(row):
    p = WORK / f"{row['class']}-{row['seed']}.bin"
    if not p.exists():
        from chain import write_chain
        part = p.with_suffix('.part')
        with open(part, 'wb') as f: write_chain(f, row['class'], int(row['seed']))
        part.rename(p)
    return p

def score(job):
    kind, row = job
    from verify import verify
    if kind != 'many':
        key = f"{row['class']}-1-{row['index']}"; data = WORK / f'{key}.bin'
        theirs = int(row['best_published']); plan = HERE / 'single-round' / ('plans' if kind == 'single' else 'plans-more-time') / f'{key}.jsonl.gz'; rounds = 1
    else:
        key = f"{row['class']}-{row['seed']}"; data = make_many(row)
        theirs = int(row['best_published']); plan = HERE / 'many-rounds/plans' / f'{key}.jsonl.gz'; rounds = 101
    if sha(data) != row['sha256']: return kind, key, theirs, None, 'test file does not match the published fingerprint'
    fd, tmp = tempfile.mkstemp(suffix='.jsonl'); os.close(fd)
    try:
        with gzip.open(plan, 'rb') as a, open(tmp, 'wb') as b: shutil.copyfileobj(a, b)
        v = verify(data, tmp)
    except Exception as e: return kind, key, theirs, None, f'plan rejected: {e}'
    finally: os.remove(tmp)
    if len(v['phase_costs']) != rounds: return kind, key, theirs, None, 'wrong number of rounds'
    return kind, key, theirs, v['total_cost'], ''

if __name__ == '__main__':
    WORK.mkdir(exist_ok=True)
    single = list(csv.DictReader(open(HERE / 'scores/single-round-published.csv')))
    many = list(csv.DictReader(open(HERE / 'scores/many-rounds-published.csv')))
    n = int(os.environ.get('WORKERS', min(6, os.cpu_count() or 1)))
    with cf.ProcessPoolExecutor(n) as ex:
        print('Building the public tests...', flush=True)
        list(ex.map(make_single, dict.fromkeys(r['class'] for r in single)))
        bad = wins = 0
        jobs = [('single', r) for r in single] + [('many', r) for r in many]
        if '--all' in sys.argv: jobs += [('more time', r) for r in single]
        for kind, key, theirs, ours, err in ex.map(score, jobs):
            if err: bad += 1; print(f'{key:32} PROBLEM: {err}', flush=True); continue
            wins += ours < theirs
            print(f'{key:32} published {theirs:>11,}   ours {ours:>11,}   {100 * (ours / theirs - 1):+.2f}%', flush=True)
    total = len(jobs)
    print(f'\n{wins} of {total} plans are valid and walk less than the best published result we found.')
    sys.exit(0 if wins == total and not bad else 1)
