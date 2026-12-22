# .aer format, draft 0.4 (contract C-0.4)

Experimental. Any change bumps the draft number here.

All multi-byte integers are little-endian. `varint` is unsigned LEB128, at most 10 bytes, value < 2^64,
and must be minimal (a final byte of 0x00 is invalid unless the varint is the single byte 0x00).
A decoder must reject every violation of a MUST; it must never read outside its input or write
outside its declared output.

## 1. Frame

    magic        4 bytes  41 45 52 01        ('A' 'E' 'R', major version 1)
    flags        1 byte   bit0 SIZE, bit1 CHECKSUM, bits 2..7 MUST be 0
    wlog         1 byte   10..30, history window W = 2^wlog bytes
    size         varint   content size < 2^63, present iff SIZE
    hcheck       1 byte   low byte of XXH64(all preceding frame bytes, seed 0)
    block+                one or more blocks, the final one has LAST set
    checksum     4 bytes  low 32 bits of XXH64(content, seed 0), present iff CHECKSUM

The frame ends after the checksum (or the last block). One-shot decoding reports consumed bytes;
the CLI rejects trailing bytes. If SIZE is present the sum of raw_len MUST equal it.
Input ending before the frame end is TRUNCATED, which is distinct from CORRUPT.
There are no external dictionaries in v1. A future one needs a new flag bit, which v1 decoders reject.

## 2. Block

    tag          1 byte   bits 0..2 type, bit 3 RESET, bits 4..6 MUST be 0, bit 7 LAST
    raw_len      varint   decoded bytes, <= Bmax = min(W, 2^24)
    comp_len     varint   payload bytes, present only for types 2 and 3,
                          MUST satisfy 1 <= comp_len < raw_len
    payload

| type | name | payload |
|---:|---|---|
| 0 | RAW | raw_len bytes, copied |
| 1 | RUN | 1 byte, repeated raw_len times |
| 2 | LZ  | section 4 |
| 3 | CM  | section 6 |
| 4..7 | - | MUST be rejected |

raw_len = 0 is valid only for a RAW block with LAST set. Empty content is exactly that one block.

RESET discards all history and all persistent model state before the block. The first block MUST have
RESET. The available history begins at `lo`, the later of the last RESET and the point W bytes before the
start of the current block; everything decoded since `lo`, including earlier output of this block, may be
referenced. (Distances inside a block can thus exceed W by up to the block length.)
RAW and RUN blocks extend history. A run of blocks starting at a RESET is independently decodable, and
payloads can be skipped using their lengths, so no separate seek table exists.

Expansion bound: a frame of K blocks holding n content bytes takes at most n + 21 + 5K bytes, because an
encoder uses RAW unless comp_len plus its own varint is smaller than raw_len. (17 header + 4 checksum; per
block 1 tag + at most 4 length bytes, since raw_len <= 2^24.) A one-shot encoder with blocks of b bytes has
K = max(1, ceil(n/b)); a stream encoder may add one empty LAST block.

## 3. Bits and prefix codes

Bit strings are packed LSB first: the first bit written is bit 0 of byte 0. An unsigned k-bit field is
written low bit first. Padding bits up to the next byte MUST be 0.

**Bucket code.** A value v >= 0 maps to (symbol, extra bits). For v < 16: symbol v, no extra bits.
Otherwise let n = floor(log2 v): symbol = 16 + 4(n-4) + ((v >> (n-2)) & 3), and n-2 extra bits hold
v mod 2^(n-2). The largest v is < 2^31, so symbols are 0..123.

**Symbol stream.** `count` symbols are coded as

    mode    1 byte
    mode 0  count bytes, one symbol each
    mode 1  1 byte: every symbol has this value
    mode 2  code-length table, then varint nbytes, then nbytes of prefix-coded bits

A stream with count = 0 occupies no bytes, not even a mode byte.

