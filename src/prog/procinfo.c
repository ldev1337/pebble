#include "ulib.h"
int main(int argc,char **argv){
    (void)argc;(void)argv;char cwd[128];
    printf("pid=%d ppid=%d cwd=%s\n",getpid(),getppid(),getcwd(cwd,sizeof cwd)?cwd:"?");
    for(int i=0;i<3;i++)printf("fd%d: %s\n",i,isatty(i)==1?"tty":isatty(i)==0?"not a tty":"closed");
    return 0;
}
