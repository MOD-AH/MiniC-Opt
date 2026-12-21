// 10.2: recursion with a local array per frame; each frame releases at return.
#include <stdio.h>

int depth(int n) {
    int a[8];
    int i;
    for (i = 0; i < 8; i++) a[i] = n;
    if (n == 0) return a[7];
    return a[0] + depth(n - 1);
}

int main() {
    int k, s = 0;
    for (k = 0; k < 300; k++) s += depth(30);
    printf("%d\n", s);
    return 0;
}
