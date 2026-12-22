# .aer format, draft 0.3 (contract C-0.3)

Experimental. Sections 1-5 are the contract for workers C and D. Section 6 is reserved for the
context-mixing block and is filled in before the freeze. Any change bumps the draft number here.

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
CHECKSUM. Every other violation in this document is CORRUPT. When input has several faults, including being
truncated, a decoder may report any one of them; a proper prefix of a valid frame is always TRUNCATED.
OUTPUT_LIMIT and MEMORY_LIMIT are checked from declared lengths before allocating or writing.
In stream mode bytes already delivered are unverified until the trailer has been checked.

## 6. CM payload (type 3)

Reserved. Decoders of draft 0.3 reject type 3 as UNSUPPORTED.

## 7. Test-vector convention

`tests/conformance/vectors/NAME.hex` holds a whole frame in hex (whitespace ignored, `#` starts a comment).
`NAME.out` holds the expected content in the same notation, or `NAME.err` holds one error name from
section 5. Vectors are written by hand or by an independent tool and reviewed, never regenerated to
make a failing test pass.
