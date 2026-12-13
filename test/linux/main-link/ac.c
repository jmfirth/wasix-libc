/* Calls abar through a prototype that differs from its definition's (am.c). */
void abar(void);
void ac(void) { abar(); }
