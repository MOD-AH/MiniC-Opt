// 10.2: malloc'd nodes kept in a global list: push() persists, its callers too.
#include <stdio.h>
#include <stdlib.h>
int clobber() {
    int junk[16];
    int i;
    for (i = 0; i < 16; i++) junk[i] = 7;
    return junk[3];
}

struct Node { int val; struct Node *next; };
struct Node *head;

void push(int v) {
    struct Node *n = (struct Node *)malloc(sizeof(struct Node));
    n->val = v;
    n->next = head;
    head = n;
}

void build() {
    int i;
    for (i = 1; i <= 4; i++) push(i * 10);
}

int main() {
    build();
    clobber();
    int s = 0;
    struct Node *p = head;
    while (p != NULL) { printf("%d ", p->val); s += p->val; p = p->next; }
    printf("= %d\n", s);
    return 0;
}
