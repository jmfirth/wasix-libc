/* An archive main(int, char **) that needs a symbol nobody defines: pulled, it fails the link. */
int missing(void);
int main(int c, char **v) { return missing(); }
