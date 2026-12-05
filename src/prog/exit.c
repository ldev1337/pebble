#include "ulib.h"
int main(i32 argc, char **argv){
    i32 code = argc > 1 ? atoi(argv[1]) : 0;
    _exit(code);
}
