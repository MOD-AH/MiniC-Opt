// Native register allocation stress (roadmap 8.2–8.3). More values are live
// across calls than there are callee-saved registers (9 integer, 8 float),
// so some must spill, and a value left in a caller-saved register across a
// call would be clobbered by the callee (which itself uses those registers).
// Recursion checks that callee-saved registers are restored on return.
#include <stdio.h>

int clobber(int n) {
    int a = n + 1, b = n + 2, c = n + 3, d = n + 4, e = n + 5, f = n + 6;
    int g = n + 7, h = n + 8, i = n + 9, j = n + 10, k = n + 11, l = n + 12;
    return a * b - c * d + e * f - g * h + i * j - k * l;
}

double fclobber(double x) {
    double a = x + 1.0, b = x + 2.0, c = x + 3.0, d = x + 4.0, e = x + 5.0;
    double f = x + 6.0, g = x + 7.0, h = x + 8.0, i = x + 9.0, j = x + 10.0;
    return a * b - c * d + e * f - g * h + i * j;
}

int many_live(int n) {
    int v0 = n * 3, v1 = n * 5, v2 = n * 7, v3 = n * 11, v4 = n * 13;
    int v5 = n * 17, v6 = n * 19, v7 = n * 23, v8 = n * 29, v9 = n * 31;
    int v10 = n * 37, v11 = n * 41, v12 = n * 43, v13 = n * 47;
    int r = clobber(n);
    return r + v0 - v1 + v2 - v3 + v4 - v5 + v6 - v7 + v8 - v9 + v10 - v11 + v12 - v13;
}

double many_live_f(double x) {
    double w0 = x * 1.5, w1 = x * 2.5, w2 = x * 3.5, w3 = x * 4.5, w4 = x * 5.5;
    double w5 = x * 6.5, w6 = x * 7.5, w7 = x * 8.5, w8 = x * 9.5, w9 = x * 10.5;
    double w10 = x * 11.5;
    double r = fclobber(x);
    return r + w0 - w1 + w2 - w3 + w4 - w5 + w6 - w7 + w8 - w9 + w10;
}

int depth(int n, int acc) {
    int keep = acc * 2 + n;
    if (n == 0) return keep;
    int below = depth(n - 1, acc + n);
    return keep + below % 1000;
}

int main() {
    int total = 0;
    for (int n = 0; n < 5; n++) {
        printf("many_live(%d) = %d\n", n, many_live(n));
        total = total + many_live(n);
    }
    for (int k = 0; k < 3; k++) printf("many_live_f(%d) = %.3f\n", k, many_live_f(k + 0.25));
    printf("depth = %d\n", depth(40, 1));
    printf("total = %d\n", total);
    return total % 256;
}
