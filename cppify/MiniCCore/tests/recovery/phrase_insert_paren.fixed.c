// Phrase level: the ")" that closes the condition is inserted before "{".
#include <stdio.h>
int main(void) {
    int n = 3;
    if (n > 1) {
        printf("big\n");
    }
    return 0;
}
