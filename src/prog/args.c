#include "ulib.h"
int main(int argc, char **argv){
    printf("argc = %d\n", argc);
    for (int i = 0; i < argc; i++) printf("argv[%d] = \"%s\"\n", i, argv[i]);
    printf("USER=%s PWD=%s\n", k->getenv("USER") ? k->getenv("USER") : "?", k->getenv("PWD"));
    return argc;
}
