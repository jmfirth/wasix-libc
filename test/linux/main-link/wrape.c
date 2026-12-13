/* --wrap=main with a __wrap_main that takes envp: crt1 passes it the environment, as it passes main. */
#include <stdio.h>
int __real_main(int, char **, char **);
int __wrap_main(int c, char **v, char **e) { printf("wrap-envp=%s\n", e && e[0] ? "set" : "null"); return __real_main(c, v, e); }
