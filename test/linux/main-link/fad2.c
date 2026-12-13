/* Takes foo's address through a prototype that differs from its definition's. */
void foo(void);
void *addr2(void) { return (void *)foo; }
