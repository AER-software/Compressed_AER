# aer Compression
### Start in Diri

1. Open this extracted folder as a dedicated project on the Mac. Leave the aer AI session running separately.
2. Launch a new Claude Code session through Diri's own local launcher. Use the strongest reasoning model and effort available within your current plan.
3. Paste the single command in START.txt. The command points Claude to AER_COMPRESSION.md in this directory. The prompt already authorizes delegation within the project's existing access. If Diri asks for tool access, review the requested scope.
4. Follow STATUS.md and tasks.csv once the orchestrator creates them. If a goal has been cleared, start the same command in the same project and let the lead reconcile recorded progress.

### Build and use

```sh
make release && make test
./build/aerc pack -o file.aer file      # -L 0..9, never overwrites
./build/aerc test file.aer
./build/aerc list file.aer
./build/aerc unpack -o copy file.aer
tar cf - project | ./build/aerc pack > project.tar.aer
```

Experimental: the format may still change, so do not keep the only copy of anything in it.

### Contents

- AER_COMPRESSION.md contains the complete project brief and acceptance gates.
- START.txt contains the single paste-ready goal command.
- lab/ contains an experimental C17 transform probe, reference numbers and reproduction instructions. It needs a C17 compiler and libzstd development files. The planned standalone codec must build independently of this lab.

The probe ran 14,108,773 transform round trips during packaging. The generated synthetic log and pseudorandom fixtures also passed full pack, unpack and byte comparison with libzstd 1.5.7. The log selected 29,835 bytes and the pseudorandom stream selected 262,145 bytes including the selector. These two generated inputs are public development fixtures. The remaining rows in lab/results.csv are historical. Reproduce before reusing them. The finished independent codec remains the work commissioned by this brief.

[Claude Code goals](https://code.claude.com/docs/en/goal) · [Diri MCP](https://diri.sh/docs/mcp/) · [Diri tools](https://diri.sh/docs/mcp-tools/)
