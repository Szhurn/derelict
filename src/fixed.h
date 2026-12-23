#ifndef FIXED_H
#define FIXED_H

#include <stdint.h>

#define FIX_SHIFT  8
#define FIX_SCALE  (1 << FIX_SHIFT)

typedef int32_t  fix;     /* 24.8 fixed point */
typedef uint32_t angle;   /* 2^32 = one full turn; MUST be unsigned so it wraps */

#define FIX(n)  ((fix)((n) * FIX_SCALE))                     /* number  -> fix   */
#define DEG(d)  ((angle)((d) / 360.0 * 4294967296.0))        /* degrees -> angle */

static inline fix fix_mul(fix a, fix b) 
{ 
	return (fix)(((int64_t)a * b) >> FIX_SHIFT); 
}

#endif