// 10.2: a pointer to a local stored in a global keeps the function from releasing (persists).
#include <stdio.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

int *keep;

void stash() {
    int a[3];
    a[0] = 1; a[1] = 2; a[2] = 3;
    keep = a;
}

int main() {
    stash();
    clobber();
    printf("%d %d %d\n", keep[0], keep[1], keep[2]);
    return 0;
}
