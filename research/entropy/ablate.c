/* Removes one component of src/entropy/cm.c at a time and measures the result on FILES. Test-only C17, POSIX.
   ablate FILE...   from the repository root; JOBS=3 and OUT=build/ablate in the environment.
   Each variant is encoded, decoded and compared by cmtest. Prints a Markdown table: bytes, change, decode cycles
   and ns per input byte. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static void die(const char *a, const char *b) { fprintf(stderr, "ablate: %s %s\n", a, b); exit(1); }
static void *xr(void *p, size_t n) { p = realloc(p, n); if (!p) die("out of memory", ""); return p; }
typedef struct { const char *name; int model; const char *e[3][2]; } Var;
static Var v[64] = {
    {"model 0 as shipped", 0, {{0}}}, {"model 1 as shipped", 1, {{0}}}, {"model 2 as shipped", 2, {{0}}}, {"model 3 as shipped", 3, {{0}}},
    {"match: no flags, every byte mixed", 1, {{"DEEP = 512", "DEEP = 1 << 30"}, {"else if (p >= thr)", "else if (p > 65536)"}}},
    {"match: no deep path", 1, {{"DEEP = 512", "DEEP = 1 << 30"}}},
    {"match: no 16-byte table", 1, {{"if (r.mlen < 16) try_match(&r, bias, base, lo, pos, *pl, 14);", ""}}},
    {"match: no 6-byte table", 1, {{"if (r.mlen < 16) try_match(&r, bias, base, lo, pos, *ps, 6);", ""}}},
    {"match: pointer dropped on a miss", 1, {{"r.mlen = 0; r.cool = 16;", "r.mlen = 0; r.mptr = 0; r.cool = 16;"}}},
    {"flag: weights fixed", 1, {{"v_store(fw, v_train(v_load(fw), x, v_dup((((hit << 16) - (int)p) * 6) >> 5)));", ""}}},
    {"flag: weights not selected by byte class", 1, {{"(q >= 0 ? t->word[q] : 0) * 16u + t->word[r.c4 & 255] * 8u + ", ""}}},
    {"flag: weights not selected by field", 1, {{"(o != 256 && (int)o != q) * 4u + field_state(&r, o)", "0"}}},
    {"field: no numeric delta (key context everywhere)", 1, {{"case 3: if (numeric)", "case 3: if (0)"}}},
    {"field: pointer off (none of the above)", 1, {{"lo ? *e : 0;\n    return e;", "lo ? 0 : 0;\n    return e;"}}},
    {"start: old weights and flag predictors", 1, {{"{6000, 1400, 3700, 2000}", "{4096, 4096, 4096, 4096}"}, {"? 3700 :", "? 4096 :"}, {"z->fx[k][i] = 0xd000", "z->fx[k][i] = 0xf000"}}},
    {"mixer: final layer not selected", 1, {{"v_load(z->w2[c0])", "v_load(z->w2[1])"}, {"v_store(z->w2[c0]", "v_store(z->w2[1]"}}},
    {"slots: second nibble in its own line for all", 1, {{"k < 4 || nc == 20", "1"}}},
    {"slots: no own line at all", 1, {{"k < 4 || nc == 20", "0"}}},
    {"states: probabilities fixed", 1, {{"z->sm[k][s] = pair(", "(void)pair("}}},
    {"input: match bit predictor off", 1, {{"m0 = eb ? s : -s;", "(void)s;"}}},
    {"input: direct order-1 off", 1, {{"lane(stretch(t, *o1), 2)", "lane(0, 2)"}}},
    {"input: bias off", 1, {{"lane(256, 3)", "lane(0, 3)"}}},
    {"mixer: set 1 not selected (match opinion)", 1, {{"(size_t)(ms ? msel : 0) * 8 + bz", "0"}}},
    {"flag: weights not selected by column", 1, {{"col_bucket(r.col) * 32 + ", ""}}},
    {"flag: no field predictor", 1, {{"o | (r->col < 255 ? r->col : 255) << 9 | r->cmp << 20", "0"}}},
    {"field: mixer sets not selected by it", 1, {{"(set3 * 4 + fs) * 21", "set3 * 84"}}},
    {"match: no realignment after a miss", 1, {{"if (at - lo < NEAR + 4 || at + NEAR >= pos) return;", "return;"}}},
    {"input: run predictor off", 1, {{"m1 = rb ? s : -s;", "(void)s;"}}},
    {"mixer: set 0 not selected (partial byte)", 1, {{"{set0[c0],", "{set0[1],"}}},
    {"mixer: set 0 not selected (quote, byte class)", 1, {{"z->w1[0] + (size_t)(r->inq * 8 + k1) * 256", "z->w1[0]"}}},
    {"mixer: set 2 not selected (byte classes, match length)", 1, {{"z->w1[2] + (size_t)((k3 - 2 < 4u) * 256 + k1 * 32 + k2 * 4 + ml4) * 8", "z->w1[2]"}}},
    {"mixer: set 3 not selected (runs, field, known contexts)", 1, {{"(size_t)((set3 * 4 + fs) * 21 + seen) * 8 + bz", "0"}}},
    {"mixer: set 3 not selected by the run predictor", 1, {{"set3 = runs ? 1 + agree : 0", "set3 = 0"}}},
    {"mixer: trained on every bit", 1, {{"RATE & learn", "RATE"}, {"(((t16 - (int)pf) * 2) >> 5) & learn", "((t16 - (int)pf) * 2) >> 5"}}},
    {"states: no fixed probabilities", 1, {{"fixed = fixed_maps(ctxs)", "fixed = 0"}}},
    {"final: no map", 1, {{"p = (pf + p2 * 3 + 2) >> 2;", "p = pf;"}}},
    {"final: map only", 1, {{"p = (pf + p2 * 3 + 2) >> 2;", "p = p2;"}}},
    {"slots: no check byte", 1, {{"chk = h & 255", "chk = 0"}}},
    {"states: last bit not kept", 1, {{"c && o ? y : 0", "0"}}},
};
static char *src;
static char *edit(char *s, const char *a, const char *b, const char *name) {
    char *p = strstr(s, a); if (!p || strstr(p + 1, a)) die(name, "- the text to replace must occur exactly once");
    size_t la = strlen(a), lb = strlen(b), n = strlen(s); char *o = xr(NULL, n + lb + 1);
    memcpy(o, s, (size_t)(p - s)); memcpy(o + (p - s), b, lb); strcpy(o + (p - s) + lb, p + la); free(s); return o;
}
static int contexts(int n) { /* model 1 without one context: it then sees only its own index */
    char *m = strstr(src, "#define CTX1 0x"); if (!m) die("CTX1", "not found");
    unsigned long mask = strtoul(m + 13, NULL, 16);
    for (int i = 0; i < 21; i++) if (mask >> i & 1 && i != 14) { char k[32], *b = xr(NULL, 512), *name = xr(NULL, 40);
        snprintf(k, sizeof k, "        case %d:", i); char *l = strstr(src, k);
        if (i == 20) { char *d = strstr(src, "        default:"); if (d && (!l || d < l)) l = d; }
        if (!l) die(k, "not found");
        size_t w = strcspn(l, "\n"); char *a = xr(NULL, w + 1); memcpy(a, l, w); a[w] = 0; char *e = strstr(a, "break;"); if (!e) die(k, "has no break"); e[6] = 0;
        snprintf(b, 512, "%.*s: break;", (int)strcspn(a, ":"), a); snprintf(name, 40, "model 1 without context %d", i); v[n++] = (Var){name, 1, {{a, b}}}; }
    return n;
}
static FILE *start(const Var *x, const char *out, int i, int ac, char **av) {
    char f[512]; snprintf(f, sizeof f, "%s/v%d.c", out, i); size_t n = strlen(src); char *s = xr(NULL, n + 1); strcpy(s, src);
    for (int k = 0; k < 3 && x->e[k][0]; k++) s = edit(s, x->e[k][0], x->e[k][1], x->name);
    FILE *o = fopen(f, "w"); if (!o || fputs(s, o) < 0 || fclose(o)) die("write", f); free(s);
    size_t c = 1024 + 4 * strlen(out); for (int k = 1; k < ac; k++) { if (strchr(av[k], '\'')) die("quote in", av[k]); c += strlen(av[k]) + 3; }
    char *cmd = xr(NULL, c); int l = snprintf(cmd, c, "cc -std=c17 -O2 -w -Iinclude -Isrc research/entropy/cmtest.c '%s' -o '%s/v%d' && '%s/v%d' -m %d", f, out, i, out, i, x->model);
    for (int k = 1; k < ac; k++) l += snprintf(cmd + l, c - (size_t)l, " '%s'", av[k]);
    FILE *p = popen(cmd, "r"); if (!p) die("popen", cmd); free(cmd); return p;
}
int main(int ac, char **av) {
    if (ac < 2) { fputs("usage: ablate FILE...\n", stderr); return 2; }
    FILE *f = fopen("src/entropy/cm.c", "rb"); if (!f) die("run it from", "the repository root");
    src = xr(NULL, 1 << 20); size_t n = fread(src, 1, (1 << 20) - 1, f); src[n] = 0; fclose(f);
    int nv = 0; while (v[nv].name) nv++;
    nv = contexts(nv); const char *out = getenv("OUT"), *j = getenv("JOBS"); int jobs = j ? atoi(j) : 3, bad = 0; if (!out) { mkdir("build", 0777); out = "build/ablate"; }
    if (jobs < 1 || jobs > 64) die("JOBS", j);
    mkdir(out, 0777); long base[4] = {0}; FILE *p[64];
    puts("| variant | bytes | change | decode cycles/B | ns/B |\n|---|--:|--:|--:|--:|");
    for (int i = 0; i < nv; i++) { if (i % jobs == 0) for (int k = i; k < nv && k < i + jobs; k++) p[k] = start(&v[k], out, k, ac, av);
        char l[4096]; int rows = 0; double N = 0, c = 0, t = 0; long b = 0;
        while (fgets(l, sizeof l, p[i])) { long sz, z; char *d = strstr(l, "dcyc="), *e = strstr(l, " dec="); if (!d || !e || sscanf(l, "%*s %ld %ld", &sz, &z) != 2) continue;
            rows++; N += (double)sz; b += z; c += atof(d + 5) * (double)sz; t += atof(e + 5) * (double)sz; }
        int ok = !pclose(p[i]) && rows == ac - 1; if (i < 4) base[i] = b;
        if (ok) printf("| %s | %ld | %+.2f%% | %.0f | %.0f |\n", v[i].name, b, 100 * ((double)b / (double)base[v[i].model] - 1), c / N, t / N); else { printf("| %s | FAILED |\n", v[i].name); bad = 1; }
        fflush(stdout); }
    return bad;
}
