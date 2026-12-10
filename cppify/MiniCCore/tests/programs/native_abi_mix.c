// Native back end stress (roadmap 6.4–6.6): argument passing past the eight
// integer and eight float registers, mixed int/double parameters, double
// returns, struct copies, heap memory, and string functions that return
// pointers into their arguments. Every line is checked against clang by the
// oracle and against the interpreter by the native engine check.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Pt { int x; double w; };

double g_scale = 1.5;
int g_count;

long sum10(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}

double mix(int a, double x, int b, double y, double z, int c, double p, double q,
           double r, double s, double t, double u, int d) {
    return a * x + b * y - z + c * p + q * r - s / t + u * d;
}

double avg(double* v, int n) {
    double s = 0.0;
    for (int i = 0; i < n; i++) s += v[i];
    return n > 0 ? s / n : 0.0;
}

struct Pt shift(struct Pt p, int dx) {
    p.x += dx;
    p.w = p.w * g_scale;
    return p;
}

const char* label(int k) {
    if (k > 0) return "positive";
    if (k < 0) return "negative";
    return "zero";
}

int counter(void) {
    static int calls = 0;
    calls++;
    g_count += calls;
    return calls;
}

int main(void) {
    printf("%ld\n", sum10(1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
    printf("%.4f\n", mix(1, 0.5, 2, 1.25, 3.0, 4, 0.75, 2.0, 1.5, 9.0, 3.0, 0.125, 8));

    double v[5] = {1.0, 2.5, -0.5, 4.0, 3.25};
    printf("%.3f\n", avg(v, 5));
    int truncated = (int)(v[1] * 3.0);
    printf("%d %d\n", truncated, (int)-2.7);
    printf("%d %d %d\n", v[0] < v[1], v[2] >= 0.0, v[3] == 4.0);

    struct Pt a = {3, 2.0};
    struct Pt b = shift(a, 4);
    printf("%d %.2f | %d %.2f\n", a.x, a.w, b.x, b.w);

    int* heap = (int*)malloc(6 * sizeof(int));
    for (int i = 0; i < 6; i++) heap[i] = i * i - 3;
    int total = 0;
    for (int i = 0; i < 6; i++) total += heap[i];
    printf("%d\n", total);
    free(heap);

    char buf[32];
    strcpy(buf, "native");
    strcat(buf, "-code");
    char* dash = strchr(buf, '-');
    printf("%s %d %s\n", buf, (int)strlen(buf), dash + 1);
    dash[0] = '_';
    printf("%s\n", buf);

    char* dup = strdup(buf);
    dup[0] = 'N';
    printf("%s %s\n", dup, buf);

    printf("%s %s %s\n", label(5), label(-1), label(0));
    counter(); counter();
    printf("%d %d\n", counter(), g_count);

    unsigned char uc = 250;
    uc = uc + 10;
    short sh = 32767;
    sh = sh + 1;
    printf("%d %d\n", uc, sh);
    return 0;
}
