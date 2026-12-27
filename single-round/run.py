"""Run the one-round program on one public test.  python3 run.py ../data/medium-1-0.bin my-plan.jsonl"""
import json, os, struct, subprocess, sys, tempfile
src, out = sys.argv[1:3]
n = [x[0] for x in struct.iter_unpack('<i', open(src, 'rb').read())]
na, ni, no, nz, lim, tgt = n[:6]; p = 8
vol = n[p:p+na]; p += na; sz = n[p:p+no]; p += no; it = n[p:p+5*ni]; p += 5*ni
orders = []
for m in sz: orders.append(n[p:p+m]); p += m
assert p == len(n)
big = ni >= 1_000_000
with tempfile.TemporaryDirectory() as d:
    case, plan = os.path.join(d, 'case.in'), os.path.join(d, 'plan.json')
    with open(case, 'w') as f:
        print(na, no, ni, tgt, lim, 1000, file=f)
        f.write('\n'.join(map(str, vol)) + '\n')
        f.write('\n'.join(' '.join(map(str, [len(o)] + o)) for o in orders) + '\n')
        f.write('\n'.join(f'{it[5*j+1]} {it[5*j+4]} {it[5*j+3]} {it[5*j+2]}' for j in range(ni)) + '\n')
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([os.path.join(here, 'solve'), plan, '0'] + (['40000000', '3'] if big else ['4000000', '4']), stdin=open(case), check=True)
    open(out, 'w').write(json.dumps(json.load(open(plan)), separators=(',', ':')) + '\n')
