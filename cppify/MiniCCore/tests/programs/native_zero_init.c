#include <stdio.h>

/* Native back end (roadmap 9.2): the zero-fill stores IRGen emits after an
   array is allocated are skipped, because fresh arena memory is already
   zero. These are the cases where skipping the wrong store would show:
   reads of never-written elements, a zero after a nonzero initializer,
   -0.0 (whose bits are not zero, so it must be stored), and an array
   allocated afresh on every pass of a loop after the last pass wrote it. */

int big[30000];
double dz[4];

int sum_fresh(int round) {
    int a[6] = {round, 0, 7};          /* a[1] is an explicit zero, a[3..5] zero-filled */
    int s = 0;
    for (int i = 0; i < 6; i++) s = s * 10 + a[i];
    for (int i = 0; i < 6; i++) a[i] = 9;   /* dirty it; the next call must see zeros again */
    return s;
}

int main(void) {
    int total = 0;
    for (int i = 0; i < 30000; i += 997) total += big[i];
    big[29999] = 5;
    printf("%d %d %d\n", total, big[0], big[29999]);

    double d[3] = {-0.0, 0.0, 2.5};
    printf("%f %f %f %f\n", d[0], d[1], d[2], dz[3]);   /* -0.000000 shows the sign bit */

    for (int r = 1; r <= 3; r++) printf("%d\n", sum_fresh(r));

    for (int pass = 0; pass < 3; pass++) {
        int b[4] = {0};             /* defined C; the same zero-fill IR as no initializer */
        int seen = 0;
        for (int k = 0; k < 4; k++) seen += b[k];
        for (int k = 0; k < 4; k++) b[k] = pass + 1;
        printf("pass %d saw %d\n", pass, seen);
    }

    /* A zero stored after a loop has written the array is a real store. */
    int c[3] = {0};
    for (int k = 0; k < 3; k++) c[k] = 4;
    c[1] = 0;
    printf("%d %d %d\n", c[0], c[1], c[2]);
    return 0;
}
