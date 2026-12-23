# Replacement wording for FORMAT.md section 6 (fixed state maps)

**6.7**, new paragraph after the table of models:

> Context numbers 0, 1, 2, 6 and 7 have *fixed* state maps: SM[j] keeps its initial values (6.9) if the j-th context of the model has one of
> these numbers.

**6.8, step 5**, replace the line `for j = 0..N-1 in order: SM[j][s[j]] = ...` by

        for j = 0..N-1 in order:
            if the map of j is not fixed (6.7): SM[j][s[j]] = P[j] + (((y ? 65535 : 0) - P[j]) >> 7)
            node of slot j = nx(s[j], y)

**6.10**, vector 1, payload:

    10 f2 a4 08 e6 96 11 90 61 4e a6 72 91 f3 1f 81 28 5d 26 0e 75 e6 cd 9e
    21 91 84 a5 ca 5d f8 5a 8f 46 7e

**6.10**, vectors 2-5:

| cfg | payload bytes | XXH64 of the payload |
|---|--:|---|
| 0x02 | 1965 | 6743b339298d435e |
| 0x12 | 1939 | aa28bdb17a454d06 |
| 0x22 | 1920 | be705b4d74111ecb |
| 0x32 | 1904 | dc9cd8257cbc3aee |

Nothing else in section 6 changes. The values come from `tests/entropy/spec.c` built with `-DSPEC_VECTORS`, whose decoder follows this text.
Also to follow: `reference/aer_ref.c` (the update of `m->sm`) and the CM frames among the conformance vectors.
