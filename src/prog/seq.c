#include "ulib.h"
int main(i32 argc, char **argv){
    i64 a = 1, b = 10;
    if (argc == 2) b = atoi(argv[1]); else if (argc > 2) { a = atoi(argv[1]); b = atoi(argv[2]); }
    for (i64 i = a; i <= b; i++) printf("%ld\n", i);
    return 0;
}
