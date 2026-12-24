#include <math.h>
#include <fenv.h>
#include "fbx_feraise.h"
#include <stdint.h>

float fmaf(float x, float y, float z)
{
	/* firebox #RNS: raise FE_INVALID for the invalid ops that wasm's silent
	   mul/add produce as a quiet nan: 0*inf (either order) and
	   (+-inf)+(-+inf). A quiet-NaN operand alone does NOT raise INVALID. See
	   fma.c for the true-infinity rationale. */
	if ((x == 0 && isinf(y)) || (isinf(x) && y == 0)) {
		FBX_FERAISE(FE_INVALID);
	} else if (isinf(z) && (isinf(x) || isinf(y)) && !isnan(x) && !isnan(y)
	           && x != 0 && y != 0
	           && (signbit(x) ^ signbit(y)) != signbit(z)) {
		FBX_FERAISE(FE_INVALID);
	}

	double xy = (double)x * y;
	union {double r; uint64_t i;} u = {xy + z};
	int e = u.i>>52 & 0x7ff;
	/* firebox #RNS/#FPH/#9EB: upstream's additions and the narrowing set
	   FE_UNDERFLOW and FE_INEXACT as they go; wasm's set no flag. A result
	   below the normal floats is owed both if the narrowing loses something
	   (all of it, below 2^-149) or the addition did: r==xy+z exactly iff
	   r-xy==z and r-z==xy. */
	if (e < 0x3ff-126 && u.r != 0 &&
	    ((double)(float)u.r != u.r || u.r - xy != z || u.r - z != xy))
		FBX_FERAISE(FE_UNDERFLOW | FE_INEXACT);
	/* covers |r| > 0x1p-126 halfway cases (may round incorrectly) */
	int halfway = (u.i & 0x1fffffff) == 0x10000000;
	/* covers tiny inexact (may miss uflow) and tiny halfway cases */
	int tiny = e <= 0x3ff-126 && e >= 0x3ff-149;
	if (!halfway && !tiny)
		/* common case, optimization only */
		return (float)u.r;
	if (e != 0x7ff) {
		/* r+t == x*y+z exactly in nearest rounding, otherwise
		 * rounding does not affect t!=0, t<0 and inexact flag. */
		int s = u.i >> 63;
		double t = s == (xy < z) ? xy - u.r + z : z - u.r + xy;
		if (t) {
			/* adjust r toward r+t if r%2==0 (round to odd).
			 * may be needed if r is halfway or exact float,
			 * wrong if r becomes halfway or exact float. */
			u.i -= s ^ (t<0);
			u.i |= 1;
		}
	}
	return (float)u.r;
}
