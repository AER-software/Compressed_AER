/* Text with its frequent words as codes of one or two bytes (block type 6, FORMAT.md section 10). */
#ifndef AER_WORDS_H
#define AER_WORDS_H
#include "internal.h"

enum { WORD_MAX = 40, WORDS_MAX = 1 << 16, WORDS_TEXT = 1 << 22 };    /* letters, words, bytes one block stands for */

/* ---- decoder ---- */
typedef struct { uint8_t w[WORD_MAX + 8]; } word_slot;
typedef struct {
    uint32_t count, one, wide;          /* words; codes of one byte; values of a second byte */
    uint8_t kind[256], index[256];
    uint8_t len[WORDS_MAX];
    word_slot slot[WORDS_MAX];
} word_book;
/* Reads the dictionary d[0..n); 0 if it is damaged. */
int words_open(word_book *b, const uint8_t *d, size_t n);
/* Expands a whole block; out has room for WORDS_TEXT + 64 bytes. Returns the length, SIZE_MAX if the block is damaged. */
size_t words_expand(const word_book *b, const uint8_t *y, size_t n, uint8_t *out);

/* ---- encoder ---- */
typedef struct {
    uint8_t *y;                         /* dictionary, then the coded text */
    uint32_t n, blocks, *cut;           /* length of y; block j is y[cut[j]..cut[j + 1]), block 0 the dictionary */
} coded_text;
/* 1: done, 0: x is not worth it, -1: no memory. The result does not depend on the number of threads. */
int words_encode(const aer_allocator *a, int threads, const uint8_t *x, uint32_t n, coded_text *t);
void words_free(const aer_allocator *a, coded_text *t);
size_t words_encode_memory(uint32_t n, int threads);     /* at most, while it runs */
size_t words_text_memory(uint32_t n);                    /* at most, afterwards */
#endif
