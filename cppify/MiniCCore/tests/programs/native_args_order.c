// Roadmap 13.2 companion: what MiniC defines and C does not. Arguments are
// evaluated left to right, and each is fixed when it is evaluated: a later
// argument that changes the variable, or a call that changes a global, does
// not change an earlier argument. Native code reads most arguments at the
// call itself, so it must still queue one whose variable changes before the
// call. C leaves the order unspecified (and x next to x++ undefined), so the
// clang oracle skips this file (tests/clang_oracle_exclusions.txt); native
// code is checked against the interpreter.
#include <stdio.h>

int G = 1;

int bump(void) { G = G + 100; return G; }
int two(int a, int b) { return a * 1000 + b; }
int four(int a, int b, int c, int d) { return a * 1000000 + b * 10000 + c * 100 + d; }
double twod(double a, double b) { return a * 1000.0 + b; }

int main(void) {
    int x = 5;
    printf("%d\n", two(x, x++));
    printf("%d\n", two(x, x = x * 3));
    printf("%d %d\n", two(G, bump()), G);
    printf("%d\n", four(x, x++, x, x++));
    double d = 1.5;
    printf("%.2f\n", twod(d, d = d * 4.0));
    int i = 0;
    printf("%d\n", two(i++, i++));
    printf("%d %d\n", four(G, bump(), G, bump()), G);
    return 0;
}
