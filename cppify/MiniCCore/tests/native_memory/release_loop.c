// Roadmap 10.2: memory a call allocates is given back when it returns.
// work() allocates a 100-element array on each of 20,000 calls: about 2.04M
// arena slots without release, a few hundred with it. run_all runs it under
// MINIC_RT_ARENA_SLOTS=1000000, where only the releasing build fits.
#include <stdio.h>

int work(int k) {
    int buf[100];
    int i;
    for (i = 0; i < 100; i++) buf[i] = i + k;
    return buf[99] - buf[0];
}

int main() {
    int total = 0;
    int k;
    for (k = 0; k < 20000; k++) total += work(k);
    printf("%d\n", total);
    return 0;
}
