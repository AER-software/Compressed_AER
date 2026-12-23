/* Context-mixing block codec (block type 3). Same calling rules as aer_lz_* in internal.h, except that
   the decoder needs the state object too. Normative description: FORMAT.md section 6. */
#ifndef AER_CM_H
#define AER_CM_H
#include "internal.h"

typedef struct aer_cm aer_cm;

/* cfg is the first payload byte: bits 0..3 = table size code 0..11, bits 4..5 = model 0..3, bits 6..7 = 0.
   Heap bytes it needs, 0 if cfg is invalid. Models cost more decode time in rising order. */
size_t aer_cm_memory(unsigned cfg);
/* Smallest useful size code for n bytes of content. */
unsigned aer_cm_size_code(uint64_t n);
aer_cm *aer_cm_new(const aer_allocator *a, unsigned cfg);   /* NULL = no memory or bad cfg */
void aer_cm_free(aer_cm *z);
void aer_cm_reset(aer_cm *z);
void aer_cm_slide(aer_cm *z, uint32_t delta);
void aer_cm_copy(aer_cm *to, const aer_cm *from);           /* same size code; takes over the whole state */

/* Encoder choice for the next block: match flags are used where the hit probability is >= thr/256.
   0..255, default 242. Lower is faster and larger. */
void aer_cm_threshold(aer_cm *z, unsigned thr);

/* Planning. The match stage depends on neither model nor threshold, so one cheap pass (arguments as for
   encode) adds to a tally exactly how many bytes of that block every choice would send to the mixer. An object used
   only for probing can run ahead of the encoder. choose then takes the strongest model (or keeps
   *model if `fixed`) and highest threshold whose decode-cost estimate for the tally is within `cycles`; it
   returns 0 with the fastest choice if that exceeds it too. aer_cm_model applies the model and resets. */
typedef struct { uint64_t flagged, mixed, hist[256]; } aer_cm_tally;   /* hist: right predictions by probability / 256 */
void aer_cm_probe(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end, aer_cm_tally *add);
int aer_cm_choose(const aer_cm_tally *y, uint64_t cycles, int fixed, unsigned *model, unsigned *thr);
int aer_cm_model(aer_cm *z, unsigned model);
/* Bytes coded by flag alone and by the mixer since the last reset, and the decode-cost estimate for them. */
void aer_cm_counts(const aer_cm *z, uint64_t *flagged, uint64_t *mixed);
uint64_t aer_cm_cycles(const aer_cm *z);

/* After encode returns 0 the model is out of step with the decoder: the next block needs RESET. */
size_t aer_cm_encode(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                     uint8_t *dst, size_t cap);
/* The block's cfg must equal the one z was created with; the caller compares src[0] on RESET blocks and
   makes a new object if it differs. */
aer_status aer_cm_decode(aer_cm *z, const uint8_t *src, size_t n, uint8_t *base, uint32_t lo,
                         uint32_t start, uint32_t end);
#endif
