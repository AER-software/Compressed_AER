/* Context-mixing block codec (type 3). Owner: F. Same calling rules as aer_lz_* in internal.h. */
#ifndef AER_CM_H
#define AER_CM_H
#include "internal.h"

typedef struct aer_cm aer_cm;

/* cfg is the first payload byte: bits 0..3 = table size code, bits 4..5 = model, bits 6..7 = 0.
   Heap bytes for a configuration, 0 if cfg is invalid. */
size_t aer_cm_memory(unsigned cfg);
aer_cm *aer_cm_new(const aer_allocator *a, unsigned cfg);   /* NULL = no memory or bad cfg */
void aer_cm_free(aer_cm *z);
void aer_cm_reset(aer_cm *z);
void aer_cm_slide(aer_cm *z, uint32_t delta);
/* Flag bytes whose hit probability is >= thr/256 (0..255, default 242). Lower = faster and larger.
   May change before any block. */
void aer_cm_threshold(aer_cm *z, unsigned thr);
/* Bytes coded by a flag and by the full mixer since the last reset: the basis of a decode-cost estimate. */
void aer_cm_counts(const aer_cm *z, uint64_t *flagged, uint64_t *mixed);
/* Planning. The match stage does not depend on the model or the threshold, so one cheap pass (about 60 cycles
   a byte, history arguments as for encode) counts exactly how many bytes each choice would send to the mixer.
   choose picks the strongest model and highest threshold within `budget` decoder cycles per byte; it returns 0
   if even the fastest choice exceeds it. Then switch with aer_cm_model, which also resets. */
void aer_cm_probe(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end);
int aer_cm_choose(const aer_cm *z, unsigned budget, unsigned *model, unsigned *thr);
int aer_cm_model(aer_cm *z, unsigned model);
/* After encode returns 0 the model is out of step with the decoder: the next block needs RESET. */
size_t aer_cm_encode(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                     uint8_t *dst, size_t cap);
aer_status aer_cm_decode(aer_cm *z, const uint8_t *src, size_t n, uint8_t *base, uint32_t lo,
                         uint32_t start, uint32_t end);
#endif
