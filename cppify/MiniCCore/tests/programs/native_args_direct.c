// Roadmap 13.2: a call reads its arguments straight from where they live
// into x0-x7 / d0-d7 (and the stack past eight of a class), instead of
// through a queued frame slot. Each case below breaks if that goes wrong:
// arguments computed between other arguments (their registers must not be
// reused before the call), nested calls (arguments queued before an inner
// call must survive it), more than eight of a class, mixed int and double,
// branches inside an argument, struct copies, library calls, recursion with
// stack arguments. Checked against clang and against the interpreter.
#include <stdio.h>

struct P { int a; double b; };

int g_hits;

int sq(int v) { g_hits++; return v * v; }
double half(double v) { return v / 2.0; }

int three(int a, int b, int c) { return a * 100 + b * 10 + c; }

long ten(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j) {
    return a + 2L * b + 3L * c + 4L * d + 5L * e + 6L * f + 7L * g + 8L * h + 9L * i + 10L * j;
}

double nine_d(double a, double b, double c, double d, double e, double f, double g, double h, double i) {
    return a - b + c * d - e + f * g - h + i;
}

double mixed(int a, double x, int b, double y, int c, double z, int d, double w,
             int e, double v, int f, double u, int g, double t, int h, double s,
             int i, double r, int j, double q) {
    return a * x + b * y + c * z + d * w + e * v + f * u + g * t + h * s + i * r + j * q;
}

int sum_p(struct P p, int k) { return p.a * k + (int)(p.b * 10.0); }

// Recursion with arguments on the stack: ten int parameters, so two go past x7.
int deep(int n, int a, int b, int c, int d, int e, int f, int g, int h, int i) {
    if (n == 0) return a + b + c + d + e + f + g + h + i;
    return deep(n - 1, b, c, d, e, f, g, h, i, a + n);
}

int pick(int c, int a, int b) { return c ? a : b; }

// More values live across calls with stack arguments than the callee-saved
// registers hold, so some wait in frame slots: the outgoing stack arguments
// must land below them, not on them. (No library call here: its own
// outgoing area would hide a too-small one.)
long crowd(int s) {
    int a = s + 1, b = s * 2, c = s - 3, d = s * s, e = s + 7, f = s * 3 + 1, g = s - 11;
    int h = s * 5, i = s + 13, j = s * 7 - 2, k = s + 17, l = s * 9, m = s - 19, n = s * 11 + 3;
    int r = deep(3, a, b, c, d, e, f, g, h, i);
    long t = ten(j, k, l, m, n, a, b, c, d, e);
    long u = ten(n, m, l, k, j, i, h, g, f, e);
    return r + t * 3 + u * 7 + a * 11L + b * 13L + c * 17L + d * 19L + e * 23L + f * 29L + g * 31L
         + h * 37L + i * 41L + j * 43L + k * 47L + l * 53L + m * 59L + n * 61L;
}

int main(void) {
    int x = 3, y = 4, z = 5;
    double p = 1.5, q = 2.25;

    // Computed arguments: each temporary is made between earlier PARAMs and the call.
    printf("%d\n", three(x + 1, y * 2, z - 3));
    printf("%ld\n", ten(x * 2, y + 7, z * z, x - y, y * z, z + x, x * x * x, y - z, z * 3, x + y + z));
    printf("%.4f\n", nine_d(p * 2.0, q + 1.0, p - q, q * q, p / 4.0, q - 0.5, p + p, q / 3.0, p * q));

    // Nested calls: an argument queued before an inner call must survive it.
    printf("%d\n", three(x, sq(y), z));
    printf("%d\n", three(sq(x), sq(y), sq(z)));
    printf("%d\n", three(sq(sq(1) + 1), y, sq(z - 4)));
    printf("%ld\n", ten(sq(1), 2, sq(3), 4, sq(5), x, sq(y), z, sq(2), 1));

    // Twenty parameters, ten of each class: two of each go on the stack.
    printf("%.3f\n", mixed(1, 0.5, 2, 1.5, 3, 2.5, 4, 3.5, 5, 4.5,
                           6, 5.5, 7, 6.5, 8, 7.5, 9, 8.5, x + y, half(q)));

    // Branches inside an argument (a label sits between some PARAMs and the call).
    printf("%d %d\n", pick(x > y, x * 10, y * 10), three(x > 2 ? y : z, z, x < 2 ? 7 : 8));
    printf("%d\n", three(z, x && y ? 1 : 2, (x || 0) + y));

    // A struct by value (copied just before its PARAM), then a library call.
    struct P s = {7, 0.75};
    printf("%d %d\n", sum_p(s, x + 1), sum_p(s, sq(2)));

    // Library calls with computed arguments, in a loop.
    int acc = 0;
    for (int i = 0; i < 4; i++) {
        acc += three(i, i + 1, i * 2);
        printf("%d:%d:%.2f ", i, acc, half(i + 0.5));
    }
    printf("\n");

    // The result written over an argument's variable.
    x = three(x, x, x);
    printf("%d\n", x);

    printf("%d\n", deep(25, 1, 2, 3, 4, 5, 6, 7, 8, 9));
    printf("%ld %ld\n", crowd(6), crowd(-4));
    printf("%d\n", g_hits);
    return 0;
}
