// 10.2: a call passed new memory may return a pointer into it, so its result
// is new; storing that result in a global persists.
#include <stdio.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

int *g;

int *same(int *p) { return p; }

void route() {
    int a[2];
    a[0] = 8; a[1] = 9;
    g = same(a);
}

int main() {
    route();
    clobber();
    printf("%d %d\n", g[0], g[1]);
    return 0;
}
