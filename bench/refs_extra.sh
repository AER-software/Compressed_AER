#!/bin/bash
# PROPOSED, NOT RUN (the build was not permitted in the session that wrote it): nice -n 20 taskpolicy -b bash bench/refs_extra.sh
# OpenZL needs deps/zstd (f8745da6) and deps/lz4 (ebb370ca) unpacked from codeload.github.com into its tree. Its CLI also clones the
# pinned xgboost ccb51176 (v3.1.0) from GitHub during the build. No install step, one compile job.
X=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}; B=$X/refs/bin; L=$X/refs/log
O=$X/refsrc/openzl/openzl-0.3.0
if [ ! -x "$B/zli" ]; then
  cmake -S "$O" -B "$X/refs/build-openzl" -DCMAKE_BUILD_TYPE=Release -DOPENZL_BUILD_CLI=ON -DOPENZL_BUILD_TESTS=OFF > "$L/openzl.log" 2>&1 &&
  cmake --build "$X/refs/build-openzl" --target zli -j1 >> "$L/openzl.log" 2>&1 && cp "$(find "$X/refs/build-openzl" -name zli -type f -perm +111 | head -1)" "$B/zli"
fi
[ -x "$B/zli" ] && echo "ok openzl" || echo "FAIL openzl ($L/openzl.log)"
Z=$X/refsrc/lzbench/lzbench-2.4
[ -x "$B/lzbench" ] || { make -C "$Z" -j1 > "$L/lzbench.log" 2>&1 && cp "$Z/lzbench" "$B/"; }
[ -x "$B/lzbench" ] && echo "ok lzbench" || echo "FAIL lzbench ($L/lzbench.log)"
