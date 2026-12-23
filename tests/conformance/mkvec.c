/* Test-vector assembler. Only XXH64 and, for the operation `cm`, the model of section 6 are shared with
   aer-ref; the check values of FORMAT.md 6.10 (payloads made by another implementation) vouch for the model.
     mkvec DESC DIR        write NAME.hex and NAME.out or NAME.err (hex) for each vector in DESC
     mkvec -b DESC DIR     the same in binary: NAME.aer, NAME.out or NAME.err
     mkvec -x HEXDIR DIR   convert all of HEXDIR to that form, adding every proper prefix of the vectors
                           named trunc-* as cut-*, expected to be TRUNCATED
     mkvec -g DIR          write the round-trip input files

   DESC holds one operation per line, `#` starts a comment. Numbers are C literals; `V*N` repeats V.
     vec NAME              start a vector
     err NAME              it must fail with this error (otherwise the expected content is checked)
     frame FLAGS WLOG [SIZE]   magic, flags, wlog, optional size, header check
     hcheck                header check of everything so far, for hand-made headers
     block [.|R|L|RL] TYPE RAWLEN   tag and raw_len (TYPE is raw, run, lz, cm or a number)
     {  ...  }             payload with comp_len in front
     checksum              low 32 bits of XXH64 of the expected content
     hex B..   str TEXT   fill N B   ramp N B (B, B+1, ..)   varint V..
     rand N SEED [K]       N pseudorandom bytes, or the first K letters if given
     spec                  the 100000 bytes of FORMAT.md 6.10
     m0 S..   m1 S         symbol stream, mode 0 or 1; symbol bV means bucket(V)
     table MAXSYM NIBBLE.. mode 2 byte and code-length table; NIBBLE.. is written as given
     code [+K|-K] S..      nbytes and the symbols in the code of the last table; nbytes is off by K
     bits V:K ..           bit string of K-bit fields, zero padded
     seqs LL,ML,OF ..      mode 0 streams and extra bits; ML is the match length, OF the offset value
     cm CFG THR [WRITTEN]  CM payload for the expected content added since `block`. Continues the model state
                           since the last RESET, or starts a new one if CFG differs. WRITTEN replaces the
                           cfg byte in the frame.
     cm-ruled-out CFG THR  the same, but the first flag is coded as a miss although the byte is the expected one
     expect N HASH         check that the frame since `{` has N bytes with this XXH64 (hex)
     xor B                 xor the last byte written with B
     cut N                 drop the last N bytes
   The byte operations hex, str, fill, ramp, rand and spec write the frame; with prefix `out:` they write the expected
   content, and with prefix `+` both. `out:copy DIST LEN` repeats earlier expected content. */
#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define AER_REF_NO_MAIN
#include "../../reference/aer_ref.c"

typedef struct { uint8_t *p; size_t n, cap; } buf;
typedef struct { unsigned sym, nextra; uint32_t extra; } bucket;

static unsigned line_no;

static void die(const char *what)
{
    fprintf(stderr, "mkvec: line %u: %s\n", line_no, what);
    exit(1);
}

static void put(buf *b, unsigned v)
{
    if (b->n == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 1024;
        b->p = realloc(b->p, b->cap);
        if (!b->p) die("out of memory");
    }
    b->p[b->n++] = (uint8_t)v;
}

static void put_varint(buf *b, uint64_t v)
{
    while (v >= 128) {
        put(b, (unsigned)(v % 128) + 128);
        v /= 128;
    }
    put(b, (unsigned)v);
}

/* ---------- bits ---------- */

typedef struct { buf *b; unsigned acc, fill; } bitout;

static void put_bit(bitout *o, unsigned bit)
{
    o->acc += bit << o->fill;
    if (++o->fill == 8) {
        put(o->b, o->acc);
        o->acc = o->fill = 0;
    }
}
static void put_bits(bitout *o, uint32_t v, unsigned k)
{
    for (unsigned i = 0; i < k; i++) put_bit(o, (v >> i) & 1);
}
static void flush_bits(bitout *o)
{
    if (o->fill) put(o->b, o->acc);
    o->acc = o->fill = 0;
}

