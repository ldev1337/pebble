#include "ulib.h"
int main(int argc, char **argv) {
    for (;;) {
        if (argc == 1) {
            if (writeall(1, "y\n", 2) < 0) return 1;
        } else {
            for (int i = 1; i < argc; i++) {
                if (i > 1 && writeall(1, " ", 1) < 0) return 1;
                if (writeall(1, argv[i], strlen(argv[i])) < 0) return 1;
            }
            if (writeall(1, "\n", 1) < 0) return 1;
        }
    }
}
