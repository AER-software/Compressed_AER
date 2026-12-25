/* aerc command line. POSIX for atomic publication and binary streams. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE         /* the number of processors */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "aer.h"

enum { IO = 1 << 16 };
static const char *cmd = "aerc";
static int threads = 1;
static char tmp_name[PATH_MAX];   /* pending output, removed on every failure path */

static int fail(const char *what, const char *why) {
    fprintf(stderr, "aerc %s: %s: %s\n", cmd, what, why);
    if (tmp_name[0]) unlink(tmp_name);
    return 1;
}

static void on_signal(int sig) {
    if (tmp_name[0]) unlink(tmp_name);
    signal(sig, SIG_DFL);
    raise(sig);
}

static int usage(void) {
    fputs("usage: aerc pack   [-T THREADS] [-L LEVEL] [-w WLOG] [-b BLOCK] [-r BLOCKS] [-o OUT] [FILE]\n"
          "       aerc unpack [-T THREADS] [-m MAX_OUTPUT] [-M MAX_MEMORY] [-o OUT] [FILE]\n"
          "       aerc test   [-T THREADS] [-m MAX_OUTPUT] [-M MAX_MEMORY] [FILE]\n"
          "       aerc list   [FILE]\n"
          "       aerc bench  [-T THREADS] [-L LEVEL] [-w WLOG] [-b BLOCK] FILE\n"
          "THREADS defaults to the number of processors; it does not change the output.\n"
          "FILE and OUT default to standard streams; '-' also selects them.\n"
          "Existing outputs are never overwritten. Output streamed to stdout is\n"
          "unverified until aerc exits with status 0.\n", stderr);
    return 2;
}

static int parse(const char *s, uint64_t max, uint64_t *v) {
    char *end;
    errno = 0;
    if (*s < '0' || *s > '9') return 0;
    unsigned long long x = strtoull(s, &end, 10);
    if (errno || *end || x > max) return 0;
    *v = x;
    return 1;
}

static int is_std(const char *s) { return !s || !strcmp(s, "-"); }

/* Output goes to a temporary file in the target directory, readable by no more users than the input,
   then publish() names it. */
static FILE *open_out(const char *path, FILE *in) {
    if (is_std(path)) return stdout;
    struct stat st;
    if (!lstat(path, &st)) { fail(path, "already exists"); return NULL; }
    const char *slash = strrchr(path, '/');
    int dir = slash ? (int)(slash - path) + 1 : 0;
    if (snprintf(tmp_name, sizeof tmp_name, "%.*s.aer-tmpXXXXXX", dir, path) >= (int)sizeof tmp_name) {
        tmp_name[0] = 0;
        fail(path, "name too long");
        return NULL;
    }
    int fd = mkstemp(tmp_name);
    if (fd < 0) { tmp_name[0] = 0; fail(path, strerror(errno)); return NULL; }
    mode_t mask = umask(0), mode = 0666;
    umask(mask);
    if (!fstat(fileno(in), &st) && S_ISREG(st.st_mode)) mode = st.st_mode & 0666;
    FILE *f = fchmod(fd, mode & ~mask) ? NULL : fdopen(fd, "wb");
    if (!f) { int e = errno; close(fd); fail(path, strerror(e)); }
    return f;
}

/* link() fails if the destination exists. Filesystems without hard links get an exclusive placeholder that
   rename() then replaces. */
static int publish(const char *path) {
    if (!link(tmp_name, path)) return !unlink(tmp_name) || errno == ENOENT;
    if (errno == EEXIST) return 0;
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return 0;
    close(fd);
    if (!rename(tmp_name, path)) return 1;
    int e = errno;
    unlink(path);
    errno = e;
    return 0;
}

static int close_out(FILE *f, const char *path) {
    int bad = fflush(f) || ferror(f);
    if (f == stdout) return bad ? fail("stdout", "write error") : 0;
    if (!bad && fsync(fileno(f))) bad = 1;
    if (fclose(f)) bad = 1;
    if (bad) return fail(path, "write error");
    if (!publish(path)) return fail(path, strerror(errno));
    tmp_name[0] = 0;
    return 0;
}

static int do_pack(FILE *in, FILE *out, const char *name, aer_params *p) {
    static uint8_t ibuf[IO], obuf[IO];
    struct stat st;
    aer_enc *e;
    if (!fstat(fileno(in), &st) && S_ISREG(st.st_mode) && in != stdin) p->content_size = (uint64_t)st.st_size;
    aer_status s = aer_enc_new(&e, p);
    if (s) return fail(name, aer_strerror(s));
    size_t n, used, made;
    while ((n = fread(ibuf, 1, IO, in)) > 0) {
        for (size_t i = 0;;) {
            s = aer_enc_update(e, ibuf + i, n - i, &used, obuf, IO, &made);
            i += used;
            if (s < 0 || fwrite(obuf, 1, made, out) != made) goto done;
            if (s == AER_OK) break;
        }
    }
    if (ferror(in)) { aer_enc_free(e); return fail(name, "read error"); }
    do {
        s = aer_enc_finish(e, obuf, IO, &made);
        if (s < 0 || fwrite(obuf, 1, made, out) != made) break;
    } while (s == AER_MORE);
done:
    aer_enc_free(e);
    if (s < 0) return fail(name, s == AER_E_PARAM ? "file size changed while reading" : aer_strerror(s));
    return ferror(out) ? fail(name, "write error") : 0;
}

