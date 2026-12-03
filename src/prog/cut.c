#include "ulib.h"
int main(int argc,char **argv){
    char d='\t';int field=1;
    for(int i=1;i<argc;i++)if(argv[i][0]=='-'&&argv[i][1]=='d'&&argv[i][2])d=argv[i][2];else if(argv[i][0]=='-'&&argv[i][1]=='f'&&argv[i][2])field=atoi(argv[i]+2);else{puts("usage: cut [-dC] -fN\n");return 2;}
    if(field<1){puts("cut: field must be positive\n");return 2;}
    size_t n;char *b=readfd(0,&n);if(!b)return 1;
    for(size_t p=0;p<n;){size_t e=p;while(e<n&&b[e]!='\n')e++;size_t s=p;int f=1;
        while(s<e&&f<field)if(b[s++]==d)f++;
        if(f==field){size_t q=s;while(q<e&&b[q]!=d)q++;write(1,b+s,q-s);}
        if(e<n)write(1,"\n",1);p=e+1;
    }
    free(b);return 0;
}
