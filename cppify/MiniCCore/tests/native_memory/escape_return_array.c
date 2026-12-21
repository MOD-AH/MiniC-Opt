// 10.2: a function that returns its own local array must not release (returnsNew).
#include <stdio.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

int *make(int base) {
    int a[4];
    int i;
    for (i = 0; i < 4; i++) a[i] = base + i;
    return a;
}

int main() {
    int *p = make(10);
    clobber();
    printf("%d %d %d %d\n", p[0], p[1], p[2], p[3]);
    return 0;
}