/* out == NULL verifies only. If `ask`, a memory limit that is too low is returned as such instead of failing. */
static int do_unpack(FILE *in, FILE *out, const char *name, const aer_limits *l, int ask) {
    static uint8_t ibuf[IO], obuf[IO];
    aer_dec *d;
    aer_status s = aer_dec_new(&d, l);
    if (s) return fail(name, aer_strerror(s));
    size_t n = 0, used, made;
    s = AER_MORE;
    while (s == AER_MORE && (n = fread(ibuf, 1, IO, in)) > 0) {
        size_t i = 0;
        do {
            s = aer_dec_update(d, ibuf + i, n - i, &used, obuf, IO, &made);
            i += used;
            if (made && out && fwrite(obuf, 1, made, out) != made) {
                aer_dec_free(d);
                return fail(name, "write error");
            }
        } while (s == AER_MORE && (i < n || made == IO));
        if (s == AER_OK && (i < n || fgetc(in) != EOF)) {
            aer_dec_free(d);
            return fail(name, "CORRUPT (trailing data)");
        }
    }
    if (s == AER_MORE) s = aer_dec_finish(d);
    aer_dec_free(d);
    if (ferror(in)) return fail(name, "read error");
    if (ask && s == AER_E_MEMORY_LIMIT) return s;
    return s ? fail(name, aer_strerror(s)) : 0;
}

/* With the memory limit of unpack, so that a file is not called good which unpack then refuses; only with a warning if it needs more. */
static int verify(FILE *out, const char *path) {
    aer_limits l;
    aer_limits_init(&l);
    l.max_output = UINT64_MAX;
    l.threads = threads;
    int rc = AER_E_MEMORY_LIMIT;
    if (fflush(out)) return fail(path, "write error");
    for (int more = 0; more < 2 && rc == AER_E_MEMORY_LIMIT; more++) {
        if (more) {
            l.max_memory = SIZE_MAX;
            fprintf(stderr, "aerc %s: %s: warning: unpack needs a higher memory limit for this file (-M)\n", cmd, path);
        }
        FILE *f = fopen(tmp_name, "rb");
        if (!f) return fail(path, "cannot reopen for verification");
        rc = do_unpack(f, NULL, path, &l, !more);
        fclose(f);
    }
    return rc;
}

static int skip(FILE *in, uint32_t n) {
    static uint8_t buf[IO];
    while (n) {
        size_t k = n < IO ? n : IO;
        if (fread(buf, 1, k, in) != k) return 0;
        n -= (uint32_t)k;
    }
    return 1;
}

/* Walks headers without decoding payloads. */
static int do_list(FILE *in, const char *name) {
    static const char *const types[] = {"raw", "run", "lz", "cm", "lza", "bwt", "words"};
    uint8_t h[24];
    size_t have = 0;
    int c;
    aer_frame_info f;
    aer_block_info b;
    aer_status s = AER_E_TRUNCATED;
    while (s == AER_E_TRUNCATED && (c = fgetc(in)) != EOF) {
        h[have++] = (uint8_t)c;
        s = aer_read_frame_info(h, have, &f);
    }
    if (s) return fail(name, aer_strerror(s));
    printf("%s: window 2^%u, checksum %s\n", name, f.window_log, f.has_checksum ? "xxh64/32" : "none");
    printf("%10s %5s %5s %10s %10s\n", "offset", "type", "reset", "raw", "stored");
    uint64_t total = 0, pos = f.header_size;
    do {
        have = 0;
        s = AER_E_TRUNCATED;
        while (s == AER_E_TRUNCATED && (c = fgetc(in)) != EOF) {
            h[have++] = (uint8_t)c;
            s = aer_read_block_info(h, have, &b);
        }
        if (s) return fail(name, aer_strerror(s));
        printf("%10llu %5s %5s %10u %10zu\n", (unsigned long long)pos, types[b.type], b.reset ? "yes" : "-",
               b.raw_len, b.header_size + b.payload_len);
        if (!skip(in, b.payload_len)) return fail(name, aer_strerror(AER_E_TRUNCATED));
        pos += b.header_size + b.payload_len;
        total += b.raw_len;
    } while (!b.last);
    uint32_t tail = f.has_checksum ? 4 : 0;
    if (!skip(in, tail)) return fail(name, aer_strerror(AER_E_TRUNCATED));
    if (fgetc(in) != EOF) return fail(name, "CORRUPT (trailing data)");
    if (f.content_size != UINT64_MAX && f.content_size != total) return fail(name, "CORRUPT");
    printf("total %llu -> %llu bytes (contents not verified)\n", (unsigned long long)total,
           (unsigned long long)(pos + tail));
    return 0;
}

