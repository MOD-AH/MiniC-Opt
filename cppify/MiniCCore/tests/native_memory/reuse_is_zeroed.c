// 10.2: reused memory must read as zero, as a fresh array does under --run
// (the back end skips the zero-filling stores after an allocation).
#include <stdio.h>

int dirty() {
    int a[20];
    int i;
    for (i = 0; i < 20; i++) a[i] = 1000 + i;
    return a[19];
}

int clean() {
    int b[20];
    int i, s = 0;
    for (i = 0; i < 20; i++) s += b[i];
    return s;
}

int main() {
    int k, s = 0;
    for (k = 0; k < 50; k++) { dirty(); s += clean(); }
    printf("%d\n", s);
    return 0;
}
