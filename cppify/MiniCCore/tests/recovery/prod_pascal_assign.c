// Error production: Pascal assignment ":=" for "=".
#include <stdio.h>
int main(void) {
    int x;
    x := 42;
    printf("%d\n", x);
    return 0;
}
