#ifndef ULIB_H
#define ULIB_H
#include <kapi.h>
extern const struct kapi *k;
#define printf(...) k->printf(__VA_ARGS__)
#define puts(s) k->puts(s)
#define putchar(c) k->putc(c)
int main(int argc, char **argv);
#endif