/* Found by search over the bucket bases rather than by the formula in the spec. */
static bucket to_bucket(uint64_t v)
{
    if (v < 16) return (bucket){ (unsigned)v, 0, 0 };
    if (v >> 31) die("bucket value out of range");
    unsigned sym = 16, nextra = 2;
    uint64_t base = 16;
    while (v >= base + (1u << nextra)) {
        base += 1u << nextra;
        if (++sym % 4 == 0) nextra++;
    }
    return (bucket){ sym, nextra, (uint32_t)(v - base) };
}

/* ---------- parsing ---------- */

static char *next_word(char **s)
{
    char *w = *s + strspn(*s, " \t");
    if (!*w) return NULL;
    *s = w + strcspn(w, " \t");
    if (**s) *(*s)++ = 0;
    return w;
}

static uint64_t number(const char *w, char **end)
{
    if (!w || !isdigit((unsigned char)*w)) die("number expected");
    return strtoull(w, end, 0);
}

static uint64_t arg(char **s)
{
    char *end;
    uint64_t v = number(next_word(s), &end);
    if (*end) die("bad number");
    return v;
}

/* One symbol word, V or bV with optional *N. Returns 0 at the end of the line. */
static int symbol(char **s, unsigned *sym, uint64_t *rep)
{
    char *w = next_word(s), *end;
    if (!w) return 0;
    int b = *w == 'b';
    uint64_t v = number(w + b, &end);
    *rep = *end == '*' ? number(end + 1, &end) : 1;
    if (*end) die("bad symbol");
    if (b) v = to_bucket(v).sym;
    if (v > 255) die("symbol out of range");
    *sym = (unsigned)v;
    return 1;
}

static uint64_t field(char **p)
{
    uint64_t v = number(*p, p);
    if (**p == ',') ++*p;
    return v;
}

/* ---------- operations ---------- */

static unsigned table_len[256];

static void put_table(buf *b, char *s)
{
    unsigned v, nib[1024], n = 0, at = 0;
    uint64_t rep;
    unsigned maxsym = (unsigned)arg(&s);
    while (symbol(&s, &v, &rep))
        while (rep--) {
            if (v > 15 || n == 1024) die("bad nibble");
            nib[n++] = v;
        }
    put(b, 2);
    put(b, maxsym);
    for (unsigned i = 0; i < n; i += 2) put(b, nib[i] + 16 * (i + 1 < n ? nib[i + 1] : 0));

    /* Lengths for `code`. Lenient, since the table may be wrong on purpose. */
    memset(table_len, 0, sizeof table_len);
    for (unsigned i = 0; i < n;) {
        unsigned op = nib[i++], run = 1, value = op;
        unsigned r = i < n ? nib[i] : 0, r2 = i + 1 < n ? nib[i + 1] : 0;
        if (op == 13) { value = at ? table_len[at - 1] : 0; run = r + 3; i += 1; }
        if (op == 14) { value = 0; run = r + 3; i += 1; }
        if (op == 15) { value = 0; run = 16 * r + r2 + 19; i += 2; }
        while (run-- && at < 256) table_len[at++] = value;
    }
}

static void put_code(buf *b, char *s)
{
    unsigned code[256], c = 0, sym;
    uint64_t rep;
    long off = 0;
    s += strspn(s, " \t");
    if (*s == '+' || *s == '-') off = strtol(next_word(&s), NULL, 10);
    for (unsigned l = 1; l <= 12; l++, c *= 2)
        for (unsigned i = 0; i < 256; i++)
            if (table_len[i] == l) code[i] = c++;
    buf t = { 0 };
    bitout o = { &t, 0, 0 };
    while (symbol(&s, &sym, &rep)) {
        if (!table_len[sym]) die("symbol has no code");
        while (rep--)
            for (unsigned l = table_len[sym]; l-- > 0;) put_bit(&o, (code[sym] >> l) & 1);
    }
    flush_bits(&o);
    put_varint(b, (uint64_t)((long)t.n + off));
    for (size_t i = 0; i < t.n; i++) put(b, t.p[i]);
    free(t.p);
}

