// 10.2: handing a local to a function that stores its argument (storesArgs) persists.
#include <stdio.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

int *saved;

void keep(int *p) { saved = p; }

void owner() {
    int a[2];
    a[0] = 5; a[1] = 6;
    keep(a);
}

int main() {
    owner();
    clobber();
    printf("%d %d\n", saved[0], saved[1]);
    return 0;
}
