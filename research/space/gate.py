#!/usr/bin/env python3
"""gate.py TRAIN.csv VAL.csv : S6 selector. Rows: file,bytes,hit,digit,mode,zstd,xz (transfer.sh).
Mode 0 = raw. Every encoded file already has its one mode byte, also raw. Thresholds are picked on TRAIN only."""
import sys, csv, collections
def load(p):
    d = collections.OrderedDict()
    for n, sz, hit, dig, m, z, x in csv.reader(open(p)):
        e = d.setdefault(n, dict(size=int(sz), hit=float(hit), digit=float(dig), zstd={}, xz={}))
        e['zstd'][int(m)] = int(z); e['xz'][int(m)] = int(x)
    return d
tr, va = map(load, sys.argv[1:3])
print("backend,split,policy,bytes,vs_raw_pct,regret_bytes,regret_pct")
for be in ('zstd', 'xz'):
    tot = lambda d, f: sum(e[be][f(e)] for e in d.values())
    cand = [(tot(tr, (lambda e: 0)), 'raw always', lambda e: 0)]
    for feat in ('hit', 'digit'):
        for t in sorted({e[feat] for e in tr.values()}):
            for m in range(1, 7):
                f = lambda e, feat=feat, t=t, m=m: m if e[feat] >= t else 0
                cand.append((tot(tr, f), f'gate {feat}>={t}: mode {m}', f))
    _, gname, g = min(cand, key=lambda c: c[0])
    fm = min(range(1, 7), key=lambda m: tot(tr, lambda e: m))
    for sname, d in (('train', tr), ('val', va)):
        best, raw = tot(d, lambda e: min(e[be], key=e[be].get)), tot(d, lambda e: 0)
        for name, f in (('exhaustive', lambda e: min(e[be], key=e[be].get)), ('forced off', lambda e: 0), (f'forced on: mode {fm}', lambda e: fm), (gname, g)):
            b = tot(d, f); print(f'{be},{sname},{name},{b},{100*(b/raw-1):+.2f},{b-best},{100*(b/best-1):.2f}')
    for n, e in va.items():
        b = min(e[be], key=e[be].get); print(f"{be},val-file,{n} hit={e['hit']} digit={e['digit']} best={b} gate={g(e)},{e[be][g(e)]},{100*(e[be][g(e)]/e[be][0]-1):+.2f},{e[be][g(e)]-e[be][b]},{100*(e[be][g(e)]/e[be][b]-1):.2f}")
