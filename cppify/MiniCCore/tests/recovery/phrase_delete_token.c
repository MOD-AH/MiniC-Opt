// Phrase level: a stray ")" right before the ";" is deleted.
#include <stdio.h>
int add(int a, int b) { return a + b; }
int main(void) {
    int x = add(1, 2));
    printf("%d\n", x);
    return 0;
}
