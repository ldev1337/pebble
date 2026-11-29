#include "ulib.h"
int main(int argc, char **argv){
    const char *s = argc > 1 ? argv[1] : "y"; char line[128]; int n = 0;
    while (*s && n < 126) line[n++] = *s++; line[n++] = '\n';
    for (;;) if (k->write(1, line, n) < 0) return 0;     /* stops on EPIPE (head closed) */
}