**Code-length table.** 1 byte maxsym, then nibbles, low nibble of each byte first, giving lengths for
symbols 0..maxsym: 0..12 is a length (0 = absent); 13 r repeats the previous length r+3 times (invalid
as the first nibble); 14 r is r+3 zeros; 15 r s is 16r+s+19 zeros. "Previous length" means the length
most recently assigned, including zero. Runs MUST end at or before maxsym. An odd nibble count is
padded by one zero nibble. The length of maxsym MUST be nonzero. The lengths MUST form a complete
code: sum 2^-len = 1, which implies at least two symbols. The padding
nibble MUST be zero, and maxsym MUST NOT exceed the alphabet of the stream (255 for LIT, 123 otherwise).

Codes are canonical: assigned in order of (length, symbol) as in RFC 1951, and each code is written
starting with its most significant bit. nbytes MUST be exactly ceil(total bits / 8).

## 4. LZ payload (type 2)

    nseq     varint
    nlit     varint
    LIT      symbol stream, nlit literals (alphabet 0..255)
    LL       symbol stream, nseq symbols: bucket(literal run length)
    ML       symbol stream, nseq symbols: bucket(match length - 3)
    OF       symbol stream, nseq symbols: bucket(offset value)
    extra    all remaining payload bytes: a bit string holding, per sequence in order,
             the extra bits of LL, then ML, then OF

nlit MUST be <= raw_len and nseq MUST be <= (raw_len - nlit) / 3. LL, ML and OF symbols MUST be <= 123. The extra bit string MUST end exactly at the payload end,
with less than 8 zero padding bits.

Decoding each sequence: copy the literal run, resolve the distance, copy match-length bytes one at a time
in increasing order from `distance` bytes back (so overlap repeats). After the last sequence the
remaining literals are copied. The output MUST be exactly raw_len bytes and use exactly nlit literals.

**Distances.** Three recent distances R0,R1,R2 start as 1,4,8 in every block. Offset value 0, 1, 2 selects
R0, R1, R2, and moves it to the front, keeping the order of the others. A value v >= 3 is distance v-2,
which is pushed to the front, dropping R2. The three may hold equal values. The distance MUST be >= 1 and <= the available history,
i.e. the bytes from `lo` (section 2) up to the current position.

## 5. Errors

TRUNCATED, CORRUPT, CHECKSUM, UNSUPPORTED (magic, version, flag or type), OUTPUT_LIMIT, MEMORY_LIMIT, NOMEM,
PARAM.

Wrong magic or version, reserved flag bits and block types 4..7 are UNSUPPORTED. A wrong checksum is
CHECKSUM. Every other violation in this document is CORRUPT, including a wrong hcheck, a symbol-stream mode
above 2, a payload that ends too early inside its block, and bytes after the frame where none are allowed. When input has several faults, including being
truncated, a decoder may report any one of them; a proper prefix of a valid frame is always TRUNCATED.
A decoder may size its history from W alone, so a small frame with a large
wlog can hit MEMORY_LIMIT; encoders should choose the smallest sufficient W. OUTPUT_LIMIT and MEMORY_LIMIT are checked from declared lengths before allocating or writing.
In stream mode bytes already delivered are unverified until the trailer has been checked.

## 6. CM payload (type 3)

Conventions. Integers are unsigned 32-bit and wrap modulo 2^32 unless called *signed*. `>>` on a signed value
rounds towards minus infinity. `/` on unsigned values rounds down. `x[a..b]` includes both ends. `^` is
exclusive or, `|` or, `&` and. `?:` is as in C, and a comparison used as a number is 0 or 1.
Bits of a byte are coded from the most significant (b = 0) to the least (b = 7).

### 6.1 Payload and memory

    cfg    1 byte   bits 0..3 S (0..11), bits 4..5 model M, bits 6..7 MUST be 0
    thr    1 byte   flag threshold, any value; may differ in every block
    code   comp_len - 2 bytes, arithmetic code (6.3)

A payload shorter than 2 bytes is CORRUPT. The first CM block after a RESET creates the model state in its
initial condition (6.9). Every later CM block up to the next RESET continues that state and MUST have the same
cfg. Blocks of other types leave the state untouched, except that they advance the position.

