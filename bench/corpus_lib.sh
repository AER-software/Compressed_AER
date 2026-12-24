# Corpus item builders (bash). Sourced by corpus_*.sh. Downloads are data: git objects are never checked out
# or executed. Each item writes $OUT/<name> and $OUT/.rows/<name>; finished items are skipped on re-run.
set -uo pipefail
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null GIT_TERMINAL_PROMPT=0 LC_ALL=C TZ=UTC
: "${SCRATCH:=/Users/bene/Compressed_AER/scratch/b}" "${OUT:?}" "${SPLIT:?}"
DL=${DL:-$SCRATCH/dl/$SPLIT}; mkdir -p "$OUT/.rows" "$DL"

# finish NAME FAMILY PROJECT REF LICENCE URL COMMAND  (reads $OUT/NAME.part)
finish() {
  local n=$1 p="$OUT/$1.part"; [ -s "$p" ] || { echo "FAIL $n: empty output" >&2; rm -f "$p"; return 1; }
  mv "$p" "$OUT/$n"
  printf '"%s","%s","%s",%s,"%s","%s","%s","%s","%s","%s"\n' "$n" "$2" "$SPLIT" "$(stat -f %z "$OUT/$n")" \
    "$(shasum -a 256 "$OUT/$n" | cut -d' ' -f1)" "$3" "$4" "$5" "$6" "$7" > "$OUT/.rows/$n"
  echo "ok $n $(stat -f %z "$OUT/$n")"
}
have() { [ -s "$OUT/.rows/$1" ]; }

