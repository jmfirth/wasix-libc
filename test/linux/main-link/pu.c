/* A strong main(argc, argv) that calls main again through use_main(), once. */
#include <stdio.h>
int use_main(void);
int main(int c, char **v) { static int d; puts("pu-main"); if (!d++) use_main(); return 0; }
