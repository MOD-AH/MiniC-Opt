// Error production: a "," after the last call argument.
#include <stdio.h>
int add(int a, int b) { return a + b; }
int main(void) {
    printf("%d\n", add(4, 5,));
    return 0;
}
