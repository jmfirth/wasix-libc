/* flex's libfl.a shape: the archive owns main(int, char **). */
#include <stdio.h>
int main(int c, char **v) { printf("archive-main-argc=%d\n", c); return 0; }
