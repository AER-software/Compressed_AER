#!/bin/bash
# Collect the second sealed holdout: bash bench/corpus_holdout2.sh   -> $SCRATCH/../SEALED_HOLDOUT2/data, manifests/holdout2.csv
# Chosen by kind of data before anything was downloaded; no compressor is run on it before the auditor does. An item leaves the list only
# if its download fails or if bench/overlap.c finds it in the development data. Large sources are cut to 24 MiB.
H=$(cd "$(dirname "$0")" && pwd); SCRATCH=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}
SPLIT=holdout2 OUT=$SCRATCH/../SEALED_HOLDOUT2/data DL=$SCRATCH/dl/holdout2; mkdir -p "$OUT"; . "$H/corpus_lib.sh"
CUT=25165824

# get NAME FAMILY PROJECT LICENCE HOW URL    HOW: raw, gz, bz2, or zip (contents joined as one tar in archive order, extracted into a new directory)
get() {
  local n=$1 how=$5 u=$6 d="$DL/$1"; have "$n" && return 0
  mkdir -p "$d"; [ -s "$d/raw" ] || curl -sSfL --retry 3 -m 900 $([ $how = bz2 ] && echo -r 0-19999999) -o "$d/raw" "$u" || { echo "FAIL $n" >&2; rm -f "$d/raw"; return 1; }
  case $how in      # of a bz2 dump only the first 20 MB are fetched, more than the cut needs
    raw) head -c $CUT "$d/raw" ;;
    gz) gzip -dc "$d/raw" 2>/dev/null | head -c $CUT ;;
    bz2) bzip2 -dc "$d/raw" 2>/dev/null | head -c $CUT ;;
    zip) bsdtar --format ustar --uid 0 --gid 0 --uname root --gname root -cf - "@$d/raw" 2>/dev/null | head -c $CUT ;;
    bmp) sips -s format bmp "$d/raw" --out "$d/x.bmp" > /dev/null && cat "$d/x.bmp" ;;
  esac > "$OUT/$n.part"
  finish "$n" "$2" "$3" "sha256 of the download $(shasum -a 256 "$d/raw" | cut -d' ' -f1)" "$4" "$u" "get $n $how cut=$CUT"
}
pypi() { # NAME FAMILY PROJECT VERSION FILE_PATTERN LICENCE
  local u; u=$(curl -sSf "https://pypi.org/pypi/$3/$4/json" | jq -r --arg p "$5" '[.urls[]|select(.filename|test($p))|.url][0]')
  get "$1" "$2" "pypi/$3 $4" "$6" zip "$u"
}
# snap knows no cut: take the first 24 MiB afterwards
cutsnap() { have "$1" && return 0; snap "$@" || return 1; head -c $CUT "$OUT/$1" > "$OUT/$1.part"
  finish "$1" "$2" "$3" "$5, first $CUT bytes" "$4" "https://github.com/$3" "cutsnap $*"; }
G=https://raw.githubusercontent.com W=https://dumps.wikimedia.org N=https://ftp.ncbi.nlm.nih.gov/genomes/all
( get quijote.txt text-es 'Project Gutenberg 2000' 'public domain' raw https://www.gutenberg.org/cache/epub/2000/pg2000.txt
  get hongloumeng.txt text-zh 'Project Gutenberg 24264' 'public domain' raw https://www.gutenberg.org/cache/epub/24264/pg24264.txt
  get elwikibooks.xml wiki-xml 'Greek Wikibooks' 'CC BY-SA 4.0' bz2 $W/elwikibooks/latest/elwikibooks-latest-pages-articles.xml.bz2
  get tawikisource.xml wiki-xml 'Tamil Wikisource' 'CC BY-SA 4.0' bz2 $W/tawikisource/latest/tawikisource-latest-pages-articles.xml.bz2 ) &
