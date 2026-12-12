/* rv.c's shape with a weak main(void), as some test harnesses ship it. */
int test(void);
__attribute__((weak)) int main(void) { return test(); }
