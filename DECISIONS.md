# Decisions

| # | Date | Decision | Reason |
|---:|---|---|---|
| 1 | 2026-12-22 | Repository root is `compressed-aer/`, worktrees in `../wt`, scratch in `../scratch`. | `$HOME` is itself a Git repository with another remote; a dedicated repository avoids touching it. |
| 2 | 2026-12-22 | Push to `CindeaBenedict/Compressed_AER` is allowed. | The user's instruction overrides section 0.2 item 7. No other remote. Commits carry only the user's identity. |
| 3 | 2026-12-22 | All specialists are Claude sessions. | No Codex, Gemini or other CLI is installed. Audit independence is by session, not by model family. |
| 4 | 2026-12-22 | v1 compresses one byte stream; snapshots use `tar`. No built-in directory format. | Section 5 wants byte compression distinct from directory metadata, and competitors then see the same bytes. |
| 5 | 2026-12-22 | Vendored unmodified xxHash (BSD-2) for checksums. | Section 5 asks for maintained integrity primitives. No other library in the release build. |
| 6 | 2026-12-22 | Archive direction: long-match removal, then a context mixer whose cost is set from the residual size. | Budget of 10 s / 100 MiB is about 330 cycles per byte at 3.5 GHz. Dedupe frees decode time for a stronger model on the rest. Hypothesis H1, untested. |
| 7 | 2026-12-22 | No seek table; RESET blocks are skippable restart points. | Block lengths already allow skipping, so a table would only cost bytes. |
| 8 | 2026-12-22 | History starts W bytes before the current block, not before each position (C-0.2). | One bound check per match and one `lo` for encoder and decoder; the per-position rule contradicted `src/internal.h`. |
| 9 | 2026-12-22 | Workers A and F moved from Fable 5.2 to Opus 5.6. | Fable 5.2 asked for paid usage credits; section 0.2 forbids enabling paid overages. |
