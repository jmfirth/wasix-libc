/* libssh2's tests/runner.c shape: the archive owns main(void), the program owns test(). */
int test(void);
int main(void) { return test(); }
