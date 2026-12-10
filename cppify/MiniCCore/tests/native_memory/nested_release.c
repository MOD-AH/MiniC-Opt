// 10.2: a releasing function called in a loop from another that releases.
#include <stdio.h>

int inner(int k) {
    int b[50];
    int i;
    for (i = 0; i < 50; i++) b[i] = k;
    return b[49];
}

int outer(int k) {
    int a[50];
    int i, s = 0;
    for (i = 0; i < 50; i++) { a[i] = inner(k + i); s += a[i]; }
    return s;
}

int main() {
    int k, t = 0;
    for (k = 0; k < 400; k++) t += outer(k);
    printf("%d\n", t);
    return 0;
}
