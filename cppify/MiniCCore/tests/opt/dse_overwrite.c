// dse (roadmap 13.5): stores overwritten before any read are dead; every
// other store must stay. Expected output computed by hand.
#include <stdio.h>
int g[2];
int peek(int *p) { return p[0]; }
int main(void) {
    int a[4];               // IRGen zero-fills a[0..3]
    int i = 1;
    a[0] = 5;               // overwrites the zero-fill of a[0]: that zero store is dead
    a[0] = 6;               // ...and so is a[0] = 5
    a[1] = 7;
    int x = a[1];           // a load between: a[1] = 7 must stay
    a[1] = 8;
    a[2] = 9;
    peek(a);                // a call between: a[2] = 9 must stay
    a[2] = 10;
    a[i] = 11;              // a[i] with i = 1
    i = 3;
    a[i] = 12;              // i was redefined: a different element, both stay
    g[0] = 1;
    if (x > 0) g[0] = 2;    // a store in another block: both stay
    printf("%d %d %d %d %d %d\n", a[0], a[1], a[2], a[3], x, g[0]);
    return 0;
}
