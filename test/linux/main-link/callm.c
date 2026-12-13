/* Calls main by name with the strong main's prototype, as Linux code may. */
int main(int);
int call_main_again(void) { return main(7); }
