#include <stdio.h>
int main(int c, char **v, char **e) { printf("prog-main-envp=%d,%s\n", c, e && e[0] ? "set" : "null"); return 0; }
