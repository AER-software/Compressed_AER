#!/bin/bash
# Collect the third sealed holdout: bash bench/corpus_holdout3.sh   -> $SCRATCH/../SEALED_HOLDOUT3/data, manifests/holdout3.csv
# holdout2 was opened on 2026-12-24 and has guided development since. This list replaces it kind by kind with another source each; it was
# committed before anything was downloaded. No compressor is run on it before the auditor does. An item leaves the list only if its download
# fails or if bench/overlap.c finds it in the development data. Large sources are cut to 24 MiB.
H=$(cd "$(dirname "$0")" && pwd); SCRATCH=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}
SPLIT=holdout3 OUT=$SCRATCH/../SEALED_HOLDOUT3/data DL=$SCRATCH/dl/holdout3; mkdir -p "$OUT"; . "$H/corpus_lib.sh"
CUT=25165824
G=https://raw.githubusercontent.com W=https://dumps.wikimedia.org N=https://ftp.ncbi.nlm.nih.gov/genomes/all
( get mousquetaires.txt text-fr 'Project Gutenberg 13951' 'public domain' raw https://www.gutenberg.org/cache/epub/13951/pg13951.txt
  get sanguo.txt text-zh 'Project Gutenberg 23950' 'public domain' raw https://www.gutenberg.org/cache/epub/23950/pg23950.txt
  get huwikibooks.xml wiki-xml 'Hungarian Wikibooks' 'CC BY-SA 4.0' bz2 $W/huwikibooks/latest/huwikibooks-latest-pages-articles.xml.bz2
  get hywikisource.xml wiki-xml 'Armenian Wikisource' 'CC BY-SA 4.0' bz2 $W/hywikisource/latest/hywikisource-latest-pages-articles.xml.bz2 ) &
( pypi pandas-arm64.tar binary-elf pandas 2.3.0 'cp313-cp313-manylinux.*aarch64' BSD-3-Clause
  pypi lxml-win.tar binary-pe lxml 5.4.0 'cp313-cp313-win_amd64' BSD-3-Clause
  get kotlin.tar binary-java 'maven org.jetbrains.kotlin' Apache-2.0 zip https://repo1.maven.org/maven2/org/jetbrains/kotlin/kotlin-stdlib/2.1.20/kotlin-stdlib-2.1.20.jar
  get esbuild.wasm binary-wasm 'esbuild-wasm 0.25.4' MIT raw https://cdn.jsdelivr.net/npm/esbuild-wasm@0.25.4/esbuild.wasm
  get three.js source-bundle 'three 0.176.0' MIT raw https://cdn.jsdelivr.net/npm/three@0.176.0/build/three.cjs ) &
( get sakila.db database 'bradleygrant/sakila-sqlite3' 'BSD' raw $G/bradleygrant/sakila-sqlite3/main/sakila_master.db
  get lahman.sqlite database 'WebucatorTraining/lahman-baseball-mysql' 'CC BY-SA 3.0' raw $G/WebucatorTraining/lahman-baseball-mysql/master/lahmansbaseballdb.sqlite
  get poker.csv table 'UCI poker hand' 'CC BY 4.0' raw https://archive.ics.uci.edu/ml/machine-learning-databases/poker/poker-hand-testing.data
  get owid-co2.csv table 'owid/co2-data' 'CC BY 4.0' raw $G/owid/co2-data/master/owid-co2-data.csv
  get italy.geojson geo-json 'openpolis/geojson-italy' 'CC BY 4.0' raw $G/openpolis/geojson-italy/master/geojson/limits_IT_municipalities.geojson ) &
( get arabidopsis.fna genome 'NCBI GCF_000001735.4' 'public domain' gz $N/GCF/000/001/735/GCF_000001735.4_TAIR10.1/GCF_000001735.4_TAIR10.1_genomic.fna.gz
  get arabidopsis.gff genome-table 'NCBI GCF_000001735.4' 'public domain' gz $N/GCF/000/001/735/GCF_000001735.4_TAIR10.1/GCF_000001735.4_TAIR10.1_genomic.gff.gz
  get clarknet.log logs 'Internet Traffic Archive, ClarkNet August 1995' 'freely redistributable' gz https://ita.ee.lbl.gov/traces/clarknet_access_log_Aug28.gz
  get rasm.nc float-grid 'xarray-data RASM' 'public domain' raw $G/pydata/xarray-data/master/rasm.nc
  get minilm.safetensors model-weights 'sentence-transformers/all-MiniLM-L6-v2' Apache-2.0 raw https://huggingface.co/sentence-transformers/all-MiniLM-L6-v2/resolve/main/model.safetensors ) &
( get m13.fits image-16bit 'astropy tutorials, M13' 'public domain' raw http://data.astropy.org/tutorials/FITS-images/M13_blue_0001.fits
  for i in 08 15 19; do get kodim$i.bmp image-rgb 'Kodak image set' 'released for unrestricted use' bmp https://r0k.us/graphics/kodak/kodak/kodim$i.png; done
  get organ.wav audio 'kozco.com test sounds' 'public test file' raw https://www.kozco.com/tech/organfinale.wav
  get noto-devanagari.ttf font 'notofonts' OFL-1.1 raw $G/notofonts/notofonts.github.io/main/fonts/NotoSansDevanagari/hinted/ttf/NotoSansDevanagari-Regular.ttf
  get resnet.pdf compressed-pdf 'arXiv 1512.03385' 'arXiv licence, local use' raw https://arxiv.org/pdf/1512.03385v1
  get ecma262.html html 'Ecma TC39' 'Ecma text copyright' raw https://tc39.es/ecma262/ ) &
( snap nginx.tar source-tree nginx/nginx BSD-2-Clause release-1.28.0
  cutsnap ffmpeg.tar source-tree FFmpeg/FFmpeg 'LGPL-2.1' n7.1 ) &
wait
manifest > "$H/../manifests/holdout3.csv"
