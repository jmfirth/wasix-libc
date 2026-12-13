/* `int main(int, char **, ...)`: on x86-64 Linux va_arg then reads envp. */
#include <stdio.h>
#include <stdarg.h>
int main(int c, char **v, ...) { va_list ap; va_start(ap, v); char **e = va_arg(ap, char **); va_end(ap); printf("va2 argc=%d envp=%s\n", c, e && e[0] ? "set" : "empty"); return 0; }
