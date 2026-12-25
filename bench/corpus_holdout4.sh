#!/bin/bash
# Collect the fourth sealed holdout: bash bench/corpus_holdout4.sh   -> $SCRATCH/../SEALED_HOLDOUT4/data, manifests/holdout4.csv
# holdout3 was opened on 2026-12-25 and has guided R45 to R50. This list replaces it kind by kind with another source each; it was
# committed before anything was downloaded. No compressor is run on it before the auditor does. An item leaves the list only if its download
# fails or if bench/overlap.c finds it in the development data. Large sources are cut to 24 MiB.
# Replaced after the first overlap check, before any compression: sql.js, the xarray air temperature grid, NotoSansArabic and Chinook were
# in the development data already.
H=$(cd "$(dirname "$0")" && pwd); SCRATCH=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}
SPLIT=holdout4 OUT=$SCRATCH/../SEALED_HOLDOUT4/data DL=$SCRATCH/dl/holdout4; mkdir -p "$OUT"; . "$H/corpus_lib.sh"
CUT=25165824
G=https://raw.githubusercontent.com W=https://dumps.wikimedia.org N=https://ftp.ncbi.nlm.nih.gov/genomes/all J=https://cdn.jsdelivr.net/npm
( get faust.txt text-de 'Project Gutenberg 2229' 'public domain' raw https://www.gutenberg.org/cache/epub/2229/pg2229.txt
  get kalevala.txt text-fi 'Project Gutenberg 7000' 'public domain' raw https://www.gutenberg.org/cache/epub/7000/pg7000.txt
  get hewikibooks.xml wiki-xml 'Hebrew Wikibooks' 'CC BY-SA 4.0' bz2 $W/hewikibooks/latest/hewikibooks-latest-pages-articles.xml.bz2
  get slwikisource.xml wiki-xml 'Slovene Wikisource' 'CC BY-SA 4.0' bz2 $W/slwikisource/latest/slwikisource-latest-pages-articles.xml.bz2 ) &
( pypi sklearn-arm64.tar binary-elf scikit-learn 1.6.1 'cp313-cp313-manylinux.*aarch64' BSD-3-Clause
  pypi matplotlib-win.tar binary-pe matplotlib 3.10.1 'cp313-cp313-win_amd64' PSF
  get scala.tar binary-java 'maven org.scala-lang' Apache-2.0 zip https://repo1.maven.org/maven2/org/scala-lang/scala-library/2.13.16/scala-library-2.13.16.jar
  get duckdb.wasm binary-wasm 'duckdb-wasm 1.29.0' MIT raw $J/@duckdb/duckdb-wasm@1.29.0/dist/duckdb-mvp.wasm
  get d3.js source-bundle 'd3 7.9.0' ISC raw $J/d3@7.9.0/dist/d3.js ) &
( get titanic.db database 'davidjamesknight/SQLite_databases_for_learning_data_science' 'see repository' raw $G/davidjamesknight/SQLite_databases_for_learning_data_science/main/titanic.db
  get adult.csv table 'UCI adult' 'CC BY 4.0' raw https://archive.ics.uci.edu/ml/machine-learning-databases/adult/adult.data
  get owid-covid.csv table 'owid covid compact' 'CC BY 4.0' raw https://catalog.ourworldindata.org/garden/covid/latest/compact/compact.csv
  get kreise.geojson geo-json 'isellsoap/deutschlandGeoJSON' 'public domain' raw $G/isellsoap/deutschlandGeoJSON/main/4_kreise/1_sehr_hoch.geo.json ) &
( get elegans.fna genome 'NCBI GCF_000002985.6' 'public domain' gz $N/GCF/000/002/985/GCF_000002985.6_WBcel235/GCF_000002985.6_WBcel235_genomic.fna.gz
  get elegans.gff genome-table 'NCBI GCF_000002985.6' 'public domain' gz $N/GCF/000/002/985/GCF_000002985.6_WBcel235/GCF_000002985.6_WBcel235_genomic.gff.gz
  get usask.log logs 'Internet Traffic Archive, Saskatchewan 1995' 'freely redistributable' gz https://ita.ee.lbl.gov/traces/usask_access_log.gz
  get ersst.nc float-grid 'xarray-data ERSST v5' 'public domain' raw $G/pydata/xarray-data/master/ersstv5.nc
  get l3.safetensors model-weights 'sentence-transformers/paraphrase-MiniLM-L3-v2' Apache-2.0 raw https://huggingface.co/sentence-transformers/paraphrase-MiniLM-L3-v2/resolve/main/model.safetensors ) &
( get c14.fits image-16bit 'astropy tutorials, TAN C14' 'public domain' raw http://data.astropy.org/tutorials/FITS-cubes/reduced_TAN_C14.fits
  for i in 03 11 22; do get kodim$i.bmp image-rgb 'Kodak image set' 'released for unrestricted use' bmp https://r0k.us/graphics/kodak/kodak/kodim$i.png; done
  get phase.wav audio 'kozco.com test sounds' 'public test file' raw https://www.kozco.com/tech/LRMonoPhase4.wav
  get noto-ethiopic.ttf font 'notofonts' OFL-1.1 raw $G/notofonts/notofonts.github.io/main/fonts/NotoSerifEthiopic/hinted/ttf/NotoSerifEthiopic-Regular.ttf
  get adam.pdf compressed-pdf 'arXiv 1412.6980' 'arXiv licence, local use' raw https://arxiv.org/pdf/1412.6980v9
  get wasm-spec.html html 'WebAssembly core specification' 'W3C Software and Document licence' raw https://webassembly.github.io/spec/core/bikeshed/ ) &
( snap curl.tar source-tree curl/curl curl curl-8_13_0
  cutsnap postgres.tar source-tree postgres/postgres PostgreSQL REL_17_4 ) &
wait
manifest > "$H/../manifests/holdout4.csv"
