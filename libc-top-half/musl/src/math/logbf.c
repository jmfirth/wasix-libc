#include <math.h>
#include <fenv.h>	/* #7CD: software fenv raises */
#include "fbx_feraise.h"

float logbf(float x)
{
	if (!isfinite(x))
		return x * x;
	if (x == 0)
		{ FBX_FERAISE(FE_DIVBYZERO); return -1/(x*x); }  /* #7CD */
	return ilogbf(x);
}
