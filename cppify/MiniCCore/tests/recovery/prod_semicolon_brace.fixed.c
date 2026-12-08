// Error production: the last statement of a block has no ";" before "}".
#include <stdio.h>
int main(void) {
    int x = 7;
    if (x > 0) {
        printf("%d\n", x);
    }
    return 0;
}
