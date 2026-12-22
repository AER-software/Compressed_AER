"""pcs.py trace.xml binary: histogram of leaf PCs by source line (xctrace time-profile export)."""
import re, sys, subprocess, collections
x = open(sys.argv[1]).read()
frames = {m[1]: m[2] for m in re.finditer(r'<frame id="(\d+)"[^>]*?addr="(0x[0-9a-f]+)"', x)}
load = re.search(r'<binary id="\d+" name="%s"[^>]*?load-addr="(0x[0-9a-f]+)"' % re.escape(sys.argv[2].split('/')[-1]), x)
c = collections.Counter(); bt = {}
for row in re.findall(r'<row>.*?</row>', x, re.S):
    m = re.search(r'<(?:tagged-)?backtrace id="(\d+)".*?<frame (?:id|ref)="(\d+)"', row, re.S)
    if m: bt[m[1]] = m[2]; f = m[2]
    else:
        m = re.search(r'backtrace ref="(\d+)"', row)
        if not m: continue
        f = bt.get(m[1])
    if f in frames: c[frames[f]] += 1
tot = sum(c.values())
out = subprocess.run(['atos', '-i', '-o', sys.argv[2], '-l', load[1]] + list(c), capture_output=True, text=True).stdout.strip().split('\n\n')
l = collections.Counter()
for (a, n), s in zip(c.items(), [o.splitlines()[0] for o in out]): l[re.sub(r'.*\((\S+:\d+)\)$', r'\1', s)] += n
print(tot, 'samples')
for s, n in l.most_common(45): print(f'{100*n/tot:5.1f}% {s}')
base = int(load[1], 16)
zero = collections.Counter({hex(int(a, 16) - base + 0x100000000): n for (a, n), o in zip(c.items(), out) if o.splitlines()[0].endswith(':0)')})
print('no-line addresses:', zero.most_common(25))
