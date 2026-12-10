// Error production: a struct definition with no ";" after its "}".
#include <stdio.h>
struct Point { int x; int y; };
int main(void) {
    struct Point p;
    p.x = 3;
    p.y = 4;
    printf("%d\n", p.x + p.y);
    return 0;
}
