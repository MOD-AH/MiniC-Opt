// 10.2: a returned string literal is new memory too (IRGen allocates it).
#include <stdio.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

char *label(int k) {
    if (k == 0) return "zero";
    return "many";
}

int main() {
    char *a = label(0);
    char *b = label(5);
    clobber();
    printf("%s %s\n", a, b);
    return 0;
}
