/* Codec command-line benchmark. C17, POSIX.
   usage: bench CODECS MANIFEST DATADIR SCRATCHDIR OUT.csv [name-filter]
   CODECS lines:   name|threads|encode command|decode command      ('#' starts a comment line)
     Commands are split on blanks (no shell, no quoting). {i} is the input file, {o} the output file.
     A leading '<' word means stdin comes from {i}; a leading '>' word means stdout goes to {o}.
     {d} is an empty per-run work directory, used as the child's cwd; {b} is $BENCH_BIN;
     {f} is always the original input path (zpaq needs the stored name to extract).
   MANIFEST: CSV whose first six columns are file,family,split,bytes,sha256,project (quotes around fields are accepted).
   name-filter: run only the codec with exactly this name.
   One CSV row per (codec, file). ok=1 only if both exits are 0 and the decoded bytes are identical.
   Compressed size is the size of the complete file the encoder produced. CPU is user+sys of the child tree
   (wait4). Peak RSS is ru_maxrss in bytes on macOS (KiB on Linux, converted). The holdout split is refused. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { ARGS = 64, LINE = 4096 };
static const char *bin = "", *work, *orig;
static char cenc[LINE], cdec[LINE];
static volatile sig_atomic_t child;
static unsigned limit_s = 1800;

static void die(const char *m) { perror(m); exit(2); }
static void on_alarm(int s) { (void)s; if (child > 0) kill((pid_t)child, SIGKILL); }

struct run { double wall, cpu; long long rss; int code; };

/* Expand {i} {o} {d} {b} in one word. */
static char *expand(const char *w, const char *in, const char *out) {
    char buf[LINE]; size_t n = 0;
    while (*w) {
        const char *s = NULL;
        if (w[0] == '{' && w[1] && w[2] == '}')
            s = w[1] == 'i' ? in : w[1] == 'o' ? out : w[1] == 'd' ? work : w[1] == 'b' ? bin : w[1] == 'f' ? orig : NULL;
        size_t k = s ? strlen(s) : 1;
        if (n + k >= sizeof buf) { errno = E2BIG; die("command"); }
        memcpy(buf + n, s ? s : w, k); n += k; w += s ? 3 : 1;
    }
    buf[n] = 0;
    char *r = strdup(buf);
    if (!r) die("memory");
    return r;
}

