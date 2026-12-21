// Error production: a statement with no ";" at the end of its line.
#include <stdio.h>
int main(void) {
    int total = 10;
    total = total * 2;
    printf("%d\n", total);
    return 0;
}
