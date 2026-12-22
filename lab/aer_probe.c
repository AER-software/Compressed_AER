/* compressed-aer research probe 02. C17 + libzstd.
   Experimental only, no archive integrity or compatibility promise.
   cc -std=c17 -O2 -Wall -Wextra -Wpedantic aer_probe.c -lzstd -o probe
   ./probe bench < file        ./probe pack < file > frame
   ./probe unpack < frame > recovered
   ./probe logs | ./probe bench     ./probe random | ./probe bench
   Binary standard streams assumed (POSIX). Never overwrite originals. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

#define LIMIT ((size_t)4194304)
#define LEVEL 19
enum { RAW, PLAIN, DIGITS, TWO, FOUR, EIGHT, COLUMNS, DELTAS, MODES };
static const char *names[] = {"raw","plain","digits","stride2","stride4","stride8","columns","deltas"};
static void fail(const char *s) { fprintf(stderr, "%s\n", s); exit(1); }
static unsigned char *buf(size_t n) {
    unsigned char *p=malloc(n);
    if (!p) fail("allocation failed");
    return p;
}
static void emit(const unsigned char *p,size_t n) {
    if (fwrite(p,1,n,stdout)!=n || fflush(stdout)) fail("write error");
}
static int digit(unsigned char c) { return c>='0' && c<='9'; }

/* COLUMNS groups ASCII digits by zero-based digit ordinal within each
   LF-delimited line, saturating at slot 63. Keep all other bytes exact.
   Positions of zeros in the skeleton specify the lane sizes. */
static size_t column_offsets(const unsigned char *x, size_t n, size_t pos[64]) {
    size_t col=0,count=0;
    for (size_t i=0;i<n;i++) {
        if (x[i]=='\n') col=0;
        if (digit(x[i])) { pos[col]++; if (col<63) col++; }
    }
    for (size_t j=0;j<64;j++) {
        size_t len=pos[j]; pos[j]=n+count; count+=len;
    }
    return count;
}
/* DIGITS: one skeleton byte per input byte, followed by all ASCII digit
   bytes in reverse order. A literal ASCII zero is itself a digit. */
