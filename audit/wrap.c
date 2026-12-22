/* Writes MIB MiB to stdout: a 1 MiB text-like period with a few changes per copy, cheap to code but alive when the
   32-bit positions of the CM block wrap at 4 GiB. usage: wrap MIB | aerc pack ... */
#include <stdio.h>
#include <stdlib.h>
#include "gen.h"
int main(int argc, char **argv) {
    static uint8_t x[1 << 20];
    generate(x, sizeof x, 1 << 16);
    for (long i = argc > 1 ? atol(argv[1]) : 1; i > 0; i--) {
        if (fwrite(x, 1, sizeof x, stdout) != sizeof x) return 1;
        for (int k = 0; k < 8; k++) x[rnd(sizeof x)] = (uint8_t)rnd(256);
    }
    return 0;
}
