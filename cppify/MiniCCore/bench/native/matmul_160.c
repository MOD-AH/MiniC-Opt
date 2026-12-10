// 160x160 integer matrix multiply: array indexing in a triple loop.
int a[25600]; int b[25600]; int c[25600];
int main() {
    int n = 160, i, j, k;
    for (i = 0; i < n * n; i++) { a[i] = (i * 7) % 13; b[i] = (i * 3) % 11; }
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) {
            int s = 0;
            for (k = 0; k < n; k++) s = s + a[i * n + k] * b[k * n + j];
            c[i * n + j] = s;
        }
    long t = 0;
    for (i = 0; i < n * n; i++) t = t + c[i];
    return t % 256;
}
