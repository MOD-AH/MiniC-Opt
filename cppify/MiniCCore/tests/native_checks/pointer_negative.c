// --native-checks: p = a + 2, so p[-2] is a[0] (fine) and p[-3] is before a.
int main(void) {
    int a[5];
    int *p;
    int i;
    for (i = 0; i < 5; i++) a[i] = i * i;
    p = a + 2;
    printf("%d\n", p[-2]);
    printf("%d\n", p[-3]);
    return 0;
}
