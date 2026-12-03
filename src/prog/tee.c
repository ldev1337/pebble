#include "ulib.h"
static int put(int fd,const char *b,size_t n){while(n){long r=write(fd,b,n);if(r<=0)return r<0?(int)r:E_IO;b+=r;n-=r;}return 0;}
int main(int argc,char **argv){
    if(argc<2||argc>14){puts("usage: tee FILE...\n");return 2;}
    int f[13],nf=0;for(int i=1;i<argc;i++){f[nf]=open(argv[i],O_WRONLY|O_CREAT|O_TRUNC);if(f[nf]<0){printf("tee: %s: %s\n",argv[i],strerror(f[nf]));while(nf)close(f[--nf]);return 1;}nf++;}
    char b[512];long n;int err=0;while((n=read(0,b,sizeof b))>0){if(put(1,b,n)){err=1;break;}for(int i=0;i<nf;i++)if(put(f[i],b,n)){printf("tee: write: %s\n",strerror(E_IO));err=1;break;}if(err)break;}
    if(n<0)err=1;for(int i=0;i<nf;i++)if(close(f[i]))err=1;return err;
}
