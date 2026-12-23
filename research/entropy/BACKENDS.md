# Entropy backends compared

Two families: **(A)** the LZ block's four streams (LIT, LL, ML, OF) with a static coder, either canonical Huffman as shipped in FORMAT.md
section 3 or rANS of order 0 or 1; **(B)** the CM block, which has no streams. Tool: `research/entropy/backends.c`; `-t` runs its
self-test. Same LZ parse for every coder of family A: level 9, one block per file, window 8 MiB. CM: model 1,
threshold 242. Files: the 8-file set of ABLATION.md.

## Result

Complete payload bytes, including extra bits for family A:

| file | LZ + Huffman | LZ + rANS o0 | LZ + rANS o1 | CM |
|---|--:|--:|--:|--:|
| apache.log | 182,667 | 181,539 | 183,429 | 76,362 |
| express.tar | 143,453 | 142,465 | 160,785 | 99,125 |
| ghe-a.jsonl | 108,428 | 107,910 | 123,646 | 79,777 |
| jq.patch | 183,226 | 182,107 | 196,930 | 139,120 |
| linux.log | 129,569 | 128,421 | 128,261 | 61,338 |
| lua.tar | 419,427 | 412,644 | 435,983 | 308,122 |
| requests.log | 179,946 | 178,898 | 199,846 | 136,770 |
| swesmith-a.jsonl | 90,484 | 90,278 | 109,329 | 65,550 |
| **total** | **1,437,200** | **1,424,262** | **1,538,209** | **966,164** |
| against Huffman | | -0.9% | +7.0% | -32.8% |

**Keep Huffman for LZ blocks and CM for the archive class; do not add rANS.** Three quarters of the rANS gain is in the LL stream
(9.7% of that stream), whose short codes lose most by being rounded to whole bits. Order 1 saves payload bits but its tables cost
more. Adaptive or clustered tables could recover part of that, but not the gap to CM. No BWT backend was built:
the BWT coders measured on train (bzip3 5,432,700, bsc 5,672,622) are 32-38% larger than CM model 1 (4,108,143).

Decode time of rANS was not measured, since the size result already decides against it.

## Accounting

For every stream: emitted bytes = model (tables, mode bytes, lengths) + ideal bits (-sum log2 q under the *transmitted*
model) + coder loss. Totals over 32 streams, without extra bits:

| coder | model | ideal | loss | emitted |
|---|--:|--:|--:|--:|
| Huffman | 1,239 | 971,640 | 14 | 972,893 |
| rANS o0 | 4,749 | 955,096 | 111 | 959,956 |
| rANS o1 | 190,622 | 883,169 | 112 | 1,073,903 |

The empirical order-0 entropy of the streams is 954,407 bytes, so rounding frequencies to 12 bits costs 0.07%. Our Huffman total
is 6 bytes per file below what `aer_lz_encode` really writes: the nseq and nlit varints, which are not part of any stream.

CM payload = 2 bytes (cfg, thr) + ideal + loss. The ideal value sums -log2 of the 16-bit probability of each coded decision:

| file | payload | header | ideal | loss |
|---|--:|--:|--:|--:|
| apache.log | 76362 | 2 | 76359.2 | 0.8 |
| express.tar | 99125 | 2 | 99123.1 | -0.1 |
| ghe-a.jsonl | 79777 | 2 | 79774.5 | 0.5 |
| jq.patch | 139120 | 2 | 139117.5 | 0.5 |
| linux.log | 61338 | 2 | 61335.6 | 0.4 |
| lua.tar | 308122 | 2 | 308119.9 | 0.1 |
| requests.log | 136770 | 2 | 136768.0 | -0.0 |
| swesmith-a.jsonl | 65550 | 2 | 65547.7 | 0.3 |

CM transmits no model, so it has no model bytes; its learning cost is inside the ideal value. The loss is below one byte because the final tail
is the shortest that identifies the interval. It can be slightly negative, as the payload's length also carries information.

## Definitions and corner cases

