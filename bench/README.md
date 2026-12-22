# Benchmark harness

```sh
bash bench/lab.sh <scratch>/lab                 # S0 lab reproduction
bash bench/corpus_train.sh; bash bench/corpus_val.sh; bash bench/corpus_extra.sh
bash bench/refs.sh                               # build pinned references from $SCRATCH/refsrc
bash bench/selftest.sh                           # the harness must catch bad codecs
bash bench/run.sh manifests/train.csv $SCRATCH/corpus/train $SCRATCH/raw/train   # 3 codecs at a time
$SCRATCH/bin/agg -b xz-9e -c brotli-11 bench/results/raw/train/*.csv             # tables + bootstrap
bash bench/predict.sh bench/results/raw          # survey predictions
```

`SCRATCH` defaults to `/Users/bene/Compressed_AER/scratch/b`. Rules: PROTOCOL.md. Contenders: ../references.csv, SURVEY.md.
To test aerc, put it in its own codecs file (absolute paths, one line per flag set) and pass that file as the fourth argument of run.sh:

```
aerc|1|/abs/build/aerc pack -o {o} {i}|/abs/build/aerc unpack -o {o} {i}
```

run.sh skips a codec whose CSV exists: use a new output directory per aerc revision.
