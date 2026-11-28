#ifndef FBX_FERAISE_H
#define FBX_FERAISE_H
/* firebox#B16 L4b: the software FP-exception raises (#7CD, #RNS, #C36) go
 * through this, keyed on capability rather than family. Where <fenv.h>
 * declares exceptions (the legacy family's software fenv) it is
 * feraiseexcept itself. Where it declares none (FE_ALL_EXCEPT 0: the linux
 * family's frozen fenv, F) the raise and its FE_* argument are discarded
 * unexpanded -- the one-place form of musl's own `#ifdef FE_INEXACT` guards --
 * so no FE_* name is referenced and none has to be defined. */
#include <fenv.h>
#if FE_ALL_EXCEPT
#define FBX_FERAISE(e) feraiseexcept(e)
#else
#define FBX_FERAISE(e) ((void)0)
#endif
#endif
