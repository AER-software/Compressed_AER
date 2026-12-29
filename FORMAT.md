# .aer format, draft 0.11 (contract C-0.11)

Experimental. Any change bumps the draft number here. Draft 0.10 added the block types 4 and 5, draft 0.11 adds type 6 (word codes); every frame of draft 0.10 is unchanged.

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
the CLI rejects trailing bytes. If SIZE is present the content length MUST equal it: the sum of raw_len, except where section 10 applies.
Input ending before the frame end is TRUNCATED, which is distinct from CORRUPT.
There are no external dictionaries in v1. A future one needs a new flag bit, which v1 decoders reject.

## 2. Block

    tag          1 byte   bits 0..2 type, bit 3 RESET, bits 4..6 MUST be 0, bit 7 LAST
    raw_len      varint   decoded bytes, <= Bmax = min(W, 2^24)
    comp_len     varint   payload bytes, present only for types 2 to 6,
                          MUST satisfy 1 <= comp_len < raw_len
    payload

| type | name | payload |
|---:|---|---|
| 0 | RAW | raw_len bytes, copied |
| 1 | RUN | 1 byte, repeated raw_len times |
| 2 | LZ  | section 4 |
| 3 | CM  | section 6 |
| 4 | LZA | section 8 |
| 5 | BWT | section 9 |
| 6 | WORDS | section 10; MUST carry RESET and MUST NOT carry LAST |
| 7 | - | MUST be rejected |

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

Wrong magic or version, reserved flag bits and block types 6 and 7 are UNSUPPORTED. A wrong checksum is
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

**Restart distance.** Creating the state clears tens of MiB. So a CM block that creates it MUST begin at least 65536 content
bytes after the beginning of the previous CM block that did so, if there is one; otherwise it is CORRUPT. Decode time is then
bounded by the content length.

**Position.** The first byte of the CM block that creates the state has position 1, and each content byte of
any block type adds 1, modulo 2^32. Position 0 is reserved to mean "none". `at(P)` is the content byte at
position P. In block B, position P is *visible* before the byte at position A if 1 <= A - P <= A - L (modulo
2^32), where L is the position of the byte `lo` of section 2 for block B.
If blocks of other types lie between the RESET and that first CM block, their bytes have the positions 0, -1, -2, ... modulo
2^32. They are visible if they are not before `lo`, and at() reads them, for example when `try` (6.6) compares bytes. A
*stored* position of 0 still means "none".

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

There are 171 states. The initial probability of a state is ip = (6*n1 + 1) * 65536 / (6*(n0 + n1) + 2).

### 6.3 Arithmetic decoder

Registers x1 = 0, x2 = 2^32 - 1, x = the first four code bytes, most significant first. Bytes past the end of
the payload read as 0. They are counted in V, and code bytes consumed in U. `decode(p)`, with 0 <= p <= 65535 the
probability of a 1 in units of 2^-16 (p = 0 still leaves room for y = 1):

    mid = x1 + (((x2 - x1) * p) >> 16)                 (64-bit product)
    if x <= mid: y = 1, x2 = mid;  else: y = 0, x1 = mid + 1
    while x1 >> 24 = x2 >> 24:
        x1 = x1 << 8;  x2 = x2 << 8 | 255;  x = x << 8 | next code byte

