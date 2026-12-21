// The Dragon book's simple code generator (--isel=dragon, Explorer stage 6)
// keeps names in memory and caches them in registers one basic block at a
// time. Each part below breaks one rule of that scheme if it is wrong:
//   selfcopy   `x = x` as the first use of x in its block: the destination
//              is also a source, so its register must be loaded first
//   pressure   more live integers (and doubles) in one block than the pool
//              has registers: a dirty victim must be stored before reuse
//   carried    values written in a loop body and read on the next trip, and
//              after the loop: block-end stores must cover back edges
//   calls      cached values across calls (the pool is callee-saved)
#include <stdio.h>

int selfcopy(int n) {
    int x = n * 7;
    int i = 0;
    while (i < 3) {
        x = x;
        x = x + i;
        i = i + 1;
    }
    return x;
}

int pressure(int n) {
    int a = n + 1, b = n + 2, c = n + 3, d = n + 4, e = n + 5, f = n + 6;
    int g = n + 7, h = n + 8, k = n + 9, m = n + 10, p = n + 11, q = n + 12;
    a = a * b + q;
    b = b * c - p;
    c = c * d + m;
    d = d * e - k;
    e = e * f + h;
    f = f * g - a;
    return a + b + c + d + e + f + g + h + k + m + p + q;
}

double fpressure(double x) {
    double a = x + 1.0, b = x + 2.0, c = x + 3.0, d = x + 4.0, e = x + 5.0;
    double f = x + 6.0, g = x + 7.0, h = x + 8.0, k = x + 9.0, m = x + 10.0;
    a = a * b + m;
    b = b * c - k;
    c = c * d + h;
    return a + b + c + d + e + f + g + h + k + m;
}

int carried(int n) {
    int s = 0, t = 1, u = 2;
    for (int i = 0; i < n; i++) {
        int old = s;
        s = t + u;
        t = u * 2 - old;
        u = s - t;
        if (u > 1000) u = u % 97;
    }
    return s * 10000 + t * 100 + u;
}

int twice(int v) { return v * 2; }

int calls(int n) {
    int a = n + 3, b = n + 5, c = n + 7;
    int r = twice(a) + twice(b) + twice(c);
    return r + a * b * c;
}

int main(void) {
    printf("%d\n", selfcopy(4));
    printf("%d\n", pressure(3));
    printf("%f\n", fpressure(0.5));
    printf("%d\n", carried(12));
    printf("%d\n", calls(2));
    return 0;
}