| | Huffman (shipped) | rANS | CM coder |
|---|---|---|---|
| probability precision | 2^-len, len <= 12 | 12 bits | 16 bits, 1..65535 |
| normalisation | length-limited, complete code | round, minimum 1; surplus taken where it costs fewest bits; deficit given to the largest count | none needed |
| state | bit buffer | 32 bits in [2^23, 2^31), byte refill | 32-bit interval, byte refill |
| final state | zero padding, < 8 bits | encoder starts at 2^23, decoder must end there; 4-byte state in the stream | shortest tail; decoder requires exactly it |
| empty input | no bytes | order byte only | cfg, thr |
| one distinct symbol | mode 1, 2 bytes | frequency 4096, 0 bits per symbol | learned |
| all 256 symbols | yes | yes | yes |

**Decoder bounds.** rANS: each table entry is checked for order, range and sum = 4096, so all lookups are in
range; the work is n symbols plus tables. Refill reads at most 2 bytes per symbol and stops at the end of the input. CM: at most 9 coder calls
per byte, bytes past the end read as 0 and are counted, and every table index is a masked or bounded value (FORMAT.md 6.10).

**Corruption.** The rANS decoder alone missed 71 of 1200 random byte changes. CM accepts exactly one payload per
content, yet a changed payload can still be the valid coding of other content. Neither replaces the frame checksum.

## Per stream