static double cpu_now(void) { return (double)clock() / CLOCKS_PER_SEC; }

static int do_bench(FILE *in, const char *name, const aer_params *p) {
    if (fseeko(in, 0, SEEK_END)) return fail(name, "bench needs a regular file");
    off_t size = ftello(in);
    rewind(in);
    if (size < 0 || (uint64_t)size > UINT32_MAX) return fail(name, "bench needs a file below 4 GiB");
    size_t n = (size_t)size, cap = aer_compress_bound(n), z = 0, m = 0;
    uint8_t *x = malloc(n + 1), *y = malloc(cap), *w = malloc(n + 1);
    int rc = 0;
    if (!x || !y || !w) rc = fail(name, "NOMEM");
    else if (fread(x, 1, n, in) != n) rc = fail(name, "read error");
    else {
        aer_limits l;
        aer_limits_init(&l);
        l.max_memory = SIZE_MAX;
        l.threads = p->threads;
        double t0 = cpu_now();
        aer_status s = aer_encode(y, cap, &z, x, n, p);
        double t1 = cpu_now();
        if (!s) s = aer_decode(w, n, &m, y, z, NULL, &l);
        double t2 = cpu_now(), mib = (double)n / 1048576;
        if (s) rc = fail(name, aer_strerror(s));
        else if (m != n || memcmp(x, w, n)) rc = fail(name, "ROUND TRIP MISMATCH");
        else
            printf("%s: %zu -> %zu bytes, %.4f bits/byte, encode %.1f MiB/s, decode %.1f MiB/s\n", name, n, z,
                   n ? 8.0 * (double)z / (double)n : 0.0, t1 > t0 ? mib / (t1 - t0) : 0.0,
                   t2 > t1 ? mib / (t2 - t1) : 0.0);
    }
    free(x); free(y); free(w);
    return rc;
}

int main(int argc, char **argv) {
    if (argc < 2) return usage();
    cmd = argv[1];
    if (!strcmp(cmd, "version")) { printf("aerc %s\n", aer_version()); return 0; }
    int pack = !strcmp(cmd, "pack"), unpack = !strcmp(cmd, "unpack"), test = !strcmp(cmd, "test");
    int list = !strcmp(cmd, "list"), bench = !strcmp(cmd, "bench");
    if (!(pack || unpack || test || list || bench)) return usage();
    const char *allowed = pack ? "o:L:w:b:r:T:" : unpack ? "o:m:M:T:" : test ? "m:M:T:" : bench ? "L:w:b:T:" : "";
    const char *out_path = NULL;
    aer_params p;
    aer_limits l;
    aer_params_init(&p);
    aer_limits_init(&l);
    long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    threads = cpus > 0 && cpus < 64 ? (int)cpus : 1;
    int opt;
    uint64_t v = 0;
    optind = 2;
    while ((opt = getopt(argc, argv, allowed)) != -1) {
        if (opt == '?') return usage();
        if (opt == 'o') { out_path = optarg; continue; }
        if (!parse(optarg, opt == 'm' ? UINT64_MAX : opt == 'M' ? SIZE_MAX : INT32_MAX, &v)) return usage();
        if (opt == 'T') threads = (int)v;
        if (opt == 'L') p.level = (int)v;
        if (opt == 'w') p.window_log = (unsigned)v;
        if (opt == 'b') p.block_size = (uint32_t)v;
        if (opt == 'r') p.reset_blocks = (uint32_t)v;
        if (opt == 'm') l.max_output = v;
        if (opt == 'M') l.max_memory = (size_t)v;
    }
    p.threads = l.threads = threads;
    if (argc - optind > 1 || (bench && optind == argc)) return usage();
    const char *in_path = optind < argc ? argv[optind] : NULL;
    const char *name = is_std(in_path) ? "stdin" : in_path;
    FILE *in = is_std(in_path) ? stdin : fopen(in_path, "rb");
    if (!in) return fail(name, strerror(errno));
    static const int sigs[] = {SIGINT, SIGTERM, SIGHUP};
    for (int i = 0; i < 3; i++)
        if (signal(sigs[i], on_signal) == SIG_IGN) signal(sigs[i], SIG_IGN);   /* nohup */
    int rc;
    if (list) rc = do_list(in, name);
    else if (bench) rc = do_bench(in, name, &p);
    else if (test) rc = do_unpack(in, NULL, name, &l, 0);
    else {
        FILE *out = open_out(out_path, in);
        if (!out) return 1;
        rc = pack ? do_pack(in, out, name, &p) : do_unpack(in, out, name, &l, 0);
        /* The original may be deleted next, so an archive is decoded once before it gets its name. */
        if (pack && !rc && out != stdout) rc = verify(out, out_path);
        if (!rc) rc = close_out(out, out_path);
    }
    if (in != stdin) fclose(in);
    return rc;
}
