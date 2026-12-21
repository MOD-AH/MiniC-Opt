// 10.2: a struct returned by value is copied out; the callee may release.
#include <stdio.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

typedef struct { int x; int y; } Point;

Point add(Point a, Point b) { Point r; r.x = a.x + b.x; r.y = a.y + b.y; return r; }

int main() {
    Point p; p.x = 1; p.y = 2;
    Point q; q.x = 30; q.y = 40;
    Point s = add(p, q);
    clobber();
    Point t = add(s, s);
    printf("%d %d %d %d\n", s.x, s.y, t.x, t.y);
    return 0;
}
