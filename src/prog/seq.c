#include "ulib.h"
int main(int argc, char **argv){
    long a = 1, b = 10;
    if (argc == 2) b = u_atoi(argv[1]); else if (argc > 2) { a = u_atoi(argv[1]); b = u_atoi(argv[2]); }
    for (long i = a; i <= b; i++) printf("%ld\n", i);
    return 0;
}
