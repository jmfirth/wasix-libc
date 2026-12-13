/* Calls main by name through an `int main(void)` prototype, as Linux code may. */
int main(void);
int use_main(void) { return main(); }
