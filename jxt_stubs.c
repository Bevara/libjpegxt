/*
 *  libc functions that mm_solver_minimal_1.0.1 does not export, for
 *  libjpeg-xt and jxt_decode.cpp (frexpf is missing from the full solvers
 *  too). Compiled with -fno-builtin, so that the compiler does not turn them
 *  back into calls to themselves.
 *
 *  This file is part of the Bevara filters, GPL-3.0-or-later.
 */

#ifdef __EMSCRIPTEN__

#include <math.h>

float ldexpf(float x, int e)
{
	return (float)ldexp((double)x, e);
}

float frexpf(float x, int *e)
{
	return (float)frexp((double)x, e);
}

#endif