# snap NAME FAMILY owner/repo LICENCE tag...   all tags in one deterministic uncompressed tar
snap() {
  local n=$1 fam=$2 repo=$3 lic=$4; shift 4; have "$n" && return 0
  local g="$DL/$n.git" t ref="" base=${repo##*/}; [ -d "$g" ] || git init -q --bare "$g"
  git -C "$g" fetch -q --depth 1 "https://github.com/$repo" "${@/#/+refs/tags/}" 2>/dev/null || true
  local ents=""
  for t in "$@"; do
    git -C "$g" rev-parse -q --verify "refs/tags/$t^{commit}" >/dev/null 2>&1 ||
      git -C "$g" fetch -q --depth 1 "https://github.com/$repo" "+refs/tags/$t:refs/tags/$t" || { echo "FAIL $n $t" >&2; return 1; }
    ents+="040000 tree $(git -C "$g" rev-parse "refs/tags/$t^{tree}")	$base-${t//\//_}"$'\n'
    ref="$ref$t=$(git -C "$g" rev-parse "refs/tags/$t^{commit}") "
  done
  local tree; tree=$(printf %s "$ents" | git -C "$g" mktree --missing) || return 1
  git -C "$g" -c tar.umask=0022 archive --format=tar --mtime='2000-01-01T00:00:00Z' "$tree" > "$OUT/$n.part" || return 1
  finish "$n" "$fam" "$repo" "${ref% }" "$lic" "https://github.com/$repo" "snap $n $fam $repo $lic $*"
}

# patches NAME owner/repo LICENCE tag COUNT MODE(log|format-patch)   last COUNT non-merge commits reachable from tag
patches() {
  local n=$1 repo=$2 lic=$3 tag=$4 cnt=$5 mode=$6; have "$n" && return 0
  local g="$DL/$n.git"; [ -d "$g" ] || git init -q --bare "$g"
  git -C "$g" fetch -q --depth $((cnt * 4)) "https://github.com/$repo" "+refs/tags/$tag:refs/tags/$tag" || return 1
  if [ "$mode" = log ]; then git -C "$g" log -p --no-merges --no-color --no-ext-diff -n "$cnt" "refs/tags/$tag"
  else git -C "$g" format-patch --stdout --no-signature --no-ext-diff -n --no-numbered -"$cnt" "refs/tags/$tag"; fi > "$OUT/$n.part" || return 1
  finish "$n" patches "$repo" "$tag=$(git -C "$g" rev-parse "refs/tags/$tag^{commit}")" "$lic" "https://github.com/$repo" "patches $*"
}

# ghalogs NAME owner/repo RUN_ID NJOBS   raw GitHub Actions job logs, job-id order (needs an authenticated gh; expire upstream after ~90 days)
ghalogs() {
  local n=$1 repo=$2 run=$3 nj=$4 j; have "$n" && return 0
  : > "$OUT/$n.part"
  for j in $(gh api "repos/$repo/actions/runs/$run/jobs?per_page=100" --jq '.jobs[]|select(.conclusion!="skipped")|.id' | sort -n | head -"$nj"); do
    gh api "repos/$repo/actions/jobs/$j/logs" --allow-escape-sequences >> "$OUT/$n.part" || echo "WARN $n job $j" >&2
  done
  finish "$n" ci-log "$repo" "run=$run jobs=$nj" "public CI log; no explicit licence; local research use only" "https://github.com/$repo/actions/runs/$run" "ghalogs $*"
}

# gharchive NAME HOUR SKIP_LINES MAX_BYTES
gharchive() {
  local n=$1 h=$2 skip=$3 max=$4; have "$n" && return 0
  local d="$DL/gharchive-$h"; mkdir -p "$d"
  [ -s "$d/x.gz" ] || curl -sSf -r 0-9999999 -o "$d/x.gz" "https://data.gharchive.org/$h.json.gz" || return 1
  gzip -dc "$d/x.gz" 2>/dev/null | awk -v s="$skip" -v m="$max" 'NR>s{b+=length($0)+1; if(b>m)exit; print}' > "$OUT/$n.part"
  finish "$n" jsonl-events "gharchive" "$h lines after $skip up to $max bytes" "CC-BY-4.0 (gharchive.org)" "https://data.gharchive.org/$h.json.gz" "gharchive $*"
}

# hfrows NAME dataset config split LICENCE OFFSET ROWS   rows as JSONL via the dataset viewer API
hfrows() {
  local n=$1 ds=$2 cfg=$3 sp=$4 lic=$5 off=$6 rows=$7 i sha; have "$n" && return 0
  : > "$OUT/$n.part"; sha=$(curl -sSf "https://huggingface.co/api/datasets/$ds" | jq -r .sha)
  for ((i=off; i<off+rows; i+=10)); do
    curl -sSf --retry 5 --retry-all-errors --retry-delay 3 "https://datasets-server.huggingface.co/rows?dataset=$ds&config=$cfg&split=$sp&offset=$i&length=10" | jq -c '.rows[].row' >> "$OUT/$n.part" || { echo "FAIL $n at $i" >&2; return 1; }
  done
  finish "$n" agent-transcripts "$ds" "rev=$sha rows=$off+$rows" "$lic" "https://huggingface.co/datasets/$ds" "hfrows $*"
}

# loghub NAME ARCHIVE MEMBER_GLOB MAX_BYTES(0=all)   from Zenodo record 8196385
loghub() {
  local n=$1 a=$2 m=$3 max=$4; have "$n" && return 0
  local d="$DL/loghub-$a"; mkdir -p "$d"
  [ -s "$d/a" ] || curl -sSf -o "$d/a" "https://zenodo.org/records/8196385/files/$a?download=1" || return 1
  if [ "$max" = 0 ]; then tar -xOf "$d/a" "$m"; else tar -xOf "$d/a" "$m" | awk -v m="$max" '{b+=length($0)+1; if(b>m)exit; print}'; fi > "$OUT/$n.part"
  finish "$n" logs "loghub/${a%%.*}" "zenodo 8196385 $a:$m max=$max" "CC-BY-4.0 (loghub; cite Zhu et al. 2023)" "https://zenodo.org/records/8196385" "loghub $*"
}

manifest() { echo 'file,family,split,bytes,sha256,project,ref,licence,url,command'; cat "$OUT"/.rows/*; }

# fetch NAME FAMILY PROJECT REF LICENCE MAX_BYTES(0=all) URL...   concatenated raw downloads, optionally cut at a line end
fetch() {
  local n=$1 fam=$2 proj=$3 ref=$4 lic=$5 max=$6 u; shift 6; have "$n" && return 0
  local d="$DL/$n"; mkdir -p "$d"; : > "$d/raw"
  for u in "$@"; do
    if [ "$max" = 0 ]; then curl -sSfL --retry 3 -m 120 "$u" >> "$d/raw" || { echo "FAIL $n $u" >&2; return 1; }
    else curl -sSL -m 120 -H 'Accept: application/json' "$u" 2>/dev/null | head -c "$max" >> "$d/raw"; fi
  done
  if [ "$max" = 0 ]; then cp "$d/raw" "$OUT/$n.part"; else awk 'NR>1{print p}{p=$0}' "$d/raw" > "$OUT/$n.part"; fi
  finish "$n" "$fam" "$proj" "$ref" "$lic" "$*" "fetch $n max=$max"
}

# For the sealed sets; CUT: most bytes of an item.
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
# snap knows no cut: take the first CUT bytes afterwards
cutsnap() { have "$1" && return 0; snap "$@" || return 1; head -c $CUT "$OUT/$1" > "$OUT/$1.part"
  finish "$1" "$2" "$3" "$5, first $CUT bytes" "$4" "https://github.com/$3" "cutsnap $*"; }
