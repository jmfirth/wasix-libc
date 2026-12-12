/* A shared library that calls the program's main(argc, argv): it links with main undefined. */
int main(int, char **);
int call_main(void) { char *v[] = {"x", 0}; return main(1, v); }
