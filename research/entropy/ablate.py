"""ablate.py FILE...: removes one component of src/entropy/cm.c at a time and measures the result on FILES.
Each variant is encoded, decoded and compared. Prints a Markdown table: bytes, change, decode cycles and ns
per input byte. Run as: uv run python -I research/entropy/ablate.py files...  (JOBS=3, OUT=build/ablate)"""
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
OUT = os.environ.get('OUT', 'build/ablate'); JOBS = int(os.environ.get('JOBS', 3))
SRC = open('src/entropy/cm.c').read()
SETROW = {0: ('{z->w1[0][c0]', '{z->w1[0][1]'), 1: ('z->w1[1][(ms ? msel : 0) * 8 + (uint32_t)b]', 'z->w1[1][0]'),
          2: ('z->w1[2][c1 * 8 + (uint32_t)b]', 'z->w1[2][0]'), 3: ('z->w1[3][seen * 8 + (uint32_t)b]', 'z->w1[3][0]')}
P = '(pf * 2 + p1 + p2 + 2) >> 2'
V = [
 ('match: no flags, every byte mixed', 1, [('DEEP = 512', 'DEEP = 1 << 30'), ('else if (p >= thr)', 'else if (p > 65536)')]),
 ('match: no deep path', 1, [('DEEP = 512', 'DEEP = 1 << 30')]),
 ('match: no 16-byte table', 1, [('if (r.mlen < 16) try_match(&r, bias, base, lo, pos, *pl, 14);', '')]),
 ('match: no 6-byte table', 1, [('if (r.mlen < 16) try_match(&r, bias, base, lo, pos, *ps, 6);', '')]),
 ('match: pointer dropped on a miss', 1, [('r.mlen = 0; r.cool = 16;', 'r.mlen = 0; r.mptr = 0; r.cool = 16;')]),
 ('flag: no hashed predictors (2 of 7 left)', 1, [('NFLAG = 7', 'NFLAG = 2'), ('i < 5; i++) fp[2 + i]', 'i < 0; i++) fp[2 + i]')]),
 ('flag: weights fixed', 1, [('train(&x, z->fw[lb], 8, (((hit << 16) - (int)p) * 6) >> 5);', '')]),
 ('input: match bit predictor off', 1, [('m0 = eb ? s : -s;', '(void)s;')]),
 ('input: flag-stage opinion off', 1, [('m1 = eb ? msx : -msx;', '(void)msx;')]),
 ('input: direct order-1 off', 1, [('lane(stretch(t, *o1), 2)', 'lane(0, 2)')]),
 ('input: bias off', 1, [('lane(256, 3)', 'lane(0, 3)')]),
 *[(f'mixer: set {k} not selected ({n})', 1, [SETROW[k]]) for k, n in enumerate(['partial byte', 'match opinion', 'previous byte', 'known contexts'])],
 ('mixer: final layer not selected', 1, [('dot(&o, z->w2[c0], 8)', 'dot(&o, z->w2[1], 8)'), ('train(&o, z->w2[c0]', 'train(&o, z->w2[1]')]),
 ('mixer: no rate decay', 1, [('const int rate = 7 + (r->mixed >> 12 < 8 ? 8 - (int)(r->mixed >> 12) : 0);', 'const int rate = 7;')]),
 ('final: no maps', 1, [(P, 'pf + 0 * (p1 + p2)')]),
 ('final: order-1 map only', 1, [(P, '((void)p2, (pf + p1 + 1) >> 1)')]),
 ('final: expected-byte map only', 1, [(P, '((void)p1, (pf + p2 + 1) >> 1)')]),
 ('slots: 1 way', 1, [('for (uint32_t i = 0; i < 4; i++) {\n        const uint8_t *s', 'for (uint32_t i = 0; i < 1; i++) {\n        const uint8_t *s')]),
 ('slots: 2 ways', 1, [('for (uint32_t i = 0; i < 4; i++) {\n        const uint8_t *s', 'for (uint32_t i = 0; i < 2; i++) {\n        const uint8_t *s')]),
 ('slots: no check byte', 1, [('chk = h & 255', 'chk = 0')]),
 ('slots: second nibble in its own line', 1, [('h[i] = k < 5 ? m : ((h[i] ^ 1024) & ~1023u) | (m & 1023);\n                if (k < 5)', 'h[i] = m;\n')]),
 ('states: probabilities fixed', 1, [('z->sm[i][g->s[i]] = (uint16_t)(g->p[i] + (((-(int)y & 65535) - g->p[i]) >> 7));', '')]),
 ('states: last bit not kept', 1, [('c && o ? y : 0', '0')]),
]
for m in (1, 3):                         # leave one context out: it then sees only its own index
    mask = int(re.search(r'#define CTX%d (0x\w+)u' % m, SRC)[1], 16)
    for i in range(20):
        if mask >> i & 1 and i != 11:
            line = re.search(r'        (?:case %d|%s):.*?break;' % (i, 'default' if i == 19 else 'case %d' % i), SRC)[0]
            V.append((f'model {m} without context {i}', m, [(line, line.split(':')[0] + ': break;')]))
def run(v):
    name, model, edits = v
    s = SRC
    for a, b in edits:
        if s.count(a) != 1: sys.exit(f'{name}: {s.count(a)} matches for {a!r}')
        s = s.replace(a, b)
    f = f'{OUT}/' + re.sub(r'\W+', '_', name)
    open(f + '.c', 'w').write(s)
    subprocess.run(['cc', '-std=c17', '-O2', '-w', '-Iinclude', '-Isrc', 'research/entropy/cmtest.c', f + '.c', '-o', f], check=True)
    r = subprocess.run([f, '-m', str(model), *sys.argv[1:]], capture_output=True, text=True)
    if r.returncode or r.stdout.count('dcyc=') != len(sys.argv) - 1: return name, model, None
    n = b = c = t = 0
    for l in r.stdout.splitlines():
        w = l.split(); k = dict(x.split('=') for x in w[3:]); n += int(w[1]); b += int(w[2])
        c += float(k['dcyc']) * int(w[1]); t += float(k['dec']) * int(w[1])
    return name, model, (b, c / n, t / n)
os.makedirs(OUT, exist_ok=True)
base = [('model %d as shipped' % m, m, []) for m in range(4)]
with ThreadPoolExecutor(JOBS) as ex: R = list(ex.map(run, base + V))
B = {m: r for _, m, r in R[:4]}
print('| variant | bytes | change | decode cycles/B | ns/B |\n|---|--:|--:|--:|--:|')
for name, m, r in R:
    print(f'| {name} | ' + ('FAILED |' if not r else f'{r[0]} | {100 * (r[0] / B[m][0] - 1):+.2f}% | {r[1]:.0f} | {r[2]:.0f} |'))