**Position.** The first byte of the CM block that creates the state has position 1, and each content byte of
any block type adds 1, modulo 2^32. Position 0 is reserved to mean "none". `at(P)` is the content byte at
position P. In block B, position P is *visible* before the byte at position A if 1 <= A - P <= A - L (modulo
2^32), where L is the position of the byte `lo` of section 2 for block B.

Table sizes follow from cfg alone: H = 16 + S; slots occupy 2^H bytes; two match tables have 2^K entries of
32 bits, with K = H - 2 if H <= 24, else 22. All other state has a fixed size (6.10).

### 6.2 Fixed tables

**squash.** For signed x in [-2816, 2815], the 16-bit probability sq(x). Let e = 2^30. sq(0) = 32768. For i = 0, 1, ..., 2816:

    p = (e*65536 + (2^30 + e)/2) / (2^30 + e)          (64-bit)
    if i >= 1: sq(-i) = p;   if 1 <= i <= 2815: sq(i) = 65536 - p
    e = (e * 4278222862 + 2^31) >> 32                  (64-bit)

**stretch.** For a 16-bit probability p, st(p) is the smallest x with sq(x) >= 16*(p >> 4) + 8.

**clamp.** cl(x) = min(max(x, -2816), 2815).

**Reciprocals.** rec(n) = 2^17 / (2n + 3), n = 0..1023.

**Bit histories.** A state is a triple (n0, n1, last), numbered in order of discovery. State 0 is (0,0,0).
For i = 0, 1, 2, ... while state i exists, and for y = 0 then y = 1, compute the successor nx(i, y), giving it the
next free number if the triple is new:

    c = n_y + 1;  o = n_(1-y)
    if o > 2: o = 2 + (o>3) + (o>7) + (o>12) + (o>15) + (o>31)
    m = min(c, o, 5);  h = (40, 24, 9, 6, 5, 5)[m]
    c = min(c, h);  o = min(o, h)
    successor: n_y = c, n_(1-y) = o, last = y if c and o are both nonzero, else 0

There are 171 states. The initial probability of a state is ip = (2*n1 + 1) * 65536 / (2*(n0 + n1) + 2).

### 6.3 Arithmetic decoder

Registers x1 = 0, x2 = 2^32 - 1, x = the first four code bytes, most significant first. Bytes past the end of
the payload read as 0. They are counted in V, and code bytes consumed in U. `decode(p)`, with 1 <= p <= 65535 the
probability of a 1 in units of 2^-16:

    mid = x1 + (((x2 - x1) * p) >> 16)                 (64-bit product)
    if x <= mid: y = 1, x2 = mid;  else: y = 0, x1 = mid + 1
    while x1 >> 24 = x2 >> 24:
        x1 = x1 << 8;  x2 = x2 << 8 | 255;  x = x << 8 | next code byte

*End of block.* After raw_len bytes let k be the smallest number in 0..4 for which some multiple t of
2^(32-8k) satisfies x1 <= t <= x2, and take the smallest such t. The payload is valid if and only if all code
bytes were consumed, V = 4 - k, and x = t; otherwise it is CORRUPT. (An encoder writes a byte of x1 >> 24 each
time the loop above runs, and finally the k high bytes of t. So each content has one valid payload for given
cfg, thr and preceding state.)

### 6.4 Adaptive elements

    shift(s, y, r):  s = s + (((y ? 65535 : 0) - s) >> r)                      (signed difference)
    count(v, y):     v holds a 22-bit probability P = v >> 10 and a count n = v & 1023;
                     P = P + ((((y << 22) - P) * rec(n)) >> 16)                (signed, 64-bit)
                     n = min(n + 1, 1023)
    dot(x, w):       cl((sum of x[i]*w[i]) >> 14)                              (signed)
    train(x, w, e):  w[i] = min(max(w[i] + ((x[i]*e + 2^14) >> 15), -32768), 32767)  for every i   (signed)

### 6.5 History

