#include "ulib.h"
int main(int argc, char **argv){
    printf("argc = %d\n", argc);
    for (int i = 0; i < argc; i++) printf("argv[%d] = \"%s\"\n", i, argv[i]);
    const char *u = k->getenv("USER"); printf("USER=%s PWD=%s\n", u ? u : "?", k->getenv("PWD"));
    return argc;
}
