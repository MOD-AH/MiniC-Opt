// 10.2: strdup results kept in a global array persist.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

char *names[3];

void remember(int i, char *s) { names[i] = strdup(s); }

int main() {
    remember(0, "ada");
    remember(1, "bob");
    remember(2, "cy");
    clobber();
    printf("%s %s %s\n", names[0], names[1], names[2]);
    return 0;
}