All registers are 0 initially. Let G = 0x2F0B4C47. A byte is a *word byte* if it is an ASCII letter or digit,
`_`, or >= 128. After the byte c at position A has been decoded, in this order:

    hs = hs * (G << 6) + c + 1;   hl = hl * (G << 2) + c + 1
    c8 = c8 << 8 | c4 >> 24;      c4 = c4 << 8 | c
    if col < 4: first = first << 8 | c
    if c is space or tab, and indent = col: indent = indent + 1
    col = col + 1
    if c is a word byte: word = (word + c + 1) * G
    else:
        if word != 0: word2 = word1; word1 = word; word = 0
        punct = (punct + c + 1) * 0x3D4D51CB
        if c = 10: lprev = lstart; lstart = A + 1; col = punct = indent = first = 0

c1 below is c4 & 255.

### 6.6 Match and flag

State: match position mp (0 = none), length ml, recent misses ms (0..7), hits cool; tables TS and TL of positions,
all 0. At the start of each block, if mp is not 0 and not visible before the block's first byte, mp = ml = 0.
For each byte, at position A:

**1.** deep = (ml >= 512).

**2.** Let ts = TS[hs >> (32-K)] and tl = TL[hl >> (32-K)]. If ml < 16, try(tl, 14). Then, if ml < 16, try(ts, 6).
Then set both entries to A. Here `try(P, least)` is: do nothing if P = 0, P = mp or P is not visible before A.
Otherwise let n be the largest number <= 64 such that at(A-i) = at(P-i) for i = 1..n and all P-i are visible.
If n >= least and n > ml: mp = P, ml = n, ms = 0.

**3.** If mp = 0 there is no prediction: q = none, and the byte is mixed (6.7) with expected byte none.
Otherwise q = at(mp). Let B = bucket(ml):

    bucket(n) = n                                 for n < 16
                16 + ((n - 16) >> 2)              for n < 32
                min(31, 10 + 2l + ((n >> (l-1)) & 1)),  l = floor(log2 n),  otherwise

**4a.** If deep: f = FD[q << 8 | c1], p = f >> 16, plus 1 if p < 65535. hit = decode(p), then count(f, hit). If hit
the byte is q; otherwise it is mixed with R = 256 | ms << 5 | B, Q = 1, X = 0.

**4b.** Otherwise there are seven flag predictors (16-bit):

    F[0] = F0[ms << 5 | B]
    F[1] = F1[B << 8 | q]
    F[2+i] = FX[i][(v[i] * 0x2C1B3C6D + q * 0x297A2D39) >> 14],  i = 0..4,
             v = (c4 << 16, word, c4, punct, c4 << 8)
    x[i] = st(F[i]);  sf = dot(x, FW[B]);  p = sq(sf)

If p >= 256*thr: hit = decode(p). If hit the byte is q, else it is mixed with R = 256 | ms << 5 | B, Q = 1, X = 0.
If p < 256*thr nothing is decoded here, and the byte is mixed with
R = (sf + 2816) >> 5, Q = 2 + ((sf + 2816) >> 7), X = sf.

**5.** With c the decoded byte, if mp != 0, let hit = (c = q). If not deep: shift(F[i], hit, r) with r = 6 for i < 2 and 4 for the
others, and train(x, FW[B], (((hit << 16) - p) * 6) >> 5). These use the values read in 4b. In either case:

    mp = mp + 1
    if hit:  ml = min(ml + 1, 65535);  if cool > 0: cool = cool - 1;  else if ms > 0: ms = ms - 1, cool = 16
    else:    ml = 0;  cool = 16;  ms = min(ms + 1, 7)
    if mp = 0: ml = 0

**6.** Update the history (6.5).

### 6.7 Mixed byte: contexts and slots

Inputs: q (or none), and R, Q, X if there is a q. T counts mixed bytes, starting at 0 and stopping at 2^30.
rate = 7 + max(0, 8 - (T >> 12)), then T = T + 1.

*Byte above.* U = lprev + col. above = at(U) if lprev != 0, lstart - lprev > col and U is visible before A; otherwise 0.
above1 = at(U + 1) if above != 0 and U + 1 is visible before A; otherwise 0. col' = min(col, 255).

Context i has a pair (v, u):

