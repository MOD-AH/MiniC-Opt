#include <stdio.h>

/* Regression (found 19 Nov 2026): an array's brace initializer was
   converted to plain 32-bit int, whatever the element type, because Sema
   rebuilt the element type without intBits/isUnsigned. These printed
   705032704, -1, -1 and 4294967295. */
int main(void) {
    long long big[2] = {5000000000LL, -9000000000LL};
    unsigned char uc[3] = {300, 255, 128};
    unsigned u[2] = {4294967295u, 2147483648u};
    short sh[2] = {70000, -32768};
    unsigned long long ull[1] = {18446744073709551615ull};
    printf("%lld %lld\n", big[0], big[1]);
    printf("%d %d %d\n", uc[0], uc[1], uc[2]);
    printf("%u %u %u\n", u[0], u[0] / 2u, u[1] / 64u);
    printf("%d %d\n", sh[0], sh[1]);
    printf("%llu\n", ull[0] / 3ull);
    return 0;
}
