#!/bin/bash
# Build pinned reference codecs from already unpacked sources: bash bench/refs.sh  -> $SCRATCH/refs/bin
# Sources: codeload.github.com/<repo>/tar.gz/refs/tags/<tag>, sha256 in references.csv. No network, no install.
SCRATCH=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}; S=$SCRATCH/refsrc; B=$SCRATCH/refs/bin; L=$SCRATCH/refs/log; mkdir -p "$B" "$L"
b() { local n=$1; shift; if [ -x "$B/$n" ]; then echo "have $n"; elif "$@" > "$L/$n.log" 2>&1; then echo "ok $n"; else echo "FAIL $n (see $L/$n.log)"; fi; }
sevenz() { make -C "$S/7zip/7zip-26.06/CPP/7zip/Bundles/Alone2" -f ../../cmpl_mac_arm64.mak -j3 && cp "$S/7zip/7zip-26.06/CPP/7zip/Bundles/Alone2/b/m_arm64/7zz" "$B/"; }
cm() { cmake -S "$2" -B "$SCRATCH/refs/build-$1" -DCMAKE_BUILD_TYPE=Release "${@:4}" && cmake --build "$SCRATCH/refs/build-$1" -j3 --target "$3" && find "$SCRATCH/refs/build-$1" -name "$3" -type f -perm +111 -exec cp {} "$B/" \; && [ -x "$B/$3" ]; }
kanzi() { make -C "$S/kanzi/kanzi-cpp-2.6.0/src" -j3 CXX=clang++ CC=clang kanzi_dynamic && find "$S/kanzi/kanzi-cpp-2.6.0" -name kanzi_dynamic -type f -exec cp {} "$B/kanzi" \; && [ -x "$B/kanzi" ]; }
zpaq() { (cd "$S/zpaq/zpaq-7.15" && c++ -O3 -Dunix -DNOJIT -o "$B/zpaq" zpaq.cpp libzpaq.cpp -pthread); }
# upstream masks a pointer with a 32-bit constant and crashes on 64-bit: widen the mask, model unchanged
lpaq8() { sed "s/((long)t+511)&0xfffffe00/((long)t+511)\&~511L/" "$S/lpaq8/x/lpaq8.cpp" > "$SCRATCH/refs/lpaq8_64.cpp" && c++ -O3 -w -o "$B/lpaq8" "$SCRATCH/refs/lpaq8_64.cpp"; }
# paq8px CMakeLists passes GCC-only flags; same sources and FP-safety flags, compiled directly
paq8px() { local d="$S/paq8px/paq8px-218" o="$SCRATCH/refs/build-paq8px-direct"; mkdir -p "$o"; # macOS size_t is not uint64_t: upstream min() is ambiguous without this overload
  echo "static inline unsigned long min(unsigned long a, unsigned long b) { return a < b ? a : b; }
static inline unsigned long min(unsigned long long a, unsigned long b) { return a < b ? (unsigned long)a : b; }" > "$o/shim.h"
  (cd "$o" && clang -O3 -w -include unistd.h -c "$d"/zlib/{adler32,crc32,deflate,gzlib,inffast,inflate,inftrees,trees,zutil}.c && ls "$d"/src/*.cpp "$d"/src/{file,filter,model,text,lstm}/*.cpp | while read -r c; do [ -s "$(basename "$c" .cpp).o" ] || echo "$c"; done | xargs -n 4 -P 3 clang++ -std=c++17 -O3 -w -DNDEBUG -include "$o/shim.h" -fno-rtti -fno-fast-math -ffp-contract=off -I"$d/zlib" -c && clang++ -o "$B/paq8px" ./*.o); }
zopfli() { make -C "$S/zopfli/zopfli-zopfli-1.0.3" zopfli && cp "$S/zopfli/zopfli-zopfli-1.0.3/zopfli" "$B/"; }
( b 7zz sevenz; b bzip3 cm bzip3 "$S/bzip3/bzip3-1.5.5" bzip3; b zopfli zopfli ) &
( b kanzi kanzi; b bsc cm bsc "$S/bsc/libbsc-3.4.1" bsc -DBSC_ENABLE_CUDA=OFF ) &
( b zpaq zpaq; b lpaq8 lpaq8; b paq8px paq8px ) &
wait; /bin/ls -l "$B"
