// --native-checks (roadmap 10.1): writing a[4] of int a[4]. Unchecked native code
// writes into the next array (b[0] became 99); --run stops with an error.
int main(void) {
    int a[4];
    int b[4];
    int i;
    for (i = 0; i < 4; i++) { a[i] = i; b[i] = 10 + i; }
    a[4] = 99;
    printf("%d\n", b[0]);
    return 0;
}
