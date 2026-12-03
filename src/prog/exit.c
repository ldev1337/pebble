#include "ulib.h"
int main(int argc, char **argv){
    int code = argc > 1 ? atoi(argv[1]) : 0;
    _exit(code);
}
