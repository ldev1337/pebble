#include "ulib.h"
int main(i32 argc,char **argv){
    puts("CP437 character test\n");
    for(i32 i = 0; i < 256; i++){ if(i % 16 == 0) printf("%02x ", i); putchar(i >= 32 && i != 127 ? i : '.'); putchar(' '); if(i % 16 == 15) putchar('\n'); }
    puts("\nColor test:");
    for(i32 i = 30; i <= 37; i++){ printf(ESC "[%dm  " ESC "[0m", i); } puts("\n");
    for(i32 i = 90; i <= 97; i++){ printf(ESC "[%dm  " ESC "[0m", i); } puts("\n");
    for(i32 i = 40; i <= 47; i++){ printf(ESC "[%dm  " ESC "[0m", i); } puts("\n");
    for(i32 i = 100; i <= 107; i++){ printf(ESC "[%dm  " ESC "[0m", i); } puts("\n");
    return 0;
}