static void put_seqs(buf *b, char *s)
{
    buf stream[3] = { { 0 }, { 0 }, { 0 } }, ex = { 0 };
    bitout o = { &ex, 0, 0 };
    char *w;
    while ((w = next_word(&s))) {
        uint64_t v[3];
        for (int i = 0; i < 3; i++) v[i] = field(&w);
        if (*w || v[1] < 3) die("bad sequence");
        v[1] -= 3;
        for (int i = 0; i < 3; i++) {
            bucket k = to_bucket(v[i]);
            put(&stream[i], k.sym);
            put_bits(&o, k.extra, k.nextra);
        }
    }
    flush_bits(&o);
    for (int i = 0; i < 3; i++) {
        put(b, 0);
        for (size_t j = 0; j < stream[i].n; j++) put(b, stream[i].p[j]);
        free(stream[i].p);
    }
    for (size_t j = 0; j < ex.n; j++) put(b, ex.p[j]);
    free(ex.p);
}

static unsigned put_block(buf *b, char *s)
{
    static const char *const names[] = { "raw", "run", "lz", "cm" };
    char *w = next_word(&s);
    unsigned tag = 0, type = 99;
    if (!w) die("block flags missing");
    if (strchr(w, 'R')) tag |= 8;
    if (strchr(w, 'L')) tag |= 128;
    w = next_word(&s);
    if (!w) die("block type missing");
    for (unsigned i = 0; i < 4; i++)
        if (!strcmp(w, names[i])) type = i;
    if (type == 99) type = (unsigned)number(w, &w);
    put(b, tag | type);
    put_varint(b, arg(&s));
    return tag;
}

/* hex, str, fill, ramp, rand, copy */
static int byte_op(buf *b, const char *op, char *s)
{
    if (!strcmp(op, "hex")) {
        char *w;
        while ((w = next_word(&s)))
            for (; *w; w += 2) {
                char d[3] = { w[0], w[1], 0 }, *end;
                unsigned long v = strtoul(d, &end, 16);
                if (*end || !w[1]) die("bad hex");
                put(b, (unsigned)v);
            }
    } else if (!strcmp(op, "str")) {
        while (*s) put(b, (unsigned char)*s++);
    } else if (!strcmp(op, "fill") || !strcmp(op, "ramp")) {
        uint64_t n = arg(&s), v = arg(&s);
        for (uint64_t i = 0; i < n; i++) put(b, (unsigned)(v + (*op == 'r' ? i : 0)));
    } else if (!strcmp(op, "rand")) {
        uint64_t n = arg(&s);
        uint32_t x = (uint32_t)arg(&s);
        char *w = next_word(&s);
        unsigned letters = w ? (unsigned)number(w, &w) : 0;
        while (n--) {
            x = x * 1103515245u + 12345u;
            put(b, letters ? 'a' + (x >> 16) % letters : x >> 23);
        }
    } else if (!strcmp(op, "spec")) {
        size_t base = b->n;
        uint32_t v = 1;
        for (size_t i = 0; i < 100000; i++) {
            v = v * 1103515245u + 12345u;
            uint32_t q = v >> 16;
            if (i < 1000 || q % 200 == 0) put(b, q % 11 == 0 ? 10 : 32 + q % 64);
            else put(b, b->p[base + i - 1000 + 7 * ((i / 5000) % 3)]);
        }
        if (ref_xxh64(b->p + base, 100000, 0) != 0x18159da9f9bcf0ddu) die("wrong content");
    } else if (!strcmp(op, "copy")) {
        uint64_t d = arg(&s), n = arg(&s);
        if (d < 1 || d > b->n) die("bad copy");
        while (n--) put(b, b->p[b->n - d]);
    } else {
        return 0;
    }
    return 1;
}

/* ---------- CM payloads ---------- */

static struct { cm *model; unsigned wlog; size_t reset_at, block_at; int lie; } cms;

