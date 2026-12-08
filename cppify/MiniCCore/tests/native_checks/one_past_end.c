// --native-checks: p = a + 4 points one past the end, which is legal to form;
// p[-1] is a[3], p[0] is out of bounds. The pointer must still count as a's.
int main(void) {
    int a[4];
    int *p;
    a[3] = 7;
    p = a + 4;
    printf("%d\n", p[-1]);
    printf("%d\n", p[0]);
    return 0;
}
