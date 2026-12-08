// 10.2: a caller of a function that persists must not release either, even
// when it allocates itself: restoring its mark would free what the callee kept.
#include <stdio.h>
#include <stdlib.h>

int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

int *kept[3];

void keep(int i, int v) {
    int *cell = (int *)malloc(sizeof(int));
    cell[0] = v;
    kept[i] = cell;
}

void fill() {
    int vals[3];
    int i;
    vals[0] = 11; vals[1] = 22; vals[2] = 33;
    for (i = 0; i < 3; i++) keep(i, vals[i]);
}

int main() {
    fill();
    clobber();
    printf("%d %d %d\n", kept[0][0], kept[1][0], kept[2][0]);
    return 0;
}