/* The counterpart of cm_decode: the content is known, so the event is, too. */
static unsigned cm_encode(cm *m, uint32_t p)
{
    unsigned c = m->out[m->at], y = m->bit < 0 ? c == (unsigned)m->q : (c >> (7 - m->bit)) & 1;
    if (cms.lie && m->bit < 0 && y) cms.lie = y = 0;
    uint32_t mid = (uint32_t)(m->x1 + (((uint64_t)m->x2 - m->x1) * p >> 16));
    if (y) m->x2 = mid;
    else m->x1 = mid + 1;
    for (; (m->x1 ^ m->x2) < 1u << 24; m->x1 <<= 8, m->x2 = m->x2 << 8 | 255) put(m->user, m->x1 >> 24);
    return y;
}

static void put_cm(buf *b, const buf *out, char *s)
{
    char *w;
    unsigned cfg = (unsigned)arg(&s), thr = (unsigned)arg(&s), written = cfg;
    if ((w = next_word(&s))) written = (unsigned)number(w, &w);
    if (cms.model && cms.model->cfg != cfg) {
        cm_free(cms.model);
        cms.model = NULL;
    }
    if (!cms.model && !(cms.model = cm_new(cfg, cms.block_at))) die("out of memory");
    cm *m = cms.model;
    size_t window = (size_t)1 << cms.wlog, lo = cms.reset_at;
    if (cms.block_at > lo + window) lo = cms.block_at - window;
    m->decide = cm_encode;
    m->user = b;
    put(b, written);
    put(b, thr);
    cm_start_block(m, out->p, cms.block_at, lo);
    for (; m->at < out->n; m->at++)
        if (cm_byte(m, thr) != out->p[m->at]) die("CM encoder out of step");
    uint32_t t;
    unsigned k = cm_final(m, &t);
    for (unsigned i = 0; i < k; i++) put(b, (t >> (24 - 8 * i)) & 255);
}

/* ---------- output ---------- */

static FILE *create(const char *dir, const char *name, const char *ext)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.%s", dir, name, ext);
    FILE *f = fopen(path, "wb");
    if (!f) die(path);
    return f;
}

static void write_bytes(FILE *f, const buf *b, int binary)
{
    if (binary) {
        if (b->n) fwrite(b->p, 1, b->n, f);
    } else {
        for (size_t i = 0; i < b->n; i++) fprintf(f, "%02x%s", b->p[i], i % 32 == 31 ? "\n" : " ");
        if (b->n % 32) fputc('\n', f);
        if (b->n == 0) fputs("# no bytes\n", f);
    }
    if (ferror(f) || fclose(f)) die("write error");
}

static void write_error(const char *dir, const char *name, const char *error)
{
    FILE *f = create(dir, name, "err");
    fprintf(f, "%s\n", error);
    if (fclose(f)) die("write error");
}

static void finish_vector(const char *dir, const char *name, const char *error, buf *fr, buf *out, int binary)
{
    if (!*name) return;
    write_bytes(create(dir, name, binary ? "aer" : "hex"), fr, binary);
    if (*error) {
        write_error(dir, name, error);
    } else {
        write_bytes(create(dir, name, "out"), out, binary);
    }
    fr->n = out->n = 0;
}

