#include <stdio.h>
int main(int c, char **v) { printf("prog-main-argc=%d,%s\n", c, c > 1 ? v[1] : "-"); return 0; }
