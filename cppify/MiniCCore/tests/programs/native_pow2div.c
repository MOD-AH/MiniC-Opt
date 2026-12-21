#include <stdio.h>

/* Native back end, roadmap 8.6 and 8.7: division and remainder by a
   constant power of two become shifts, and a multiply feeding an add
   becomes madd/msub. Both must give exactly what sdiv/udiv and a
   separate mul + add give, so the values below are the edge cases:
   negative dividends (C truncates toward zero), the most negative value
   of each width, unsigned operands, narrow types that wrap, and a name
   that is both dividend and result. The dividends come from arrays, so
   no optimization pass can fold the divisions away. */

long long sdiv_all(long long a) {
    return a / 2 + a / 4 + a / 8 + a / 1024 + a / 4611686018427387904LL;
}
long long smod_all(long long a) {
    return a % 2 + a % 4 + a % 8 + a % 1024 + a % 4611686018427387904LL;
}
int idiv(int a) { return a / 2 + a / 16 + a / 1073741824; }
int imod(int a) { return a % 2 * 1000 + a % 16 * 10 + a % 1073741824; }
unsigned udiv(unsigned a) { return a / 2u + a / 64u + a / 2147483648u; }
unsigned umod(unsigned a) { return a % 2u + a % 64u + a % 2147483648u; }
unsigned long long ulldiv(unsigned long long a) { return a / 8ull + a % 4096ull; }

/* x is both the dividend and the result, so its register is read and written by one quad */
int halve_until_odd(int x) {
    int steps = 0;
    while (x != 0 && x % 2 == 0) { x = x / 2; steps++; }
    return x * 100 + steps;
}

int main(void) {
    long long ls[8] = {0, 1, -1, 7, -7, 1025, -1025, 0};
    int is[7] = {0, 1, -1, 15, -15, -2147483647 - 1, 2147483647};
    unsigned us[5] = {0u, 1u, 63u, 4294967295u, 2147483648u};
    ls[7] = -9223372036854775807LL - 1;
    for (int i = 0; i < 8; i++) printf("%lld %lld\n", sdiv_all(ls[i]), smod_all(ls[i]));
    for (int i = 0; i < 7; i++) printf("%d %d\n", idiv(is[i]), imod(is[i]));
    for (int i = 0; i < 5; i++) printf("%u %u\n", udiv(us[i]), umod(us[i]));
    printf("%llu %llu\n", ulldiv(18446744073709551615ull), ulldiv(12345ull));

    /* narrow types: the quotient is computed in int, then narrowed */
    signed char sc = -128; short sh = -32767;
    sc = sc / 4; sh = sh % 8;
    printf("%d %d\n", sc, sh);
    printf("%d %d %d\n", halve_until_odd(96), halve_until_odd(-40), halve_until_odd(0));

    /* madd/msub: s + a*b, c - a*b and a*b + c, with int and unsigned wrapping */
    long long s = 0;
    int h = 1;
    unsigned uh = 2166136261u;
    for (int i = 0; i < 50; i++) {
        s = s + (long long)i * ls[i % 7];
        h = h * 31 + i;
        uh = uh * 16777619u + (unsigned)i;
    }
    int c = 1000;
    for (int i = 0; i < 10; i++) c = c - i * is[i % 5];
    printf("%lld %d %u %d\n", s, h, uh, c);
    return 0;
}
