# Working notes (ticket A)

Resume point. Update after every stage.

| Stage | State | Output |
|---|---|---|
| 1 format review | done against C-0.2 (main eb5426e) | findings F1..F11 below, sent to the lead |
| 2 proofs 01..04 | done | 01-counting, 02-reversibility, 03-parsing, 04-partition |
| 3 tests/math/*.c | done | primitives.c, parsing.c, selection.c; `make test-math` exits 0 |
| 4 05-cm.md | done | coder.c |
| 5 update to C-0.9 | done against 114c708 | 02 section 2.4, 05. Open with the lead: p = 0 wording, realign to position 0, aer_encoder_memory |

C-0.3 (main) resolves F1-F10; F11 is left as a performance note.

## Stage 1 findings against FORMAT.md 0.2

"run" means the behaviour was observed by running main's src/aer.c with a stub LZ codec.

| # | Kind | Finding |
|---|---|---|
| F1 | wrong bound | Section 2 allows a compressed block with comp_len = raw_len-1. Its cost is raw_len + v(raw_len) + v(comp_len), up to raw_len+8, over the claimed raw_len+5. The bound needs comp_len + v(comp_len) <= raw_len. aer.c already does this; only the text is wrong. |
| F2 | wrong bound | n+21+5*(ceil(n/b)+1) counts blocks correctly only if every block but the last holds exactly b bytes. For K blocks the bound is n+21+5K. |
| F3 | spec/code differ (run) | Size 2^64-1 is a valid varint, but aer.c returns CORRUPT (it is the UNKNOWN sentinel). |
| F4 | spec/code differ (run) | Section 5 makes tag and raw_len violations win over TRUNCATED and over comp_len errors. aer.c checks missing RESET, raw_len > W, SIZE, OUTPUT_LIMIT and type 3 only after comp_len. |
| F5 | ambiguous | "Already determined by the bytes present" does not say if a partial varint counts. |
| F6 | ambiguous | Two violations in one tag byte with different errors (type 5 plus reserved bit). |
| F7 | unspecified | Error for hcheck mismatch, wlog out of range, symbol-stream mode >= 3. |
| F8 | unspecified | Whether a code table may give a length to an LL/ML/OF symbol above 123 that is never used. |
| F9 | missing limit | nseq and nlit are unbounded varints; mode 1 streams cost 2 bytes for any count. |
| F10 | unspecified | The zero nibble that pads an odd count is not a MUST; duplicates in R0..R2 are not mentioned. |
| F11 | cost, no format change | Four full 4096-entry tables per LZ block cost 16384 writes for a payload of about 22 bytes. |