static struct run execute(const char *cmd, const char *in, const char *out) {
    char copy[LINE], *av[ARGS + 1], *save = NULL; int ac = 0, redir_in = 0, redir_out = 0;
    snprintf(copy, sizeof copy, "%s", cmd);
    for (char *w = strtok_r(copy, " \t", &save); w; w = strtok_r(NULL, " \t", &save)) {
        if (!strcmp(w, "<")) redir_in = 1;
        else if (!strcmp(w, ">")) redir_out = 1;
        else if (ac < ARGS) av[ac++] = expand(w, in, out);
        else { errno = E2BIG; die("command"); }
    }
    av[ac] = NULL;
    struct run r = {0};
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    pid_t p = fork();
    if (p < 0) die("fork");
    if (!p) {
        int i = open(redir_in ? in : "/dev/null", O_RDONLY);
        int o = open(redir_out ? out : "/dev/null", O_WRONLY | O_CREAT | O_TRUNC, 0600);
        int e = open("/dev/null", O_WRONLY);
        if (getenv("BENCH_VERBOSE")) e = 2;
        if (i < 0 || o < 0 || dup2(i, 0) < 0 || dup2(o, 1) < 0 || dup2(e, 2) < 0 || chdir(work)) _exit(126);
        execvp(av[0], av);
        _exit(127);
    }
    child = p;
    alarm(limit_s);
    struct rusage u; int st;
    while (wait4(p, &st, 0, &u) < 0) if (errno != EINTR) die("wait4");
    alarm(0); child = 0;
    clock_gettime(CLOCK_MONOTONIC, &b);
    r.wall = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9;
    r.cpu = (double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
    r.rss = u.ru_maxrss;
#ifndef __APPLE__
    r.rss *= 1024;
#endif
    r.code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    for (int i = 0; i < ac; i++) free(av[i]);
    return r;
}

static int same(const char *x, const char *y) {
    FILE *f = fopen(x, "rb"), *g = fopen(y, "rb"); int eq = f && g;
    static char a[1 << 16], b[1 << 16];
    while (eq) {
        size_t n = fread(a, 1, sizeof a, f), m = fread(b, 1, sizeof b, g);
        if (n != m || memcmp(a, b, n)) eq = 0;
        if (!n) break;
    }
    if (f) { eq = eq && !ferror(f); fclose(f); }
    if (g) { eq = eq && !ferror(g); fclose(g); }
    return eq;
}
static long long size_of(const char *p) { struct stat s; return stat(p, &s) ? -1 : (long long)s.st_size; }

/* Next CSV field, quotes removed, in place. */
static char *field(char **s) {
    char *p = *s, *r;
    if (*p == '"') { r = ++p; while (*p && *p != '"') p++; if (*p) *p++ = 0; if (*p) p++; }
    else { r = p; p += strcspn(p, ",\r\n"); if (*p) *p++ = 0; }
    *s = p;
    return r;
}
static char *absolute(const char *p) { char *r = realpath(p, NULL); if (!r) die(p); return r; }

int main(int argc, char **argv) {
    if (argc < 6) { fputs("usage: bench CODECS MANIFEST DATADIR SCRATCHDIR OUT.csv [name-filter]\n", stderr); return 2; }
    FILE *cf = fopen(argv[1], "r"); if (!cf) die(argv[1]);
    FILE *mf = fopen(argv[2], "r"); if (!mf) die(argv[2]);
    FILE *out = fopen(argv[5], "w"); if (!out) die(argv[5]);
    const char *data = absolute(argv[3]), *filter = argc > 6 ? argv[6] : "";
    if (getenv("BENCH_BIN")) bin = absolute(getenv("BENCH_BIN"));
    if (getenv("BENCH_TIMEOUT")) limit_s = (unsigned)strtoul(getenv("BENCH_TIMEOUT"), NULL, 10);
    work = absolute(argv[4]);
    char z[LINE], back[LINE], in[LINE], cl[2 * LINE], ml[2 * LINE];
    snprintf(z, sizeof z, "%s/z.%ld.zpaq", work, (long)getpid());
    snprintf(back, sizeof back, "%s/back.%ld", work, (long)getpid());
    struct sigaction sa = {0}; sa.sa_handler = on_alarm; sigaction(SIGALRM, &sa, NULL);
    fputs("codec,threads,file,project,family,split,bytes,compressed,enc_wall,enc_cpu,enc_rss,enc_exit,dec_wall,dec_cpu,dec_rss,dec_exit,ok,load1\n", out);
    int failures = 0;
    while (fgets(cl, sizeof cl, cf)) {
        cl[strcspn(cl, "\r\n")] = 0;
        if (cl[0] == '#' || !cl[0]) continue;
        char *save = NULL, *name = strtok_r(cl, "|", &save), *thr = strtok_r(NULL, "|", &save);
        char *e = strtok_r(NULL, "|", &save), *d = strtok_r(NULL, "|", &save);
        if (!d) { fprintf(stderr, "bad codec line: %s\n", name); return 2; }
        if (*filter && strcmp(name, filter)) continue;
        snprintf(cenc, sizeof cenc, "%s", e); snprintf(cdec, sizeof cdec, "%s", d);
        rewind(mf);
        if (!fgets(ml, sizeof ml, mf)) die("manifest");
        while (fgets(ml, sizeof ml, mf)) {
            char *s = ml, *file = field(&s), *fam = field(&s), *split = field(&s), *bytes = field(&s);
            field(&s); /* sha256 */
            char *proj = field(&s); if (!*proj) proj = file;
            if (!strcmp(split, "holdout") && !getenv("BENCH_UNSEAL_HOLDOUT")) { fputs("bench: holdout is sealed\n", stderr); return 2; }
            snprintf(in, sizeof in, "%s/%s", data, file);
            long long n = size_of(in), c = -1;
            if (n < 0 || n != atoll(bytes)) { fprintf(stderr, "bench: %s size %lld, manifest %s\n", in, n, bytes); return 2; }
            orig = in; unlink(z); unlink(back);
            struct run r = execute(cenc, in, z), q = {0};
            int ok = 0; q.code = -1;
            if (!r.code && (c = size_of(z)) >= 0) { q = execute(cdec, z, back); ok = !q.code && same(in, back); }
            for (char *s = proj; *s; s++) if (*s == ',') *s = ';';       /* the rows are not quoted */
            double load[1] = {0}; if (getloadavg(load, 1) < 1) load[0] = -1;
            fprintf(out, "%s,%s,%s,%s,%s,%s,%lld,%lld,%.3f,%.3f,%lld,%d,%.3f,%.3f,%lld,%d,%d,%.1f\n", name, thr, file, proj, fam, split,
                    n, c, r.wall, r.cpu, r.rss, r.code, q.wall, q.cpu, q.rss, q.code, ok, load[0]);
            if (fflush(out)) die("write");
            if (!ok) { failures++; fprintf(stderr, "FAIL %s %s enc=%d dec=%d\n", name, file, r.code, q.code); }
        }
    }
    unlink(z); unlink(back);
    if (fclose(out)) die("write");
    return failures ? 1 : 0;
}
