// Phrase level: a ":" typed for ";" is replaced.
#include <stdio.h>
int main(void) {
    int x = 0;
    int y = 0;
    x = 1: y = 2;
    printf("%d %d\n", x, y);
    return 0;
}
