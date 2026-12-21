// --native-checks: the loop reads a[3] of int a[3] (i <= 3).
int main(void) {
    int a[3];
    int i;
    int s = 0;
    for (i = 0; i <= 3; i++) s = s + a[i];
    printf("%d\n", s);
    return 0;
}