*End of block.* After raw_len bytes let k be the smallest number in 0..4 for which some multiple t of
2^(32-8k) satisfies x1 <= t <= x2, and take the smallest such t. The payload is valid if and only if all code
bytes were consumed, V = 4 - k, x = t, and no mixed byte was ruled out by its flag (6.7); otherwise it is CORRUPT. (An encoder writes a byte of x1 >> 24 each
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

All registers are 0 initially. Only bytes of CM blocks pass through this section: blocks of other types advance the position
and can be read with at(), but change no register and no table. Let G = 0x2F0B4C47. A byte is a *word byte* if it is an ASCII letter or digit,
`_`, or >= 128. After the byte c at position A has been decoded, in this order:

    hs = hs * (G << 6) + c + 1;   hl = hl * (G << 2) + c + 1
    c8 = c8 << 8 | c4 >> 24;      c4 = c4 << 8 | c
    if col < 4: first = first << 8 | c
    col = col + 1
    if c is a word byte: word = (word + c + 1) * G
    else:
        if word != 0: word1 = word; word = 0
        punct = (punct + c + 1) * 0x3D4D51CB
        if c = 10: lprev = lstart; lstart = A + 1; col = punct = first = 0
    update the field pointer (below)

c1 below is c4 & 255.

**Field pointer.** `fp` is a position in an earlier line that is alike up to numbers (0 = none), kept by a table TF of 2^14
positions, all 0. `num` counts the digits of the current number, `cmp` is 1 or 2 once it is known to be above or below the old
one, `skel` is a hash of the line, `quoted`, `str` and `key` follow strings. "Digit" here means 0..9, or a letter a..f or A..F
if num > 0. After the byte c at position A, using at(fp) as the old byte:

    if c = '"': quoted = 1 - quoted; if quoted = 1: str = 0
    else if quoted = 1: str = (str + c + 1) * G
    else if c = ':': key = str
    if c is a digit:
        if fp != 0: { if cmp = 0: cmp = 1 if c > at(fp), 2 if c < at(fp), else 0;  fp = fp + 1 }
        if num = 0: skel = (skel + 49) * G
        num = num + 1
    else:
        num = cmp = 0;  skel = (skel + c + 1) * G
        if c = 10: skel = quoted = str = key = 0
        if c is a word byte: fp = fp + 1 if fp != 0 and at(fp) = c, else 0
        else: e = TF[(skel * 0x9E3779B1) >> 18];  TF[same index] = A + 1
              fp = e if e != 0 and e is visible before A + 1, else 0

At the start of each block, if fp is not 0 and not visible before the block's first byte, fp = 0. Before a byte is decoded,
o = at(fp), or 256 if fp = 0, and the *field state* is

    fs = 2 if num > 0 and cmp > 0;  1 if num > 0 and cmp = 0;  3 if num = 0 and o is one of the bytes 0..9 in ASCII;  0 otherwise

### 6.6 Match and flag

State: match position mp (0 = none), length ml, recent misses ms (0..7), hits cool, bytes left for realignment rl (0..24); tables TS and TL of positions,
all 0. At the start of each block, if mp is not 0 and not visible before the block's first byte, mp = ml = 0.
For each byte, at position A:

**1.** deep = (ml >= 512).

**2.** Let ts = TS[hs >> (32-K)] and tl = TL[hl >> (32-K)]. If ml < 16, try(tl, 14). Then, if ml < 16, try(ts, 6).
Then set both entries to A. Here `try(P, least)` is: do nothing if P = 0, P = mp or P is not visible before A.
Otherwise let n be the largest number <= 64 such that at(A-i) = at(P-i) for i = 1..n and all P-i are visible.
If n >= least and n > ml: mp = P, ml = n, ms = 0.
Then, if rl > 0: set rl = rl - 1, and after that, if ml < 4 and mp != 0, *realign*:

- If mp - L < 36 (modulo 2^32) or A - mp <= 32, do nothing.
- Otherwise let same(P, m) be the largest n <= m such that at(A-i) = at(P-i) for i = 1..n and all P-i are visible. For d = 1, 2, ..., 32 in this
  order look at P = mp + d and then at P = mp - d. At the first P with same(P, 4) = 4: mp = P, ml = same(P, 32), ms = 2, and stop. If
  there is none, nothing changes.

cool does not change. Step 3 uses the new mp, ml and ms; deep keeps its value from step 1. If other blocks precede the first CM block, P can be 0:
then mp = 0, ml = 0 and there is no prediction; ms is set as stated. rl, like ms, survives block ends and blocks of other types, also when mp is dropped.

**3.** If mp = 0 there is no prediction: q = none, and the byte is mixed (6.7) with expected byte none.
Otherwise q = at(mp). Let B = bucket(ml):

    bucket(n) = n                                 for n < 16
                16 + ((n - 16) >> 2)              for n < 32
                min(31, 10 + 2l + ((n >> (l-1)) & 1)),  l = floor(log2 n),  otherwise

**4a.** If deep: f = FD[q << 8 | c1], p = f >> 16, plus 1 if p < 65535. hit = decode(p), then count(f, hit). If hit
the byte is q; otherwise it is mixed with R = 256 | ms << 5 | B, Q = 1.

**4b.** Otherwise there are eight flag predictors (16-bit). `wb(c)` is 1 for a word byte, else 0:

    F[0] = F0[ms << 5 | B]
    F[1] = F1[B << 8 | q]
    F[2+i] = FX[i][(v[i] * 0x2C1B3C6D + q * 0x297A2D39) >> 14],  i = 0..5,
             v = (c4 << 16, word, c4, punct, c4 << 8, o | min(col, 255) << 9 | cmp << 20)
    D = 16*wb(q) + 8*wb(c1) + 4*(o != 256 and o != q) + fs
    CB = col >> 3 if col < 32, 4 if col < 64, 5 if col < 128, 6 if col < 256, else 7
    x[i] = st(F[i]);  sf = dot(x, FW[32*(32*CB + D) + B]);  p = sq(sf)

If p >= 256*thr: hit = decode(p). If hit the byte is q, else it is mixed with R = 256 | ms << 5 | B, Q = 1.
If p < 256*thr nothing is decoded here, and the byte is mixed with
R = (sf + 2816) >> 5, Q = 2 + ((sf + 2816) >> 7).

**5.** With c the decoded byte, if mp != 0, let hit = (c = q). If not deep: shift(F[i], hit, r) with r = 6 for i < 2 and 4 for the
others, and train(x, FW[32*(32*CB + D) + B], (((hit << 16) - p) * 6) >> 5). These use the values read in 4b. In either case:

    mp = mp + 1
    if hit:  ml = min(ml + 1, 65535);  if cool > 0: cool = cool - 1;  else if ms > 0: ms = ms - 1, cool = 16
    else:    if ml >= 6: rl = 24;   ml = 0;  cool = 16;  ms = min(ms + 1, 7)
    if mp = 0: ml = 0

(rl depends on ml before it is cleared. A miss in deep mode counts as well.)

**6.** Update the history (6.5).

### 6.7 Mixed byte: contexts and slots

Inputs: q (or none), and R, Q, which are both 0 if there is no q. If hit was decoded as 0 in 4a or 4b and the mixed byte turns out to be q, the
payload is CORRUPT.

*Byte above.* U = lprev + col. above = at(U) if lprev != 0, lstart - lprev > col and U is visible before A; otherwise 0.
above1 = at(U + 1) if above != 0 and U + 1 is visible before A; otherwise 0. col' = min(col, 255).

Context number i has a pair (v, u). The model lists which numbers it uses. The number i enters the hash and selects the
rule for the second nibble; the ordinal j = 0..N-1 in the list selects SM[j] and the mixer input x[j].

| i | v | u | i | v | u |
|--:|---|---|--:|---|---|
| 0 | c4 & 0xffff | 0 | 11 | fs != 0 ? dv : punct | fs != 0 ? du : c1 \| above << 8 |
| 1 | c4 & 0xffffff | 0 | 12 | first | word*3 + c1 |
| 2 | word | c1 | 13 | num | c1 if it is one of 0..9 in ASCII, else 0 |
| 3 | fs != 0 ? dv : key | fs != 0 ? du : word*3 + c1 | 14 | 0 | 0 |
| 4 | above << 16 \| col' | 0 | 15 | c4 & 0xff00ff00 | 0 |
| 5 | above << 8 \| c1 | above1 | 16 | above << 24 \| (c4 & 0xffff) | above1 |
| 6 | c4 | 0 | 17 | punct | word |
| 7 | c4 | c8 & 0xffff | 18 | dv | du |
| 8 | word*3 + word1 | c1 | 19 | key | str |
| 9 | punct | c1 \| above << 8 | 20 | o << 16 \| q' | cmp |
| 10 | q' << 8 \| c1 | ms | | | |

| model M | contexts, in this order | N |
|--:|---|--:|
| 0 | 0, 2, 6, 11 | 4 |
| 1 | 0, 1, 3, 6, 8, 9, 10, 12 | 8 |
| 2 | 0, 1, 3, 4, 6, 7, 8, 9, 10, 12, 13, 17 | 12 |
| 3 | 0..10, 12..20 | 20 |

Context numbers 0, 1, 2, 6 and 7 have *fixed* state maps: SM[j] keeps its initial values (6.9) if the j-th context of the model has one of these numbers.

    mix(h):  h = h ^ (h >> 15);  h = h * 0x9E3779B1;  result h ^ (h >> 13)
    h = mix(v * 0x2C1B3C6D + (u + i * 0x01000193) * 0x297A2D39)

where q' = q, or 256 if there is none; o1 = at(fp + 1) if fp != 0 and fp + 1 is visible before A, else 0; and

    (dv, du) = (o << 8 | o1,  2^31 | cmp << 8 | (num > 0))

For the second nibble (b = 4), with c0 the 1 followed by the four bits decoded so far, m = mix(h + c0 * 0x9E3779B1) and

    h = m                                              for i < 4, and for every i if M = 3
    h = ((h ^ 1024) & ~1023) | (m & 1023)              otherwise

*Slots.* The slot memory is 2^(H-6) lines of four slots of 16 bytes: a check byte and the states of 15 nodes.
find(h): line = (h >> 10) mod 2^(H-6), chk = h & 255, f = (h >> 8) & 3. Look at slots f, f^1, f^2, f^3 in this order. Take
the first whose check byte is chk. If there is none, take the one whose node 1 has the smallest state number, the
first of equals, set its check byte to chk and its 15 nodes to 0.

Before b = 0 and again before b = 4 call find for the N contexts in order. seen is the number of contexts whose node 1 is
not 0 immediately after its own call. (A later call may clear or share an earlier slot; the slots stay as they are then.)

*Run predictor.* A table RT of 2^16 entries (byte, run 0..15, check 0..15), all 0. Before the first bit let
t = mix(word * 0x2C1B3C6D + (c4 & 0xffff) * 0x297A2D39), e = RT[t >> 16], rb = e.byte, and rn = e.run if e.check = (t & 15), else 0.
u = 0 if q is none, 1 if rb = q, 2 otherwise. After the last bit, with c the byte decoded, the entry becomes
(c, rn > 0 and rb = c ? min(rn + 1, 15) : 1, t & 15).

*Classes.* class(c) = 0 for byte 10; 1 for any other c <= 32; 2 for 0..9; 3 for a..z; 4 for A..Z; 5 for c >= 128; 6 for `"`, `'` and `_`; 7 for the rest.
With k1 = class(c4 & 255), k2 = class((c4 >> 8) & 255), k3 = class((c4 >> 16) & 255), and a comparison counting as 1 if true, else 0:

    E0 = 8*quoted + k1
    E2 = 256*(2 <= k3 <= 5) + 32*k1 + 4*k2 + (ml > 0) + (ml > 11) + (ml > 31)          (ml as in step 3 of 6.6)
    E3 = 21*(4*(rn > 0 ? 1 + u : 0) + fs) + seen                                       (seen changes before b = 4)

### 6.8 Mixed byte: one bit

c0 is 1 followed by the bits already decoded of this byte. node is 1 followed by the bits already decoded of this nibble.
SM[j][s] is the 16-bit probability of state s in the j-th context of the model, j = 0..N-1.

**Reading ahead.** s[j] = node state of context j and P[j] = SM[j][s[j]] are read for bits 0 and 4 after the find calls. For all other bits
they are read *before* the updates (step 5) of the bit above, although the node depends on that bit's value.

**1.** The bit is *expected* if q is not none and the bits already decoded are the leading bits of q. Then eb is the
next bit of q, Z = MB[8R + b], a = st(Z >> 16). The bit is *run-expected* if rn > 0 and the bits already decoded are the leading bits
of rb. Then nb is the next bit of rb, Y = RP[8*(16*u + rn) + b], a' = st(Y >> 16). Inputs, all signed:

    x[j] = st(P[j]), j < N
    x[N]   = eb ? a : -a   if expected, else 0
    x[N+1] = nb ? a' : -a'   if run-expected, else 0
    x[N+2] = st(O1[c1 << 8 | c0])
    x[N+3] = 256

**2.** Four weight rows, and one for the second layer:

    W[0][256*E0 + c0]    W[1][8*(expected ? Q : 0) + b]    W[2][8*E2 + b]    W[3][8*E3 + b]    V[c0]
    o[k] = dot(x, row k), k = 0..3;   g = dot(o, V[c0]);   pf = sq(g)

**3.** One map of rows of 45 values, interpolated: row A2[E << 8 | c0], where E = (q + 1) & 255 if expected, else 0.
With t = g + 2816, i = t >> 7, f = t & 127:

    p2 = (row[i] * (128 - f) + row[i+1] * f) >> 7
    p = (pf + 3*p2 + 2) >> 2

**4.** y = decode(p).

**5.** Updates. Every right-hand side uses the values read in steps 1 to 3 (and, for s and P, when they were read):

    if abs((y << 16) - pf) > 1024:
        train(x, row k, (((y << 16) - sq(o[k])) * 14) >> 5), k = 0..3
        train(o, V[c0], (((y << 16) - pf) * 2) >> 5)
    shift(row[i + (f >> 6)], y, 6) in A2
    for j = 0..N-1 in order:
        if the map of j is not fixed (6.7): SM[j][s[j]] = P[j] + (((y ? 65535 : 0) - P[j]) >> 7)
        node of slot j = nx(s[j], y)
    shift(O1[c1 << 8 | c0], y, 6)
    if expected: count(Z, y = eb)
    if run-expected: count(Y, y = nb)

(No sq(x) is exactly 1024 away from 0 or 65536, so > and >= mean the same.)

### 6.9 Initial state

Slots, TS, TL, and all registers, ms, ml, mp, cool, rl, and all entries of RT: 0.

| element | entries | value |
|---|---|---|
| SM | N x states | ip of the state |
| W | 4096 (16*256), 368 (46*8), 4096 (512*8), 2688 (4*4*21*8) rows of N+4 | 3700 for the N contexts, then 6000, 1400, 3700, 2000 |
| V | 256 rows of 4 | 4096 |
| A2 | 65536 rows of 45 | sq(128*(j - 22)) for j < 44, sq(2815) for j = 44 |
| MB | 4096 | 0x80000000 |
| RP | 384 | 0xc0000000 |
| O1 | 65536 | 0x8000 |
| FD | 65536 | 0xff000000 |
| F0 | 256 | 0xc000 |
| F1 | 8192 | 0xf000 |
| FX | 6 x 2^18 | 0xd000 |
| FW | 8192 rows of 8 | 8192 for i = 0, else 2340 |

### 6.10 Bounds and check values

Every index above is in range for every input, so a decoder needs no checks other than those of 6.1, 6.3 and 6.7. Work per
byte is bounded: at most 8 + 1 calls of decode, 128 byte comparisons in `try`, 288 in realignment and 2N find calls. Intermediate values fit
32 signed bits except where 64 bits are stated.

| check | value |
|---|---|
| sum of sq(x), x = -2816..2815 | 184516609 |
| sum of abs(st(16i)), i = 0..4095 | 1453477 |
| XXH64 (seed 0) of the bytes nx(0,0), nx(0,1), nx(1,0), ..., nx(170,1) | bb9b299da12a9742 |

*Vector 1.* The 68 bytes `for (i = 0; i < 9; i++) a[i] = 0;\nfor (i = 0; i < 9; i++) b[i] = 1;\n` (`\n` = byte 10) as the first
block with cfg 0x10 and thr 242 have the payload

    10 f2 a4 08 e6 d7 c3 f5 7f 78 df 19 0a 59 70 52 fc 59 e9 c0 85 16 e1 03
    62 8c 67 5f eb 37 e4 68 11 37 46

*Vectors 2-5.* Content of 100000 bytes d[0..99999]: v = 1; for each i: v = v * 1103515245 + 12345, r = v >> 16; if i < 1000 or
r mod 200 = 0, d[i] = 10 if r mod 11 = 0, else 32 + r mod 64; otherwise d[i] = d[i - 1000 + 7*((i / 5000) mod 3)].
XXH64 of the content is 18159da9f9bcf0dd. As one block with thr 242:

| cfg | payload bytes | XXH64 of the payload |
|---|--:|---|
| 0x02 | 1982 | 2367c60104237fdd |
| 0x12 | 1954 | cb59abe352cde882 |
| 0x22 | 1932 | 3675f7df88e03e1b |
| 0x32 | 1916 | 6875e4f700596a40 |

Memory of our decoder: 10.1 MiB + 2^H + 2^(K+3) bytes, that is 10.3 MiB for S = 0, 58.1 for S = 8, 106.1 for
S = 10 and 170.1 for S = 11, besides the history window. An encoder should not use S = 11 with W = 2^27 if the total is to
stay below 256 MiB: it needs 298.1 MiB.

## 7. Nibble coder (used by types 4 and 5)

**Model.** A model c[0..15] holds cumulative counts out of 32768; c[0] = 0. Initially c[i] = 2048 i. A symbol 0..15 is always coded with a
pair of models (a, b). Let m[i] = (a[i] + b[i]) >> 1 and m[16] = 32768; m is strictly increasing (each symbol keeps at least 12, see
research/rc2/NOTES.md).

**Stream.** Four states x[0..3], 4 bytes each, then 16-bit words. To decode a symbol in *lane* j:

    v = x[j] & 32767;  s = the largest i <= 15 with m[i] <= v
    x[j] = (m[s+1] - m[s]) * (x[j] >> 15) + v - m[s]
    if x[j] < 65536: x[j] = x[j] << 16 | next word

Then both models move towards s, with t = 12 i for i <= s and t = 32768 - 12 (16 - i) for i > s:

    a[i] = a[i] + ((t - a[i]) >> ra);   b[i] = b[i] + ((t - b[i]) >> rb)        (signed)

A stream shorter than 16 bytes, one that lacks a word, one that is not used up, and one after which not all four states are 65536
are CORRUPT.

**Row.** `row(n; a_j, b_j)` decodes one symbol in each of the lanes 0..n-1, in this order. All lanes read their models before any lane changes
one; the changed models are then stored in the order of the lanes. So if lanes share a model, the last one's change counts and the others' are lost.

**List.** A list of n items has w = ceil(n / 4) rows. Row i holds the items i, w + i, 2w + i, 3w + i that are below n; item jw + i belongs to lane j. The rows are
decoded in order, for every item of a row its first symbol, then for every item its second one, and so on, each time with `row`. "Previous" below refers to the row before, in the same lane.

## 8. LZA payload (type 4)

raw_len MUST be <= 2^20. All models start in their initial condition in every block; ra = 5, rb = 7. Except for the copies at the end, decoding needs no other block.

    sub      1 byte   0 or 1
    nseq     varint   \
    nlit     varint    | at most 4 bytes each
    zl       varint    |
    zs       varint   /
    extra             the bytes up to the two streams: a bit string as in section 3
    lits     zl bytes nibble stream
    seqs     zs bytes nibble stream

nlit <= raw_len, nseq <= (raw_len - nlit) / 2, zl = 0 if and only if nlit = 0, and zs = 0 if and only if nseq = 0, are all MUST.

**seqs, first part.** A list of nseq items with three symbols each: length class L, distance class O, match class M. Previous M (initially 0)
is p, previous min(O, 3) (initially 3) is k:

| symbol | a | b |
|---|---|---|
| L | LEN[k][p] | LEN2[p] |
| O | OFF[L > 0][k][L > 0 ? L > 2 : p > 5] | OFF2[p] |
| M | ML[mc[O]][L] | ML2[L > 0][p] |

mc = 0,1,2,3,4,4,4,4,5,5,5,5,6,6,6,7.

**seqs, second part.** For each sequence in order: literal run ll, match length ml, distance d.

*Length* from a class c: c if c < 12. Otherwise base 12, 28, 284, 65820 plus a number of 1, 2, 4, 6 nibbles for c = 12, 13, 14, 15, highest nibble first.
Nibble i (0 = lowest) is decoded in lane i mod 4 with the pair LX[c-12][i][0], LX[c-12][i][1]. ll uses the class L; ml is 2 plus the
length from class M, with tables MX instead of LX.

*Distance.* Recent distances R0, R1, R2 start as 1, 4, 8. O = 0, 1, 2 selects one and moves it to the front as in section 4. Otherwise let

    e = nibble in lane 0 with SMALL[0][0], SMALL[0][1]            if O = 3;    e > 7 is CORRUPT
        19 + nibble in lane 0 with SMALL[1][0], SMALL[1][1]       if O = 15;   e > 30 is CORRUPT
        O + 4                                                     otherwise
    e = 0:       r = 0
    e = 1..4:    r = nibble in lane 0 with TOP[e][0], TOP[e][1];  r >= 2^e is CORRUPT
    e = 5..7:    h = nibble as before;  r = h << (e-4) | next e-4 bits of extra
    e >= 8:      h = nibble with TOP[e] in lane 2t, g = nibble with LOW[e][0], LOW[e][1] in lane 2t+1; t is 0 for the first distance
                 of this kind in the block, 1 for the second, 0 for the third, and so on;  r = h << (e-4) | (next e-8 bits of extra) << 4 | g
    d = 2^e + r, pushed to the front, dropping R2

The literal runs together MUST NOT exceed nlit nor the output raw_len, and raw_len minus the length of all runs and matches MUST be the number of literals left, which end the block.
extra MUST be used up with less than 8 padding bits, all 0.

**lits.** A list of nlit bytes, high nibble H first, then the low one. Let q be the content offset of the literal, counted from the start of the frame (of coded text: section 10), mod 4. If the
literal is the first of the run before sequence 0, let f = 0; if it is the first of a later run (or of the rest), f = (M > 5) + 2 (O > 2) with the classes of the sequence before the run.
For a first literal P = 256 + f, Q = 16; otherwise P = previous literal in the lane (0 in the first row), Q = P >> 4.

| symbol | a | b |
|---|---|---|
| H | HI[P] | HI2[q][Q] |
| low | LO[P][H] | LO2[H][Q][q] |

**Output.** For each sequence ll literals, then ml bytes from distance d, byte by byte as in section 4; then the remaining literals. d MUST be <= the available
history. If sub = 1, a literal is the coded byte plus, modulo 256, the byte D back, where D is the distance of the latest sequence of the block, 1 before the first;
a byte before `lo` counts as 0.

## 9. BWT payload (type 5)

raw_len MUST be in 4096..2^24. The block uses no history, but later blocks can refer to it.

Let N be raw_len without its lowest bit, and y the first N bytes. Sort the N non-empty suffixes of y, a suffix that is a prefix of another one first. They are the rows
1..N; row 0 is the empty suffix. Let row(i) be the row of the suffix that starts at y[i]. The transform l[0..N-1] lists for the rows 0, 1, ..., N the byte before the suffix, leaving out row(0), which has none.

    prim     4 bytes  row(0)
    odd      1 byte   the last content byte if raw_len is odd, else MUST be 0
    mode     1 byte   0 or 1
    rows     4 bytes each: row(i 2^g) for i = 1, 2, ... while i 2^g < N; g is the smallest number >= 12 with (N-1) >> g < 512
    l        by mode

All rows MUST be in 1..N. They let a decoder rebuild 2^g bytes at a time, independently. prim and the rows MUST fit l; a decoder need not check that they do, but must stay within its
buffers whatever they are. (It then delivers wrong content, which the checksum reveals. So for such a payload both CORRUPT and CHECKSUM are correct reports.)

**Inversion.** Let B(p) = l[p] for p < prim and l[p-1] for p > prim, C(c) = 1 + the number of bytes of l below c, and F(p) = C(B(p)) + the number of
rows q < p, q != prim, with B(q) = B(p). Then y[N-1] = B(0), and if p is the row of the suffix at i, y[i-1] = B(p) and F(p) is the row of the suffix at i-1; F(0) = row(N-1).

### 9.1 Mode 0

l is cut in segments of 2^20 bytes, the last one shorter. First the coded size of every segment, 4 bytes each, then the segments. They MUST fill the payload exactly.
A segment whose coded size is its length n is stored. Otherwise the size MUST be below n and at least 20:

    runs     4 bytes  number r of runs, 1 <= r <= n
    stream   nibble stream, ra = 4, rb = 5

*First part.* A list of r items with three symbols: high nibble H and low nibble of the run's byte v, then the length class Y. **Every lane has models of its own**, all in their initial condition at
the start of the segment. Per lane: v1, v2 the previous two bytes, k1, k2 the previous two levels, S[256] the level of the latest run of every byte; all 0 at first.

| symbol | a | b |
|---|---|---|
| H | HI2[k1][k2] | HI[v1] |
| low | LO2[H][k1] | LO[v1][H] |
| Y | LEN2[k1][S[v]][v2 = v] | LEN[v][S[v]] |

Then k2 = k1, v2 = v1, v1 = v, k1 = S[v] = (0,1,2,2,3,3,3,3,4,4,4,5,6,7,7,7)[Y].

*Second part.* For every run in list order with Y > 10: c = Y - 11 (Y = 15 is c = 4 and CORRUPT), a number of 1, 2, 3, 5 nibbles for c = 0..3, highest first, nibble i in lane i mod 4 with the pair
EXT[c][i][0], EXT[c][i][1] of the models of lane 0. The run has 1 + Y bytes if Y <= 10, else 1 + (11, 27, 283, 4379)[c] plus this number. All runs together MUST have exactly n bytes.

### 9.2 Mode 1

l is one sequence of maximal or shorter runs, coded with binary decisions.

**Decoder.** x1 = 0, x2 = 2^32 - 1, x = the first four bytes, most significant first. `decode(p)`:

    mid = x1 + (((x2 - x1) * p) >> 16)
    if x <= mid: y = 1, x2 = mid;  else: y = 0, x1 = mid + 1
    k = the number of leading bytes in which x1 and x2 agree, but at most 3
    k times:  x1 = x1 << 8;  x2 = x2 << 8 | 255;  x = x << 8 | next byte

(Section 6.3 has no limit on k.) Reading past the end of the payload and bytes left over after the last run are CORRUPT.

**Tables.** e(0) = 2^30, e(i+1) = (e(i) * 1069555701 + 2^29) >> 30. For i = 0..4095 and z = i - 2048:
SQ[i] = (e(-z) * 2^16) / (2^30 + e(-z)) if z < 0, else 2^46 / (2^30 + e(z)); then limited to 32..65503.
ST[i] = (the smallest j with SQ[j] >= 16 i + 8, or 4095 if there is none) - 2048.

**Decision** of kind t (0 byte, 1 length) with six counters q[0..5], weight set W and map row A (signed arithmetic):

    s[i] = ST[q[i] >> 4];   z = min(max((sum of s[i] * w[t][W][i]) >> 14, -2047), 2047) + 2048
    p = SQ[z];  j = z >> 7;  f = z & 127
    o = (p + ((map[t][A][j] * (128 - f) + map[t][A][j+1] * f) >> 7)) >> 1,  limited to 16..65520
    y = decode(o);  T = 65535 if y = 1, else 0
    map[t][A][j + (f > 63)] += (T - itself) >> 6
    w[t][W][i] += (2 s[i] * ((T - p) >> 1) + 2^15) >> 16,  limited to -32768..32767
    q[i] += (T - q[i]) >> r[t][i],   r[0] = 4,7,5,5,4,5   r[1] = 6,5,5,5,5,6

Initially every counter is 32768, every weight 4915, and map[t][A][j] = SQ[min(128 j, 4095)] for j = 0..32.

**Run.** v1, v2, v3 are the bytes of the latest runs, k1, k2 the levels of the latest two, S[v] and S2[v] the levels of the latest two runs of byte v; all 0 at first.

*Byte v*, bits b = 0..7 from the highest; n is 1 followed by the bits so far. Kind 0, W = 8 k1 + 64 (v1 = v3) + b, A = n, counters

    a0[n], a1[n], a2[v1][n], a3[v2][n], a4[h][g], a5[k1][k2][n]
    b < 4:   h = H(1), g = n;     b >= 4:  h = H(16 + high nibble of v),  g = 2^(b-4) + n mod 2^(b-4)
    H(u) = (((v1 << 13 | v2 << 5 | u) * 0x9E3779B1) mod 2^32) >> 16

*Length.* Let u = 0. Decide with length(u); while the outcome is 1, add 1 to u and decide again; u = 24 is CORRUPT. Then R = 1, and u more bits, each appended to R (R = 2R + bit): the
first with length(24 + 4 min(u, 7)), the second with length(24 + 4 min(u, 7) + 1 + R mod 2), the others with decode(32768). The run has R bytes; it MUST NOT pass N.

length(i) is a decision of kind 1 with W = 1024 + 64 S[v] + i, A = 64 S[v] + i, i' = min(i, 15), and the counters

    b0[v][i], b1[k1][4 (v2 = v) + (v3 = v)][i], b2[v][S[v]][i], b3[v][v1][i'], b4[S[v]][S2[v]][k1][i], b5[v2][v][i']

Then S2[v] = S[v]; k2 = k1; k1 = S[v] = level(R); v3 = v2; v2 = v1; v1 = v. level(R) is 0, 1, 2, 3, 4, 5, 6, 7 for R up to 1, 2, 4, 8, 16, 64, 1024 and beyond.

## 10. Word codes (type 6)

A WORDS block begins *coded text*, which lasts until the next block with RESET. Its payload is an LZA payload (section 8, raw_len <= 2^20) with an empty history. The bytes it decodes to are the
dictionary. They are no content, but the history of the blocks that follow begins with them.

In coded text raw_len, distances and history count coded bytes, from the first byte of the dictionary on; so does the offset q of section 8. Only types 0, 1 and 4 may follow, with raw_len <= 2^20.
All raw_len since the WORDS block, its own included, MUST NOT add up to more than W, nor to more than `size` if SIZE is present.

    dictionary:  K        1 byte    >= 3
                 one      1 byte    <= C = K - 2
                 values   K bytes   strictly ascending
                 words    each 1 to 40 bytes other than 0x0A, then 0x0A

values[0] is the escape E, values[1] the capital mark U, the other C are code values with the digits 0 to C-1. There MUST NOT be more than one + (C - one) * C words. They are numbered from 0.

Each block of coded text is expanded by itself; its content is the concatenation of what its items stand for:

| item | stands for |
|---|---|
| a code value with digit e < one | word e |
| a code value with digit e >= one, then a code value with digit g | word one + (e - one) * C + g |
| U before one of these two | the same with bit 5 (0x20) of the first byte of the word inverted |
| E, then any byte | that byte |
| any other byte | itself |

One space (0x20) is written between two adjacent items if the first is a word and the second a word or a *letter*, or the first is a letter and the second a word. A letter is an item of the
last two kinds whose byte is A-Z, a-z or above 0x7F. U counts as part of its word.

CORRUPT: a word number that does not exist; a block that ends inside an item; a second digit that is no code value; U before anything but a code value; a block that stands for more than 2^22 bytes.

## 11. Test-vector convention

`tests/conformance/vectors/NAME.hex` holds a whole frame in hex (whitespace ignored, `#` starts a comment).
`NAME.out` holds the expected content in the same notation, or `NAME.err` holds one error name from
section 5. Vectors are written by hand or by an independent tool and reviewed, never regenerated to
make a failing test pass.
