/* &abar is abar's whatever the link order: ac.c, linked first, calls it through another prototype (firebox#8ZY),
   and ap.c takes its address through that prototype; a call through the definition's own type runs it. */
#include <stdio.h>
void ac(void);
extern void *ap;
int abar(int);
int main(void) {
  ac();
  printf("addr=%d,via=%d\n", ap == (void *)abar, ((int (*)(int))ap)(7));
  return 0;
}
