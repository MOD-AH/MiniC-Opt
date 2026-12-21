// Error production: commas where a for header needs semicolons.
#include <stdio.h>
int main(void) {
    int i;
    int s = 0;
    for (i = 0; i < 5; i++) {
        s = s + i;
    }
    printf("%d\n", s);
    return 0;
}