| file | stream | symbols | H0 bytes | Huffman = model + bits + loss | rANS o0 = model + bits + loss | rANS o1 = model + bits + loss |
|---|---|--:|--:|--:|--:|--:|
| apache.log | LIT | 97531 | 44835 | 45612 = 47 + 45564 + 0.5 | 45116 = 170 + 44942 + 3.6 | 44587 = 2673 + 41910 + 3.8 |
| apache.log | LL | 59970 | 17700 | 18086 = 17 + 18069 + 0.4 | 17760 = 48 + 17709 + 3.4 | 17366 = 829 + 16533 + 3.9 |
| apache.log | ML | 59970 | 30888 | 31156 = 28 + 31128 + 0.5 | 30999 = 104 + 30892 + 3.5 | 30111 = 3304 + 26803 + 3.9 |
| apache.log | OF | 59970 | 33035 | 33379 = 38 + 33340 + 0.6 | 33230 = 174 + 33053 + 3.4 | 36931 = 7320 + 29608 + 3.4 |
| express.tar | LIT | 26942 | 19680 | 19907 = 93 + 19813 + 0.9 | 20010 = 301 + 19706 + 3.2 | 26872 = 10606 + 16262 + 3.6 |
| express.tar | LL | 46422 | 7796 | 8904 = 14 + 8889 + 0.8 | 7855 = 53 + 7799 + 3.3 | 8306 = 856 + 7447 + 3.4 |
| express.tar | ML | 46422 | 26450 | 26614 = 35 + 26578 + 0.5 | 26590 = 132 + 26454 + 3.7 | 28935 = 4349 + 24582 + 3.7 |
| express.tar | OF | 46422 | 34552 | 34753 = 37 + 34715 + 0.9 | 34735 = 175 + 34557 + 3.3 | 43397 = 10819 + 32575 + 3.1 |
| ghe-a.jsonl | LIT | 60366 | 38844 | 39295 = 70 + 39225 + 0.2 | 39275 = 374 + 38897 + 3.8 | 45759 = 11402 + 34353 + 3.6 |
| ghe-a.jsonl | LL | 27141 | 5983 | 6543 = 17 + 6525 + 0.6 | 6043 = 55 + 5985 + 3.1 | 6717 = 999 + 5715 + 3.3 |
| ghe-a.jsonl | ML | 27141 | 14897 | 15028 = 31 + 14997 + 0.1 | 15021 = 115 + 14903 + 3.2 | 16026 = 2645 + 13377 + 4.0 |
| ghe-a.jsonl | OF | 27141 | 19373 | 19534 = 42 + 19492 + 0.0 | 19544 = 167 + 19374 + 3.2 | 27117 = 9568 + 17545 + 3.6 |
| jq.patch | LIT | 89859 | 56701 | 57466 = 84 + 57382 + 0.2 | 57082 = 276 + 56802 + 3.8 | 61401 = 11390 + 50007 + 3.6 |
| jq.patch | LL | 52392 | 10765 | 11356 = 17 + 11339 + 0.1 | 10830 = 57 + 10769 + 3.6 | 10874 = 958 + 9913 + 3.2 |
| jq.patch | ML | 52392 | 27833 | 28105 = 24 + 28080 + 0.5 | 27936 = 93 + 27839 + 3.6 | 29121 = 2602 + 26516 + 3.4 |
| jq.patch | OF | 52392 | 37743 | 37953 = 38 + 37915 + 0.2 | 37913 = 165 + 37744 + 3.6 | 47188 = 11455 + 35729 + 3.6 |
| linux.log | LIT | 84032 | 42317 | 42936 = 53 + 42882 + 0.6 | 42592 = 205 + 42383 + 3.6 | 44210 = 5714 + 38492 + 3.7 |
| linux.log | LL | 51937 | 14905 | 15464 = 15 + 15449 + 0.2 | 14972 = 58 + 14910 + 3.6 | 14752 = 974 + 13774 + 3.5 |
| linux.log | ML | 51937 | 24296 | 24515 = 25 + 24489 + 0.9 | 24389 = 83 + 24302 + 3.8 | 19386 = 2155 + 17227 + 4.0 |
| linux.log | OF | 51937 | 17964 | 18335 = 42 + 18293 + 0.0 | 18149 = 175 + 17970 + 3.9 | 21594 = 6590 + 15001 + 3.2 |
| lua.tar | LIT | 51803 | 38865 | 39222 = 96 + 39125 + 0.6 | 39246 = 308 + 38935 + 3.0 | 49064 = 14151 + 34910 + 3.2 |
| lua.tar | LL | 147583 | 18931 | 24723 = 17 + 24706 + 0.1 | 19027 = 57 + 18967 + 3.3 | 19627 = 820 + 18803 + 3.8 |
| lua.tar | ML | 147583 | 73727 | 74607 = 28 + 74578 + 0.9 | 73863 = 94 + 73766 + 3.2 | 75709 = 2542 + 73163 + 3.5 |
| lua.tar | OF | 147583 | 112361 | 112901 = 30 + 112871 + 0.2 | 112534 = 168 + 112362 + 3.8 | 123609 = 12909 + 110697 + 3.2 |
| requests.log | LIT | 67181 | 50489 | 50861 = 85 + 50776 + 0.4 | 50847 = 279 + 50565 + 3.2 | 59526 = 14066 + 45456 + 4.0 |
| requests.log | LL | 49644 | 9140 | 10145 = 24 + 10121 + 0.4 | 9226 = 71 + 9152 + 3.2 | 9944 = 1042 + 8899 + 3.2 |
| requests.log | ML | 49644 | 26691 | 26854 = 25 + 26829 + 0.4 | 26805 = 100 + 26702 + 3.1 | 28679 = 2696 + 25980 + 3.1 |
| requests.log | OF | 49644 | 36816 | 37051 = 36 + 37015 + 0.2 | 36985 = 164 + 36817 + 3.9 | 46662 = 11172 + 35487 + 3.2 |
| swesmith-a.jsonl | LIT | 23125 | 17066 | 17183 = 50 + 17132 + 0.8 | 17275 = 204 + 17068 + 3.1 | 25232 = 10524 + 14705 + 3.5 |
| swesmith-a.jsonl | LL | 29829 | 5758 | 6150 = 17 + 6132 + 0.8 | 5818 = 53 + 5761 + 4.0 | 6340 = 735 + 5602 + 3.3 |
| swesmith-a.jsonl | ML | 29829 | 16574 | 16704 = 29 + 16675 + 0.1 | 16693 = 112 + 16577 + 3.8 | 18747 = 2967 + 15777 + 3.2 |
| swesmith-a.jsonl | OF | 29829 | 21432 | 21551 = 35 + 21516 + 0.2 | 21596 = 159 + 21434 + 3.4 | 30114 = 9790 + 20321 + 3.3 |
