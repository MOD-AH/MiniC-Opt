// Error production: a while condition without its parentheses.
#include <stdio.h>
int main(void) {
    int i = 0;
    while (i < 3) {
        i = i + 1;
    }
    printf("%d\n", i);
    return 0;
}
