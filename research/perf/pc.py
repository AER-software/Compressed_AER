"""pc.py trace.xml binary N: leaf PC samples per instruction, printed with the two instructions before each hot one."""
import collections, re, subprocess, sys
x = open(sys.argv[1]).read(); b = sys.argv[2]
frames = {m[1]: int(m[2], 16) for m in re.finditer(r'<frame id="(\d+)"[^>]*?addr="(0x[0-9a-f]+)"', x)}
load = int(re.search(r'<binary id="\d+" name="%s"[^>]*?load-addr="(0x[0-9a-f]+)"' % re.escape(b.split('/')[-1]), x)[1], 16)
c = collections.Counter(); bt = {}
for row in re.findall(r'<row>.*?</row>', x, re.S):
    m = re.search(r'<(?:tagged-)?backtrace id="(\d+)".*?<frame (?:id|ref)="(\d+)"', row, re.S)
    if m: bt[m[1]] = m[2]; f = m[2]
    else:
        m = re.search(r'backtrace ref="(\d+)"', row)
        if not m: continue
        f = bt.get(m[1])
    if f in frames: c[(frames[f] - load + 0x100000000) & ~3] += 1
dis = [(int(m[1], 16), m[2].replace('\t', ' ')) for m in re.finditer(r'^\s*([0-9a-f]+):\s+(.*)$', subprocess.run(
    ['xcrun', 'llvm-objdump', '-d', '--no-show-raw-insn', b], capture_output=True, text=True).stdout, re.M)]
at = {a: i for i, (a, _) in enumerate(dis)}; tot = sum(c.values())
hot = [i for i in (at.get(a) for a in c) if i is not None]
print(tot, 'samples')
top = sorted(((c[dis[i][0]], i) for i in hot), reverse=True)[:int(sys.argv[3])]
for n, i in sorted(top, key=lambda t: t[1]): print(f'{100*n/tot:5.1f}% {dis[i][0]:x} | ' + ' ; '.join(d[1] for d in dis[max(0, i-3):i+1]))
# Samples by source line: the innermost line inside run() and, for mixed bytes, inside code_byte().
o = subprocess.run(['atos', '-i', '-o', b] + [hex(a) for a in c], capture_output=True, text=True).stdout.strip().split('\n\n')
assert len(o) == len(c), (len(o), len(c))
path = next((p for p in sys.argv[4:]), 'src/entropy/cm.c'); src = open(path).read().split('\n'); by = collections.Counter()
for (a, n), t in zip(c.items(), o):
    L = [re.match(r'(\S+) .*\(\S+?:(\d+)\)', y) for y in t.split('\n')]; L = {m[1]: int(m[2]) for m in L if m}
    by[('code_byte', L['code_byte']) if 'code_byte' in L else ('run', L.get('run', 0))] += n
for part in ('run', 'code_byte'): print(part, f"{100*sum(n for (p, _), n in by.items() if p == part)/tot:.1f}%")
for (p, l), n in sorted(by.items()):
    if n * 250 > tot: print(f'{100*n/tot:5.1f}% {p} {l}: {src[l-1].strip()[:110] if l else ""}')
