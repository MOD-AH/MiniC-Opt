// Phrase level: the "]" that closes the subscript is inserted.
#include <stdio.h>
int main(void) {
    int a[4] = {1, 2, 3, 4};
    int x = a[1 + 2];
    printf("%d\n", x);
    return 0;
}