( pypi numpy-arm64.tar binary-elf numpy 2.3.0 'cp313-cp313-manylinux.*aarch64' BSD-3-Clause
  pypi pywin32.tar binary-pe pywin32 311 'cp313-cp313-win_amd64' PSF-2.0
  get guava.tar binary-java 'maven com.google.guava' Apache-2.0 zip https://repo1.maven.org/maven2/com/google/guava/guava/33.4.8-jre/guava-33.4.8-jre.jar
  get sql.wasm binary-wasm 'sql.js 1.13.0' MIT raw https://cdn.jsdelivr.net/npm/sql.js@1.13.0/dist/sql-wasm.wasm
  get typescript.js source-bundle 'typescript 5.8.3' Apache-2.0 raw https://cdn.jsdelivr.net/npm/typescript@5.8.3/lib/typescript.js ) &
( get chinook.sqlite database 'lerocha/chinook-database' MIT raw $G/lerocha/chinook-database/master/ChinookDatabase/DataSources/Chinook_Sqlite.sqlite
  get northwind.db database 'jpwhite3/northwind-SQLite3' MIT raw $G/jpwhite3/northwind-SQLite3/main/dist/northwind.db
  get covtype.csv table 'UCI covertype' 'CC BY 4.0' gz https://archive.ics.uci.edu/ml/machine-learning-databases/covtype/covtype.data.gz
  get owid-energy.csv table 'owid/energy-data' 'CC BY 4.0' raw $G/owid/energy-data/master/owid-energy-data.csv
  get countries.geojson geo-json 'nvkelso/natural-earth-vector' 'public domain' raw $G/nvkelso/natural-earth-vector/master/geojson/ne_10m_admin_0_countries.geojson ) &
( get yeast.fna genome 'NCBI GCF_000146045.2' 'public domain' gz $N/GCF/000/146/045/GCF_000146045.2_R64/GCF_000146045.2_R64_genomic.fna.gz
  get yeast.gff genome-table 'NCBI GCF_000146045.2' 'public domain' gz $N/GCF/000/146/045/GCF_000146045.2_R64/GCF_000146045.2_R64_genomic.gff.gz
  get nasa-http.log logs 'Internet Traffic Archive, NASA July 1995' 'freely redistributable' gz https://ita.ee.lbl.gov/traces/NASA_access_log_Jul95.gz
  # registered first: sresa1b_ncar_ccsm3-example.nc of Unidata, answered 404; replaced by another gridded climate file before any compression
  get climate.nc float-grid 'xarray-data air_temperature (NCEP reanalysis)' 'public domain' raw $G/pydata/xarray-data/master/air_temperature.nc
  get bert-tiny.bin model-weights 'prajjwal1/bert-tiny' MIT raw https://huggingface.co/prajjwal1/bert-tiny/resolve/main/pytorch_model.bin ) &
( get horsehead.fits image-16bit 'astropy tutorials, HorseHead' 'public domain' raw http://data.astropy.org/tutorials/FITS-images/HorseHead.fits
  for i in 05 13 23; do get kodim$i.bmp image-rgb 'Kodak image set' 'released for unrestricted use' bmp https://r0k.us/graphics/kodak/kodak/kodim$i.png; done
  get piano.wav audio 'kozco.com test sounds' 'public test file' raw https://www.kozco.com/tech/piano2.wav
  get noto-arabic.ttf font 'notofonts' OFL-1.1 raw $G/notofonts/notofonts.github.io/main/fonts/NotoSansArabic/hinted/ttf/NotoSansArabic-Regular.ttf
  get attention.pdf compressed-pdf 'arXiv 1706.03762' 'arXiv licence, local use' raw https://arxiv.org/pdf/1706.03762v7
  get html-spec.html html 'WHATWG HTML standard' 'CC BY 4.0' raw https://html.spec.whatwg.org/ ) &
( snap redis.tar source-tree redis/redis 'RSALv2 OR SSPLv1 OR AGPL-3.0' 8.0.0
  cutsnap openblas.tar source-tree OpenMathLib/OpenBLAS BSD-3-Clause v0.3.29 ) &
wait
manifest > "$H/../manifests/holdout2.csv"
