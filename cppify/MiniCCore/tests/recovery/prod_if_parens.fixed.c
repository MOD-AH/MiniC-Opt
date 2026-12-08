// Error production: an if condition without its parentheses.
#include <stdio.h>
int main(void) {
    int n = 4;
    if (n % 2 == 0) {
        printf("even\n");
    } else {
        printf("odd\n");
    }
    return 0;
}