static void assemble(const char *desc, const char *dir, int binary)
{
    static char line[65536];
    char name[128] = "", error[32] = "";
    buf fr = { 0 }, out = { 0 };
    size_t payload_at = 0;
    FILE *f = fopen(desc, "r");
    if (!f) die(desc);
    while (fgets(line, sizeof line, f)) {
        line_no++;
        line[strcspn(line, "#\r\n")] = 0;
        char *s = line, *op = next_word(&s), *w;
        if (!op) continue;
        if (!strcmp(op, "vec")) {
            finish_vector(dir, name, error, &fr, &out, binary);
            if (!(w = next_word(&s))) die("name missing");
            snprintf(name, sizeof name, "%s", w);
            *error = 0;
        } else if (!strcmp(op, "err")) {
            if (!(w = next_word(&s))) die("error missing");
            snprintf(error, sizeof error, "%s", w);
        } else if (!strcmp(op, "frame")) {
            put(&fr, 'A'), put(&fr, 'E'), put(&fr, 'R'), put(&fr, 1);
            put(&fr, (unsigned)arg(&s));
            put(&fr, cms.wlog = (unsigned)arg(&s));
            if ((w = next_word(&s))) put_varint(&fr, number(w, &w));
            put(&fr, (unsigned)(ref_xxh64(fr.p, fr.n, 0) & 255));
        } else if (!strcmp(op, "hcheck")) {
            put(&fr, (unsigned)(ref_xxh64(fr.p, fr.n, 0) & 255));
        } else if (!strcmp(op, "block")) {
            cms.block_at = out.n;
            if (put_block(&fr, s) & 8) {
                cms.reset_at = out.n;
                cm_free(cms.model);
                cms.model = NULL;
            }
        } else if (!strcmp(op, "{")) {
            payload_at = fr.n;
        } else if (!strcmp(op, "}")) {
            buf t = { 0 };
            for (size_t i = payload_at; i < fr.n; i++) put(&t, fr.p[i]);
            fr.n = payload_at;
            put_varint(&fr, t.n);
            for (size_t i = 0; i < t.n; i++) put(&fr, t.p[i]);
            free(t.p);
        } else if (!strcmp(op, "checksum")) {
            uint64_t h = ref_xxh64(out.p, out.n, 0);
            for (int i = 0; i < 4; i++) put(&fr, (unsigned)(h >> (8 * i)) & 255);
        } else if (!strcmp(op, "varint")) {
            while ((w = next_word(&s))) put_varint(&fr, number(w, &w));
        } else if (!strcmp(op, "m0") || !strcmp(op, "m1")) {
            unsigned sym;
            uint64_t rep;
            put(&fr, op[1] == '1');
            while (symbol(&s, &sym, &rep))
                while (rep--) put(&fr, sym);
        } else if (!strcmp(op, "table")) {
            put_table(&fr, s);
        } else if (!strcmp(op, "code")) {
            put_code(&fr, s);
        } else if (!strcmp(op, "bits")) {
            bitout o = { &fr, 0, 0 };
            while ((w = next_word(&s))) {
                uint64_t v = number(w, &w);
                if (*w++ != ':') die("bad bit field");
                put_bits(&o, (uint32_t)v, (unsigned)number(w, &w));
            }
            flush_bits(&o);
        } else if (!strcmp(op, "seqs")) {
            put_seqs(&fr, s);
        } else if (!strcmp(op, "cm")) {
            put_cm(&fr, &out, s);
        } else if (!strcmp(op, "cm-ruled-out")) {
            cms.lie = 1;
            put_cm(&fr, &out, s);
            if (cms.lie) die("no flag to falsify");
        } else if (!strcmp(op, "expect")) {
            uint64_t n = arg(&s);
            if (fr.n - payload_at != n || !(w = next_word(&s))
                || ref_xxh64(fr.p + payload_at, (size_t)n, 0) != strtoull(w, NULL, 16)) die("payload differs");
        } else if (!strcmp(op, "xor")) {
            if (!fr.n) die("nothing to change");
            fr.p[fr.n - 1] ^= (uint8_t)arg(&s);
        } else if (!strcmp(op, "cut")) {
            uint64_t n = arg(&s);
            if (n > fr.n) die("cut too long");
            fr.n -= (size_t)n;
        } else if (!strncmp(op, "out:", 4)) {
            if (!byte_op(&out, op + 4, s)) die("unknown operation");
        } else if (*op == '+') {
            size_t from = out.n;
            if (!byte_op(&out, op + 1, s)) die("unknown operation");
            for (size_t i = from; i < out.n; i++) put(&fr, out.p[i]);
        } else if (!strcmp(op, "copy") || !byte_op(&fr, op, s)) {
            die("unknown operation");
        }
    }
    finish_vector(dir, name, error, &fr, &out, binary);
    free(fr.p);
    free(out.p);
    fclose(f);
}

static buf unhex(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) die(path);
    buf b = { 0 };
    int c, high = -1;
    while ((c = fgetc(f)) != EOF) {
        if (c == '#')
            while (c != '\n' && c != EOF) c = fgetc(f);
        if (c == EOF) break;
        if (isspace(c)) continue;
        if (!isxdigit(c)) die("bad hex file");
        int v = isdigit(c) ? c - '0' : tolower(c) - 'a' + 10;
        if (high < 0) high = v;
        else put(&b, (unsigned)(high * 16 + v)), high = -1;
    }
    if (high >= 0) die("odd number of hex digits");
    fclose(f);
    return b;
}

