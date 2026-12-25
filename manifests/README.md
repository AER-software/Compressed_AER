# Corpus manifests

| File | Split | Items | Bytes | Built by |
|---|---|--:|--:|---|
| train.csv | train | 17 | 79,667,908 | `bash bench/corpus_train.sh` |
| dev-smoke.csv | subset of train | 6 | 12,569,069 | same (hard links) |
| val.csv | val | 16 | 107,323,298 | `bash bench/corpus_val.sh` |
| holdout.csv | holdout | 17 | 144,958,380 | sealed; script and provenance live only in the sealed directory |
| small-train.csv / small-val.csv | same split | 95 / 87 | 17,208,320 / 14,499,840 | `bash bench/corpus_extra.sh` |
| solid-train.csv / solid-val.csv | same split | 1 / 1 | 79,667,908 / 107,323,298 | same (concatenation) |
| general.csv | descriptive only; development data for RC2 | see file | see file | same |
| holdout2.csv | RC2 holdout until 2026-12-24, development data since | 29 | 336,964,288 | `bash bench/corpus_holdout2.sh` |
| holdout3.csv | development data since 2026-12-25 | 29 | 373,459,544 | opened by the auditor of candidate 5; `bash bench/corpus_holdout3.sh` |
| holdout4.csv | used once, 2026-12-25 | 28 | 397,712,702 | opened by the auditor of candidate 6; `bash bench/corpus_holdout4.sh` |

Data root: `/Users/bene/Compressed_AER/scratch/b/corpus/<split>`; holdout: `/Users/bene/Compressed_AER/scratch/SEALED_HOLDOUT/data` (read-only).
Columns: file, family, split, bytes, sha256, project, ref (tag=commit, dataset revision, or job id), licence, url, command (function call in
`bench/corpus_lib.sh`).

**Snapshots** are one uncompressed ustar stream made from git objects, never from a checkout:
`git mktree` joins the release trees as `<project>-<tag>/`, then
`git -c tar.umask=0022 archive --format=tar --mtime=2000-01-01T00:00:00Z <tree>` gives root:root, fixed mtime and git tree order.
Upstream `export-ignore` / `export-subst` attributes apply. `lua`, `gin`, `zlib`, `leveldb` are single versions built the same way.

**Split rule.** Whole projects, datasets and log systems. `bench/overlap.c` fingerprints 64-byte windows (1/16 sampled) and reports the share
of each file already present in the other splits: `overlap TRAIN... -- VAL...` and `overlap TRAIN... VAL... -- HOLDOUT...`.

- val vs train: all ≤ 0.92% (licences, tar headers) except hono.tar 5.05%, which comes entirely from two `.pxm` images that share embedded
  colour-profile data with an image in click.tar.
- holdout vs train+val: all ≤ 3.8% (licence texts in small tarballs) except one 0.6 MB ci-log at 11.8% (autoconf/gnulib configure lines shared
  with an unrelated Debian build log). A first version of the ci-log items had 17.9% from a shared package and was replaced before sealing.
  One further candidate item was dropped before sealing to meet the size target. Both decisions used sizes and overlap only.

**Known weaknesses**

- Sizes: val is 107 MB (target 60–100), dev-smoke 12.6 MB (target about 10).
- GitHub job logs expire upstream after about 90 days and the Wikimedia stream after about a month, so `ci-*.log`, `gtk-ci.log` and
  `wikimedia.jsonl` can be verified by hash but not re-downloaded for ever. The holdout JSONL source is a live index.
- CI logs have no explicit licence; they are used locally and not redistributed. Patches and event archives contain public author names
  and addresses as published upstream. No corpus content is committed to this repository.
- Transcripts in different splits come from different datasets, but agents work on public repositories, so topics can coincide.
- The mirror used for Canterbury is www.data-compression.info; the original host answered 503 on every attempt.

## holdout2 (RC2)

29 files of 20 kinds: text in Spanish and Chinese, wiki dumps in Greek and Tamil, ELF, PE, Java and WebAssembly binaries, databases, tables, geodata, genome, images, audio,
floating-point grids, model weights, sources, HTML, logs, a font and a PDF. The list was committed before the download (a784094); no compressor has read the files. Overlap with train, val and
general: at most 1.8% (holdout2-overlap.csv). Changes after the list was registered, all before any compression: `climate.nc` had a dead address and was replaced by another
gridded climate file; the cut of 24 MiB announced for all files was first missing for `openblas.tar`; of the wiki dumps only the first 20 MB are fetched.
Dumps with "latest" in the address, the HTML standard and files on a main branch change upstream: they can be checked by hash but not always downloaded again.

## holdout3 (RC2, from candidate 4 on)

holdout2 was opened by the auditor of candidate 3 and has guided R36 to R39 since, so it proves nothing any more. 29 files replace it kind by kind, each from another source, or from another file of
the same collection (Kodak, Gutenberg, NCBI, Wikimedia, Our World in Data, xarray-data, astropy, kozco.com, notofonts, arXiv, PyPI). The list was committed before the download (6bc0a04); no
download failed and nothing was replaced; no compressor has read the files. Overlap with train, val, general and holdout2: at most 3.5% (holdout3-overlap.csv; licence texts and build boilerplate).

## holdout4 (RC2, candidate 6)

holdout3 was opened by the auditor of candidate 5 and has guided R45 to R50 since, so it proves nothing any more. 28 files replace it kind by kind. The list was committed before the download (f00dbdf). `bench/overlap.c` then
found four of them whole in the development data (sql.js, the xarray air temperature grid, NotoSansArabic, Chinook). They left, as the list's rule says, and four other sources of the same kinds took their place, committed
before their own download. No compressor has read the files. Overlap with train, val, general, holdout2 and holdout3: at most 8.7% (faust.txt, 218 KB: the Project Gutenberg licence), 3.8% for the
next one, all others below 3% (holdout4-overlap.csv).
