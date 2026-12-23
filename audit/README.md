# Repeating the audit

Report: FINAL.md (rc1), PHASE1.md (earlier revisions). Below, `R` is a clean clone at the tag `rc1`, `X` an empty work directory, and `A` this directory.

    git clone REPO R && cd R && git checkout rc1 && make release
    make test test-math test-reference sanitize bench-smoke
    make B=build-gcc CC=gcc-14 test test-math test-reference
    make B=build-x86 CC='cc -arch x86_64' test test-math test-reference
    sh audit/exchange.sh build/aerc build-x86/aerc X/xchg FILE...

Harnesses (sources in rc1 too); case counts and seeds are in FINAL.md:

    CC=clang sh audit/build.sh X/h
    CC=clang sh audit/build.sh X/hsan -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
    X/h/diff CASES SEED LOWLEVEL HIGHLEVEL;  X/h/mix CASES SEED MUTATIONS;  X/hsan/api
    bash audit/cli_attack.sh R/build/aerc
    X/h/wrap 4160 | R/build/aerc pack > w.aer; R/build/aerc unpack -m 5000000000 < w.aer | shasum -a 256

Evaluation. `X/refs/bin` holds `aerc` (link to R/build/aerc) and `kanzi` (bench/refs.sh); xz, zstd and brotli come from PATH:

    S="holdout bench/results/raw/holdout/manifests/holdout.csv DATA solid-holdout bench/results/raw/holdout/manifests/solid-holdout.csv SOLIDDIR"
    export BENCH_UNSEAL_HOLDOUT=1
    sh A/final.sh size R X X/out $S      # exact sizes, encode CPU, RSS
    sh A/final.sh keep R X X/out $S      # archives for the timings
    sh A/final.sh time R X X/out $S      # waits for load < 6, then 7 rounds
    sh A/timing.sh X/out/time/*.csv      # medians against the limit
    X/bin/agg -b xz-lc4-d64m -c aerc-10 X/out/*/*.csv

SOLIDDIR/holdout.solid is the concatenation of the files in manifest order. `CODECS=file` replaces codecs_final.txt; the same stages work on val.
From the committed rows alone: `cc -O2 bench/agg.c -o agg && ./agg -b xz-lc4-d64m -c aerc-10 bench/results/raw/holdout/files/*.csv`, and
`sh audit/timing.sh bench/results/raw/holdout/time/*.csv`.
