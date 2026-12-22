# Platform (base revision 2f43b94, recorded 2026-12-22)

| Item | Value |
|---|---|
| CPU | Apple M2 Pro, 6 performance + 4 efficiency cores, arm64, 16 MiB P-cluster L2, 16 KiB pages |
| RAM | 16 GiB (hw.memsize 17179869184) |
| OS | macOS 26.6.2 (25G83), Darwin 25.6.0 |
| Free disk at start | 414 GiB (this work is capped at 12 GiB of scratch) |
| Load at start | 7.16 7.64 8.19 — shared machine, never quiet |

| Tool | Version |
|---|---|
| cc | Apple clang 21.0.0 (clang-2100.1.1.101) |
| make / cmake | GNU Make 3.81 / cmake 4.4.5 |
| git | 2.50.1 (Apple Git-155) |
| gzip | Apple gzip 479 (system zlib, not GNU gzip) |
| bzip2 | 1.0.8 |
| xz / liblzma | 5.8.3 (Homebrew) |
| zstd / libzstd | 1.5.7 (Homebrew) |
| brotli | 1.1.0 (Homebrew) |
| lz4 | 1.10.0 (Homebrew) |
| libdeflate-gzip | 1.24 (Homebrew) |
| jq / curl / gh / bsdtar | 1.7.1-apple / system / 2.103.3 / 3.5.3 |

Absent at start: 7-Zip, bzip3, bsc, kanzi, zpaq, ppmd, lzbench, paq8px, cmix, lpaq (built from source into
scratch by task 3), GNU tar, cargo, x86_64 hardware.

Limits that follow: macOS cannot pin a process to a core or to the performance cluster, the machine is shared,
and temperature is not controlled. Every timing here is therefore CPU time, single-threaded, and **exploratory**.

Reproduce: `sysctl machdep.cpu.brand_string hw; sw_vers; uptime; cc --version; xz --version; zstd --version`
