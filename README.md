# aer Compression
### Start in Diri

1. Open this extracted folder as a dedicated project on the Mac. Leave the aer AI session running separately.
2. Launch a new Claude Code session through Diri's own local launcher. Use the strongest reasoning model and effort available within your current plan.
3. Paste the single command in START.txt. The command points Claude to AER_COMPRESSION.md in this directory. The prompt already authorizes delegation within the project's existing access. If Diri asks for tool access, review the requested scope.
4. Follow STATUS.md and tasks.csv once the orchestrator creates them. If a goal has been cleared, start the same command in the same project and let the lead reconcile recorded progress.

### Build and use

Needs a C17 compiler and make, nothing else.

```sh
make release && make test
./build/aerc pack -o file.aer file      # never overwrites; decodes the result before publishing it
./build/aerc test file.aer
./build/aerc list file.aer
./build/aerc unpack -o copy file.aer
tar cf - project | ./build/aerc pack > project.tar.aer
```

| Level | Use | Decode |
|---|---|---|
| 12 | uses all cores (`-T` limits them, the bytes stay the same); sizes near `xz -9e`: 2.8% smaller on Silesia, enwik8 and Canterbury, 1.0% on a sealed mixed set (larger on 15 of its 28 files); encodes between 5% faster and 10% slower than `gzip -6`, with 4 to 5 times its CPU time on one thread and more on ten; up to 1.6 GiB of RAM to encode (0.7 GiB with `-T 1`), 0.2 GiB to decode | about 370 to 500 MB/s on ten cores, 90 to 146 per CPU second; `gzip -6` is 1.6 to 1.8 times faster |
| 10 (default) | smallest files that still decode within 10 s of CPU per 100 MiB on developer data (logs, sources, patches, JSON; not general text or binaries); 256 MiB of RAM to decode, up to 2.5 GiB to encode (1.1 GiB with `-T 1`) | about 10 MiB/s |
| 11 | smaller still, about twice the decode time | about 5 MiB/s |
| 9 | near `zstd -19` in size | hundreds of MiB/s |
| 1 | live streams | 685 MiB/s |

On general files (Silesia, enwik8, Canterbury) level 10 of rc1 needed 2.6 times the limit; rc2 needs 24 s of the 36 s allowed on a calm machine; candidate 3 needed up to 58 s when other programs crowded it. Encoding takes up to 1.1 GiB on one thread and 2.5 GiB on ten. The decode limit of level 10 holds for a set of files together, on an M2 Pro at moderate load; single files may need more, and a busy machine takes longer.
`unpack` and `test` refuse more than 4 GiB of output unless told otherwise, for example `-m 100000000000`; `pack` does not warn about it.

Level 10 is for storage. If a file is restored often or over a fast link, xz, zstd or level 9 give it back sooner (bench/OPERATIONS.md).

From C: `include/aer.h`, link `build/libaer.a`; `examples/api.c` shows one-shot encoding and streaming decoding with limits. Set `aer_limits` for untrusted input.

More checks: `make test-reference` (independent decoder in reference/, written from FORMAT.md alone), `make test-math`, `make sanitize`.

Do not store data with the tags `rc2-candidate3` and `rc2-candidate4`: level 10 can lose data there; candidate 5 can crash while packing (STATUS.md). Use `rc2-candidate6` or later.

Experimental: the format may still change, so do not keep the only copy of anything in it.

### Where things are

| | |
|---|---|
| Result and decision | rc1: DECISION.md, bench/plots/; rc2: bench/results/rc2.md, audit/RC2-candidate6.md, research/rc2/ |
| Statistics, regret, scaling | research/accounting/README.md |
| Format, proofs, design decisions | FORMAT.md, proofs/, DECISIONS.md |
| Rules and data | bench/PROTOCOL.md, manifests/, references.csv |
| Experiments, kept and rejected | experiments.csv, research/ |
| Independent audit | audit/ |
| Licences | LICENSE (Apache-2.0), LICENCES.md |

### Contents

- AER_COMPRESSION.md contains the complete project brief and acceptance gates.
- START.txt contains the single paste-ready goal command.
- lab/ contains an experimental C17 transform probe, reference numbers and reproduction instructions. It needs a C17 compiler and libzstd development files. The planned standalone codec must build independently of this lab.

The probe ran 14,108,773 transform round trips during packaging. The generated synthetic log and pseudorandom fixtures also passed full pack, unpack and byte comparison with libzstd 1.5.7. The log selected 29,835 bytes and the pseudorandom stream selected 262,145 bytes including the selector. These two generated inputs are public development fixtures. The remaining rows in lab/results.csv are historical. Reproduce before reusing them. The finished independent codec remains the work commissioned by this brief.

[Claude Code goals](https://code.claude.com/docs/en/goal) · [Diri MCP](https://diri.sh/docs/mcp/) · [Diri tools](https://diri.sh/docs/mcp-tools/)
