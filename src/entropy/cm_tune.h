/* Tunables; override with -DNAME=value. */
#ifndef B0
#define B0 40
#endif
#ifndef B1
#define B1 24
#endif
#ifndef B2
#define B2 9
#endif
#ifndef B3
#define B3 6
#endif
#ifndef B4
#define B4 5
#endif
#ifndef B5
#define B5 5
#endif
#ifndef DISC
#define DISC 12
#endif
#ifndef HBITS
#define HBITS 0
#endif
#ifndef W0A
#define W0A 256
#endif
#ifndef W0M
#define W0M 256
#endif
#ifndef LR1
#define LR1 7
#endif
#ifndef LR2
#define LR2 2
#endif
#ifndef LRF
#define LRF 6
#endif
#ifndef APR
#define APR 6
#endif
#ifndef ML1
#define ML1 6
#endif
#ifndef MSW
#define MSW 16
#endif
#ifndef RECOV
#define RECOV 8
#endif
#ifndef LSH
#define LSH 2
#endif
#ifndef LTOL
#define LTOL 2
#endif
#ifndef VMAX
#define VMAX 64
#endif
#ifndef A2
#define A2 1
#endif
#ifndef LRX
#define LRX 8
#endif
#ifndef LRS
#define LRS 12
#endif
#ifndef SMR
#define SMR 7
#endif
#ifndef FLIM
#define FLIM 127
#endif
#ifndef FX
#define FX 31
#endif
#ifndef FTB
#define FTB 18
#endif
#ifndef MF
#define MF 7
#endif
#ifndef S0
#define S0 0
#endif
#ifndef S1
#define S1 1
#endif
#ifndef S2
#define S2 2
#endif
#ifndef S3
#define S3 3
#endif
/* Context sets per model. The count plus 4 is a multiple of 8. */
#ifndef WAYS
#define WAYS 4
#endif
#ifndef O0R
#define O0R 6
#endif
#ifndef PAIR
#define PAIR 0xfff8f8
#endif
#ifndef DEEP
#define DEEP 512
#endif
#ifndef DC
#define DC 1
#endif
#ifndef DL
#define DL 1023
#endif
#ifndef FR1
#define FR1 6
#endif
#ifndef FR2
#define FR2 4
#endif
#ifndef FXI
#define FXI 0xF000
#endif
#ifndef ABL_NOLONG
#define ABL_NOLONG 0
#endif
#ifndef ABL_NOSSE
#define ABL_NOSSE 0
#endif
#ifndef ABL_CTX
#define ABL_CTX 99
#endif
#ifndef CTX0
#define CTX0 0x84a
#endif
#ifndef CTX1
#define CTX1 0x8088ce
#endif
#ifndef CTX2
#define CTX2 0x808bef
#endif
#ifndef CTX3
#define CTX3 0xa7fbff
#endif
/* Decode cost in cycles per mixed byte of each model and per flagged byte, for aer_cm_choose only. */
#ifndef FC
#define FC 60
#define MC0 1900
#define MC1 2050
#define MC2 2600
#define MC3 3400
#endif
#ifndef TMIN
#define TMIN 160
#define TMAX 250
#endif
