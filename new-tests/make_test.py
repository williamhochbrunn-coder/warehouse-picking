"""Rebuild one of the 60 new tests:  python3 make_test.py medium SEED   (warehouse and seed from tests.csv)

The input is Futuriti's own chain.py output for that seed, with more orders appended so that 140 rounds fit.
The appended orders use the same order sizes, products, places and zones."""
import csv, hashlib, sys
from pathlib import Path
import numpy as np
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'futuriti'))
import chain

def extend(src, dst, name, seed):
    a, n, z, b, g, stock, initial = chain.SIZES[name]
    raw = np.fromfile(src, dtype='<i4')
    count, m = int(raw[2]), n // 3
    rng = np.random.default_rng(seed + 100000000)
    sizes = rng.choice(chain.ORDER_SIZES, m // 2 + 1).astype('<i4')
    sizes = sizes[:np.searchsorted(sizes.cumsum(), m) + 1]
    m = int(sizes.sum())
    places = np.r_[np.arange(-50, 0), np.arange(1, 50)]
    extra = np.empty((m, 5), dtype='<i4')
    extra[:, 0] = np.arange(n, n + m)
    extra[:, 1] = rng.integers(a, size=m)
    extra[:, 2:4] = rng.choice(places, (m, 2))
    extra[:, 4] = rng.integers(z, size=m)
    raw[1] += m; raw[2] += len(sizes)
    cut = 8 + a + count
    with open(dst, 'wb') as f:
        for x in (raw[:cut], sizes, raw[cut:cut + 5 * n], extra, raw[cut + 5 * n:]): x.tofile(f)

name, seed = sys.argv[1], int(sys.argv[2])
want = [r['sha256'] for r in csv.DictReader(open(HERE / 'tests.csv')) if (r['warehouse'], int(r['seed'])) == (name, seed)]
out = HERE / f'{name}-{seed}.bin'; part = out.with_suffix('.part')
with open(part, 'wb') as f: chain.write_chain(f, name, seed)
extend(part, out, name, seed); part.unlink()
same = hashlib.sha256(out.read_bytes()).hexdigest() in want
print(out.name, 'matches the test we used' if same else 'DOES NOT MATCH'); sys.exit(not same)
