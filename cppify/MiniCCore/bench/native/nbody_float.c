// Floating-point loop: a damped spring integrated for 3,000,000 steps.
#include <stdio.h>
int main() {
    double x = 1.0, v = 0.0, dt = 0.0001, k = 4.0, c = 0.05;
    int i;
    for (i = 0; i < 3000000; i++) {
        double a = -k * x - c * v;
        v = v + a * dt;
        x = x + v * dt;
    }
    printf("%.6f %.6f\n", x, v);
    return 0;
}
