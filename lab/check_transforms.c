/* Compile separately from aer_probe.c. Reuse its static pure transforms. */
#define main probe_entry
#include "aer_probe.c"
#undef main
int main(void) {
    const unsigned char alphabet[]={0,'0','9','A','\n',255};
    unsigned char x[8]={0}, y[16]={0}, z[8]={0};
    unsigned cases=0, power=1;
    for (size_t len=0;len<=8;len++,power*=6) {
        for (unsigned i=0;i<power;i++) {
            unsigned q=i;
            for (size_t j=0;j<len;j++) { x[j]=alphabet[q%6]; q/=6; }
            for (unsigned m=PLAIN;m<MODES;m++) {
                size_t n=transform(m,x,len,y);
                if (n>2*len || inverse(m,y,n,z)!=len || memcmp(x,z,len))
                    fail("inverse failed");
            }
            cases++;
        }
    }
    printf("%u strings, %u transforms each, %u checks passed\n",
           cases,MODES-1,cases*(MODES-1));
    return 0;
}
