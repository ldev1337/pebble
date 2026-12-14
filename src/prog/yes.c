#include "ulib.h"
int main(int argc, char **argv) {
    char line[256]; int n = 0;
    if (argc < 2) line[n++] = 'y';
    for (int i = 1; i < argc && n < 254; i++) {
        if (i > 1) line[n++] = ' ';
        for (const char *s = argv[i]; *s && n < 254;) line[n++] = *s++;
    }
    line[n++] = '\n';
    while (write(1, line, n) > 0);
    return 0;
}