static void convert(const char *from, const char *to)
{
    DIR *d = opendir(from);
    struct dirent *e;
    unsigned n = 0;
    if (!d) die(from);
    while ((e = readdir(d))) {
        char path[1024], name[256], cut[300], word[32] = "";
        size_t len = strlen(e->d_name);
        if (len < 5 || strcmp(e->d_name + len - 4, ".hex")) continue;
        snprintf(name, sizeof name, "%.*s", (int)len - 4, e->d_name);
        n++;

        snprintf(path, sizeof path, "%s/%s.hex", from, name);
        buf b = unhex(path);
        write_bytes(create(to, name, "aer"), &b, 1);
        if (!strncmp(name, "trunc-", 6))
            for (size_t k = 0; k < b.n; k++) {
                buf prefix = { b.p, k, 0 };
                snprintf(cut, sizeof cut, "cut-%s-at-%zu", name, k);
                write_bytes(create(to, cut, "aer"), &prefix, 1);
                write_error(to, cut, "TRUNCATED");
            }
        free(b.p);

        snprintf(path, sizeof path, "%s/%s.err", from, name);
        FILE *f = fopen(path, "r");
        if (f) {
            if (fscanf(f, "%31s", word) != 1) die(path);
            fclose(f);
            write_error(to, name, word);
        } else {
            snprintf(path, sizeof path, "%s/%s.out", from, name);
            b = unhex(path);
            write_bytes(create(to, name, "out"), &b, 1);
            free(b.p);
        }
    }
    closedir(d);
    if (n == 0) die("no .hex files");
}

/* ---------- round-trip inputs ---------- */

static uint32_t rng_state = 2463534242u;
static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    return rng_state ^= rng_state << 5;
}

static void generate(const char *dir)
{
    static const size_t sizes[] = { 0, 1, 2, 3, 4, 15, 16, 17, 255, 1023, 1024, 1025, 65535, 65537, 300000 };
    static const char *const words[] = { "error", "warning", "src/main.c", "{\"id\":", "return", "\n", " ",
                                         "0x", "static int", "\xff\xfe", "\r\n", "value", ", ", "commit " };
    static const char *const kinds[] = { "zeros", "random", "text", "skewed", "period", "mixed" };
    for (unsigned k = 0; k < 6; k++)
        for (unsigned z = 0; z < sizeof sizes / sizeof sizes[0]; z++) {
            buf b = { 0 };
            while (b.n < sizes[z]) {
                unsigned kind = k == 5 ? (unsigned)(b.n / 5000) % 5 : k;
                if (kind == 0) put(&b, 0);
                if (kind == 1) put(&b, rng() >> 24);
                if (kind == 2)
                    for (const char *w = words[(rng() >> 8) % 14]; *w; w++) put(&b, (unsigned char)*w);
                if (kind == 3) put(&b, (rng() >> 24) & (rng() >> 24) & (rng() >> 24));
                if (kind == 4) put(&b, (unsigned)(b.n % 251 * 7));
            }
            b.n = sizes[z];
            char name[64];
            snprintf(name, sizeof name, "%s-%zu", kinds[k], sizes[z]);
            write_bytes(create(dir, name, "raw"), &b, 1);
            free(b.p);
        }
}

int main(int argc, char **argv)
{
    if (!self_check()) die("self-check failed");
    if (argc == 3 && !strcmp(argv[1], "-g")) generate(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "-x")) convert(argv[2], argv[3]);
    else if (argc == 4 && !strcmp(argv[1], "-b")) assemble(argv[2], argv[3], 1);
    else if (argc == 3 && argv[1][0] != '-') assemble(argv[1], argv[2], 0);
    else {
        fputs("usage: mkvec [-b] DESC DIR | mkvec -x HEXDIR DIR | mkvec -g DIR\n", stderr);
        return 2;
    }
    return 0;
}
