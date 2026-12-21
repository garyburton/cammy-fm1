/* SPDX-License-Identifier: MIT
 *
 * Freestanding <math.h> for the vendored MI tree. DECLARATIONS, plus M_PI.
 *
 * WHY THIS EXISTS AT ALL, when dsp/mi/shim/cmath spent a year being
 * deliberately empty. Braids is integer: it includes <cmath> out of habit and
 * calls nothing from it, so an empty header was both sufficient and a useful
 * tripwire -- any real libm call failed at COMPILE time, loudly, instead of
 * quietly pulling in soft-float the chip could not link.
 *
 * Plaits is float, and that tripwire now fires on code we actually want.
 * stmlib/dsp/filter.h's Svf uses tanf and sinf; stmlib/dsp/dsp.h's rsqrt path
 * uses sqrtf; plaits' string.cc uses fabsf. They cannot compile against
 * nothing.
 *
 * THE TRIPWIRE IS NOT GONE, IT MOVED TO THE LINKER, and it is no weaker
 * there. A declaration costs nothing: an extern that is never called never
 * reaches the linker at all. One that IS called and has no definition fails
 * the link BY NAME -- "undefined reference to tanf" names the function, which
 * is more than the old compile error did. What you lose is the file and line;
 * what you gain is that the check now covers the whole program rather than
 * one translation unit.
 *
 * SO THE CONTRACT IS: declare freely here, define nothing. The definitions
 * live in dsp/mi/fm1_fastmath.c and today there are exactly two of them,
 * fabsf and sqrtf, because that is the measured closure of the code we
 * vendored. If a future engine calls tanf, the link will say so, and the
 * answer is to WRITE tanf and a test for it -- not to widen this header,
 * which already declares it.
 *
 * Why tanf and sinf are declared but not needed today: Svf's ACCURATE and
 * EXACT frequency modes call them, and its DIRTY and FAST modes -- the only
 * two the string path instantiates -- use polynomial approximations instead.
 * Templates only emit what is instantiated, so neither symbol is referenced.
 * That is measured, not assumed: dsp/target/check.sh lists the undefined
 * symbols of every object here.
 */
#ifndef FM1_SHIM_MATH_H
#define FM1_SHIM_MATH_H

#ifdef __cplusplus
extern "C" {
#endif

/* Defined by us, in dsp/mi/fm1_fastmath.c, under these libm spellings when
 * built with FM1_FASTMATH_PROVIDE_LIBM. */
float fabsf(float);
float sqrtf(float);

/* Declared only. Nothing we vendor instantiates a path that calls these; if
 * something starts to, the link names the symbol and the answer is a
 * definition plus a test, not an edit here. */
float tanf(float);
float sinf(float);
float cosf(float);
float powf(float, float);
float expf(float);
float logf(float);
float floorf(float);
float ceilf(float);

#ifdef __cplusplus
}
#endif

/* stmlib/dsp/filter.h builds M_PI_F and the M_PI_POW_n chain out of this. */
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif

#endif /* FM1_SHIM_MATH_H */
