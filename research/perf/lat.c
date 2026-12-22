/* Latency of the operations on the per-bit dependency chain (arm64): each chain feeds itself. Cycles per round trip. */
#include <libproc.h>
#include <pthread/qos.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
static double cyc(void) { struct rusage_info_v6 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V6, (rusage_info_t *)&r); return (double)r.ri_cycles; }
static uint32_t mem[4096] __attribute__((aligned(128)));
#define N 1000000
#define T(name, body, div) do { double b = 1e30; for (int r = 0; r < 5; r++) { uint64_t n = N / 10; double t = cyc(); \
    __asm__ volatile("mov x9, %1\n mov x8, #0\n movi v0.2d, #0\n movi v1.2d, #0\n movi v2.2d, #0\n movi v3.2d, #0\n mov w10, #3\n 1: .rept 10\n" body "\n .endr\n subs %0, %0, #1\n b.ne 1b\n" \
    : "+r"(n) : "r"(mem) : "x8", "x9", "x10", "x11", "x12", "v0", "v1", "v2", "v3", "v4", "cc", "memory"); \
    t = (cyc() - t) / N; if (t < b) b = t; } printf("%-44s %5.2f\n", name, b / (div)); } while (0)
int main(void)
{
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    T("add", "add x8, x8, #0", 1);
    T("ldr w (pointer chase, reg offset)", "ldr w8, [x9, x8, lsl #2]", 1);
    T("ldrb w (reg offset)", "ldrb w8, [x9, x8]", 1);
    T("fmov x<-d + fmov d<-x", "fmov x8, d0\n fmov d0, x8", 1);
    T("umov w<-v.s[1] + fmov s<-w", "mov w8, v0.s[1]\n fmov s0, w8", 1);
    T("ldr s [gpr] + fmov w<-s", "ldr s0, [x9, x8, lsl #2]\n fmov w8, s0", 1);
    T("ld1 lane + fmov w<-s", "add x11, x9, x8\n ld1 {v0.s}[1], [x11]\n fmov w8, s0", 1);
    T("ld1 lane chain on v", "ld1 {v0.s}[1], [x9]", 1);
    T("uzp2", "uzp2 v0.8h, v0.8h, v1.8h", 1);
    T("smull", "smull v0.4s, v0.4h, v1.4h", 1);
    T("smlal through accumulator", "smlal v0.4s, v2.4h, v1.4h", 1);
    T("smlal through multiplicand", "smlal v3.4s, v0.4h, v1.4h\n mov v0.16b, v3.16b", 1);
    T("addp", "addp v0.4s, v0.4s, v0.4s", 1);
    T("addv", "addv s0, v0.4s", 1);
    T("sqshrn", "sqshrn v0.4h, v0.4s, #14", 1);
    T("smax", "smax v0.4h, v0.4h, v1.4h", 1);
    T("uminv", "uminv h0, v0.4h", 1);
    T("sqrdmulh", "sqrdmulh v0.8h, v0.8h, v1.8h", 1);
    T("str w -> ldr w same address", "str w8, [x9]\n ldr w8, [x9]", 1);
    T("strb -> ldrb same address", "strb w8, [x9]\n ldrb w8, [x9]", 1);
    T("strb -> ldr d covering it, + fmov", "strb w8, [x9]\n ldr d0, [x9]\n fmov x8, d0", 1);
    T("str q -> ldrb inside it, + fmov", "str q0, [x9]\n ldrb w8, [x9, #3]\n fmov d0, x8", 1);
    T("4 x str w -> ldr q, + fmov", "str w8, [x9]\n str w8, [x9,#4]\n str w8, [x9,#8]\n str w8, [x9,#12]\n ldr q0, [x9]\n fmov w8, s0", 1);
    T("stp q -> ldp q", "stp q0, q1, [x9]\n ldp q0, q1, [x9]", 1);
    T("umull+lsr", "umull x8, w8, w10\n lsr x8, x8, #16", 1);
    T("str x -> ldr x, address known late", "str x8, [x9, x8]\n ldr x8, [x9]", 1);
    return 0;
}
