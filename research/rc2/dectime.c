/* dectime RUNS OUTFILE AERC DIR < names: median wall seconds of alternating decodes of DIR/name.gz (gzip), DIR/name.a and DIR/name.b (aerc);
   the output is a new file each time, as in bench.c. At most 64 runs. */
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
extern char **environ;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static int cmp(const void*a,const void*b){double x=*(double*)a,y=*(double*)b;return(x>y)-(x<y);}
int main(int c,char**v){if(c!=5||atoi(v[1])<1||atoi(v[1])>64)return 64;int R=atoi(v[1]);const char*out=v[2],*aerc=v[3],*dir=v[4];char n[256];double sum[3]={0};
 while(scanf("%255s",n)==1){double t[3][64];
  for(int r=-1;r<R;r++)for(int q=0;q<3;q++){int k=(q+r+3)%3;char in[1024];snprintf(in,sizeof in,"%s/%s.%s",dir,n,k==0?"gz":k==1?"a":"b");
   char*g[]={"gzip","-dc",0},*a[]={(char*)aerc,"unpack",0};unlink(out);
   posix_spawn_file_actions_t f;posix_spawn_file_actions_init(&f);posix_spawn_file_actions_addopen(&f,0,in,O_RDONLY,0);posix_spawn_file_actions_addopen(&f,1,out,O_WRONLY|O_CREAT|O_TRUNC,0600);
   pid_t p;double s=now();if(posix_spawnp(&p,k?aerc:"gzip",&f,0,k?a:g,environ))return 1;int st;waitpid(p,&st,0);double e=now()-s;if(st)return 2;if(r>=0)t[k][r]=e;posix_spawn_file_actions_destroy(&f);}
  printf("%s",n);for(int k=0;k<3;k++){qsort(t[k],R,sizeof(double),cmp);sum[k]+=t[k][R/2];printf(" %.5f",t[k][R/2]);}puts("");}
 printf("SUM %.4f %.4f %.4f\n",sum[0],sum[1],sum[2]);}