| i | v | u | i | v | u |
|--:|---|---|--:|---|---|
| 0 | c1 | 0 | 10 | first | word*3 + c1 |
| 1 | c4 & 0xffff | 0 | 11 | 0 | 0 |
| 2 | c4 & 0xffffff | 0 | 12 | c4 | c8 & 255 |
| 3 | above << 8 \| c1 | above1 | 13 | c4 | c8 |
| 4 | above << 16 \| col' | 0 | 14 | indent << 8 \| c1 | word |
| 5 | c4 | 0 | 15 | word + first*5 | c1 |
| 6 | c4 | c8 & 0xffff | 16 | word*3 + word1 | word2*5 + c1 |
| 7 | word | c1 | 17 | c4 & 0xff00ff00 | 0 |
| 8 | word*3 + word1 | c1 | 18 | above << 24 \| (c4 & 0xffff) | above1 |
| 9 | punct | c1 \| above << 8 | 19 | punct | word |

| model M | contexts, in this order | N |
|--:|---|--:|
| 0 | 1, 5, 7, 9 | 4 |
| 1 | 1, 2, 5, 7, 8, 9, 10, 11 | 8 |
| 2 | 0..11 | 12 |
| 3 | 0..19 | 20 |

    mix(h):  h = h ^ (h >> 15);  h = h * 0x9E3779B1;  result h ^ (h >> 13)
    h = mix(v * 0x2C1B3C6D + (u + i * 0x01000193) * 0x297A2D39)

For the second nibble (b = 4), with c0 the 1 followed by the four bits decoded so far, m = mix(h + c0 * 0x9E3779B1) and

    h = m                                              for i < 5
    h = ((h ^ 1024) & ~1023) | (m & 1023)              for i >= 5

*Slots.* The slot memory is 2^(H-6) lines of four slots of 16 bytes: a check byte and the states of 15 nodes.
find(h): line = (h >> 10) mod 2^(H-6), chk = h & 255, f = (h >> 8) & 3. Look at slots f, f^1, f^2, f^3 in this order. Take
the first whose check byte is chk. If there is none, take the one whose node 1 has the smallest state number, the
first of equals, set its check byte to chk and its 15 nodes to 0.

Before b = 0 and again before b = 4 call find for the N contexts in order. seen is the number of contexts whose node 1 is
not 0 immediately after its own call. (A later call may clear or share an earlier slot; the slots stay as they are then.)

### 6.8 Mixed byte: one bit

c0 is 1 followed by the bits already decoded of this byte. node is 1 followed by the bits already decoded of this nibble.
SM[j][s] is the 16-bit probability of state s in the j-th context of the model, j = 0..N-1.

**Reading ahead.** s[j] = node state of context j and P[j] = SM[j][s[j]] are read for bits 0 and 4 after the find calls. For all other bits
they are read *before* the updates (step 5) of the bit above, although the node depends on that bit's value.

**1.** The bit is *expected* if q is not none and the bits already decoded are the leading bits of q. Then eb is the
next bit of q, Z = MB[8R + b], a = st(Z >> 16). Inputs, all signed:

    x[j] = st(P[j]), j < N
    x[N]   = eb ? a : -a   if expected, else 0
    x[N+1] = eb ? X : -X   if expected, else 0
    x[N+2] = st(O1[c1 << 8 | c0])
    x[N+3] = 256

**2.** Four weight rows, and one for the second layer:

    W[0][c0]    W[1][8*(expected ? Q : 0) + b]    W[2][8*c1 + b]    W[3][8*seen + b]    V[c0]
    o[k] = dot(x, row k), k = 0..3;   g = dot(o, V[c0]);   pf = sq(g)

**3.** Two maps of rows of 45 values, interpolated: A1 row c1 << 8 | c0; A2 row E << 8 | c0, where
E = (q + 1) & 255 if expected, else 0. With t = g + 2816, i = t >> 7, f = t & 127:

    pk = (row[i] * (128 - f) + row[i+1] * f) >> 7
    p = (2*pf + p1 + p2 + 2) >> 2