static size_t transform(unsigned m, const unsigned char *x, size_t n,
                        unsigned char *y) {
    if (m==PLAIN) { memcpy(y,x,n); return n; }
    if (m==COLUMNS || m==DELTAS) {
        /* DELTAS stores (current digit - previous digit) modulo 10.
           Each ordinal lane has its own predictor across line breaks. */
        unsigned prev[64]={0};
        size_t pos[64]={0},col=0;
        size_t count=column_offsets(x,n,pos);
        for (size_t i=0;i<n;i++) {
            y[i]=x[i];
            if (x[i]=='\n') col=0;
            if (digit(x[i])) {
                unsigned value=x[i]-'0';
                unsigned code=(m==DELTAS)? (value+10u-prev[col])%10u : value;
                y[i]='0'; y[pos[col]++]=(unsigned char)('0'+code);
                prev[col]=value;
                if (col<63) col++;
            }
        }
        return n+count;
    }
    if (m==DIGITS) {
        size_t k=n;
        for (size_t i=n;i>0;) {
            --i;
            y[i]=digit(x[i])?'0':x[i];
            if (digit(x[i])) y[k++]=x[i];
        }
        return k;
    }
    const size_t stride=(size_t)2 << (m-TWO);
    size_t k=0;
    for (size_t j=0;j<stride;j++)
        for (size_t i=j;i<n;i+=stride) y[k++]=x[i];
    return k;
}
static size_t inverse(unsigned m,const unsigned char *y,size_t n,
                      unsigned char *x) {
    if (m==COLUMNS || m==DELTAS) {
        /* DELTAS stores (current digit - previous digit) modulo 10.
           Each ordinal lane has its own predictor across line breaks. */
        unsigned prev[64]={0};
        size_t end=n, k=0;
        while (k<end) {
            if (k==LIMIT) fail("size limit");
            unsigned char c=y[k++];
            if (c=='0') {
                if (k>=end) fail("truncated columns");
                --end;
            } else if (digit(c)) fail("bad column marker");
        }
        size_t pos[64]={0},col=0;
        if (column_offsets(y,k,pos)!=n-k) fail("invalid counts");
        for (size_t i=0;i<k;i++) {
            x[i]=y[i];
            if (y[i]=='\n') col=0;
            if (y[i]=='0') {
                if (pos[col]>=n || !digit(y[pos[col]])) fail("bad column digit");
                unsigned code=y[pos[col]++]-'0';
                unsigned value=(m==DELTAS)? (code+prev[col])%10u : code;
                x[i]=(unsigned char)('0'+value);
                prev[col]=value;
                if (col<63) col++;
            }
        }
        return k;
    }
    if (m==DIGITS) {
        size_t left=0,right=n;
        while (left<right) {
            if (left==LIMIT) fail("decoded size limit");
            unsigned char c=y[left];
            if (c=='0') {
                if (right-left<2 || !digit(y[right-1])) fail("invalid digit lane");
                c=y[--right];
            } else if (digit(c)) fail("invalid skeleton");
            x[left++]=c;
        }
        return left;
    }
    if (n>LIMIT) fail("decoded size limit");
    if (m==PLAIN || m==RAW) { memcpy(x,y,n); return n; }
    const size_t stride=(size_t)2 << (m-TWO);
    size_t k=0;
    for (size_t j=0;j<stride;j++)
        for (size_t i=j;i<n;i+=stride) x[i]=y[k++];
    return k;
}
static size_t decode(const unsigned char *f,size_t n,unsigned char *tmp,
                     unsigned char *out) {
    if (!n || f[0]>=MODES) fail("missing or invalid mode");
    if (f[0]==RAW) return inverse(RAW,f+1,n-1,out);
    size_t size=ZSTD_findFrameCompressedSize(f+1,n-1);
    if (ZSTD_isError(size) || size!=n-1) fail("bad frame");
    unsigned long long exp=ZSTD_getFrameContentSize(f+1,size);
    if (exp>2*LIMIT) fail("invalid or unbounded size");
    size_t len=ZSTD_decompress(tmp,2*LIMIT,f+1,size);
    if (ZSTD_isError(len) || len!=exp) fail("decompression error");
    return inverse(f[0],tmp,len,out);
}
static uint32_t step(uint32_t *s) {
    *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s;
}
static void fixture(int logs) {
    uint32_t s=0x81d7432u;
    if (logs) {
        for (unsigned i=0;i<10000;i++) {
            unsigned h=step(&s)%12, ms=step(&s)%100000;
            printf("time=%010u host=node-%02u task=compile file=src/part%04u.c ms=%05u result=%s\n",
                   1700000000u+i,h,i%300,ms,i%89?"ok":"failed");
        }
    } else for (unsigned i=0;i<262144;i++) putchar((int)(step(&s)&255u));
    if (fflush(stdout) || ferror(stdout)) fail("fixture write failed");
}
int main(int argc,char **argv) {
    if (argc!=2) fail("usage: probe bench|pack|unpack|logs|random");
    if (!strcmp(argv[1],"logs")) { fixture(1); return 0; }
    if (!strcmp(argv[1],"random")) { fixture(0); return 0; }
    int unpack=!strcmp(argv[1],"unpack"), bench=!strcmp(argv[1],"bench");
    if (!unpack && !bench && strcmp(argv[1],"pack")) fail("unknown operation");
    unsigned char *x=buf(LIMIT+2), *tmp=buf(2*LIMIT), *out=buf(LIMIT);
    size_t n=fread(x,1,LIMIT+2,stdin);
    if (ferror(stdin) || n>LIMIT+(size_t)unpack) fail("read error or size limit");
    if (unpack) {
        size_t len=decode(x,n,tmp,out);
        emit(out,len);
    } else {
        const size_t cap=ZSTD_compressBound(2*LIMIT);
        unsigned char *trial=buf(cap+1), *best=buf(n+1);
        size_t sizes[MODES]={0}, cost=n+1;
        best[0]=RAW; memcpy(best+1,x,n); sizes[RAW]=n;
        for (unsigned m=PLAIN;m<MODES;m++) {
            size_t t=transform(m,x,n,tmp);
            trial[0]=(unsigned char)m;
            size_t z=ZSTD_compress(trial+1,cap,tmp,t,LEVEL);
            if (ZSTD_isError(z)) fail(ZSTD_getErrorName(z));
            if (decode(trial,z+1,tmp,out)!=n || memcmp(x,out,n)) fail("candidate mismatch");
            sizes[m]=z;
            if (z+1<cost) { cost=z+1; memcpy(best,trial,cost); }
        }
        if (decode(best,cost,tmp,out)!=n || memcmp(x,out,n)) fail("selected mismatch");
        if (bench) {
            printf("%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%s,%s\n",n,sizes[PLAIN],sizes[DIGITS],
                   sizes[TWO],sizes[FOUR],sizes[EIGHT],sizes[COLUMNS],sizes[DELTAS],cost,names[best[0]],ZSTD_versionString());
            if (fflush(stdout) || ferror(stdout)) fail("report write error");
        } else emit(best,cost);
        free(trial); free(best);
    }
    free(out); free(tmp); free(x); return 0;
}
