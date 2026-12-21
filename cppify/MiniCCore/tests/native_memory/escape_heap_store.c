// 10.2: a pointer to a local stored into memory (here a malloc'd box) persists.
#include <stdio.h>
#include <stdlib.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

void fill(int **box) {
    int a[2];
    a[0] = 41; a[1] = 42;
    box[0] = a;
}

int main() {
    int **box = (int **)malloc(sizeof(int *));
    fill(box);
    clobber();
    printf("%d %d\n", box[0][0], box[0][1]);
    return 0;
}