**4.** y = decode(p).

**5.** Updates. Every right-hand side uses the values read in steps 1 to 3 (and, for s and P, when they were read):

    train(x, row k, (((y << 16) - sq(o[k])) * rate) >> 5), k = 0..3
    train(o, V[c0], (((y << 16) - pf) * 2) >> 5)
    shift(row[i + (f >> 6)], y, 6) in A1 and in A2
    for j = 0..N-1 in order: SM[j][s[j]] = P[j] + (((y ? 65535 : 0) - P[j]) >> 7);  node of slot j = nx(s[j], y)
    shift(O1[c1 << 8 | c0], y, 6)
    if expected: count(Z, y = eb)

### 6.9 Initial state

Slots, TS, TL, and all registers, ms, ml, mp, cool, T: 0.

| element | entries | value |
|---|---|---|
| SM | N x states | ip of the state |
| W | 256, 64, 2048, 21 rows of N+4 | 4096 |
| V | 256 rows of 4 | 4096 |
| A1, A2 | 65536 rows of 45 | sq(128*(j - 22)) for j < 44, sq(2815) for j = 44 |
| MB | 4096 | 0x80000000 |
| O1 | 65536 | 0x8000 |
| FD | 65536 | 0xff000000 |
| F0 | 256 | 0xc000 |
| F1, FX | 8192, 5 x 2^18 | 0xf000 |
| FW | 32 rows of 7 | 8192 for i = 0, else 2340 |

### 6.10 Bounds and check values

Every index above is in range for every input, so a decoder needs no checks other than those of 6.1 and 6.3. Work per
byte is bounded: at most 8 + 1 calls of decode, 128 byte comparisons in `try` and 2N find calls. Intermediate values fit
32 signed bits except where 64 bits are stated.

| check | value |
|---|---|
| sum of sq(x), x = -2816..2815 | 184516609 |
| sum of abs(st(16i)), i = 0..4095 | 1453477 |
| XXH64 (seed 0) of the bytes nx(0,0), nx(0,1), nx(1,0), ..., nx(170,1) | bb9b299da12a9742 |

*Vector 1.* The 68 bytes `for (i = 0; i < 9; i++) a[i] = 0;\nfor (i = 0; i < 9; i++) b[i] = 1;\n` (`\n` = byte 10) as the first
block with cfg 0x10 and thr 242 have the payload

    10 f2 ae 61 a6 97 c0 b6 82 75 d6 6f 03 70 57 7b f7 75 88 21 cc 22 99 2f
    53 2d d3 ef 15 63 32 d9 67

*Vectors 2-5.* Content of 100000 bytes d[0..99999]: v = 1; for each i: v = v * 1103515245 + 12345, r = v >> 16; if i < 1000 or
r mod 200 = 0, d[i] = 10 if r mod 11 = 0, else 32 + r mod 64; otherwise d[i] = d[i - 1000 + 7*((i / 5000) mod 3)].
XXH64 of the content is 18159da9f9bcf0dd. As one block with thr 242:

| cfg | payload bytes | XXH64 of the payload |
|---|--:|---|
| 0x02 | 1999 | 366aef09fc792c6b |
| 0x12 | 1942 | 35c23741a9a5fb71 |
| 0x22 | 1962 | a351e0fb95fb3fda |
| 0x32 | 2019 | c8ade2a9881630da |

Memory of the reference decoder: 14.6 MiB + 2^H + 2^(K+3) bytes, that is 14.8 MiB for S = 0, 62.6 for S = 8, 110.6 for
S = 10 and 174.6 for S = 11, besides the history window. An encoder should not use S = 11 with W = 2^27 if the total is to
stay below 256 MiB: it needs 302.6 MiB.

## 7. Test-vector convention

`tests/conformance/vectors/NAME.hex` holds a whole frame in hex (whitespace ignored, `#` starts a comment).
`NAME.out` holds the expected content in the same notation, or `NAME.err` holds one error name from
section 5. Vectors are written by hand or by an independent tool and reviewed, never regenerated to
make a failing test pass.
