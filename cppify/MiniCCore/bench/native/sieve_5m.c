// Sieve of Eratosthenes to 5,000,000 on heap memory.
#include <stdlib.h>
int main() {
    int n = 5000000, i, j, count = 0;
    char* comp = (char*)malloc(n + 1);
    for (i = 0; i <= n; i++) comp[i] = 0;
    for (i = 2; i * i <= n; i++)
        if (!comp[i]) for (j = i * i; j <= n; j += i) comp[j] = 1;
    for (i = 2; i <= n; i++) if (!comp[i]) count++;
    return count % 256;
}
