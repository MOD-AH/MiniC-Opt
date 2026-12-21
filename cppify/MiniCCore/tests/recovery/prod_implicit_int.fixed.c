// Error production: C89 implicit int, a function with no return type.
#include <stdio.h>
int twice(int x) {
    return 2 * x;
}
int main(void) {
    printf("%d\n", twice(21));
    return 0;
}
