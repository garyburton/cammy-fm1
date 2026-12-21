/* SPDX-License-Identifier: MIT
 *
 * Which core is executing this.
 *
 * The pi32v2 has a `cnum` system register holding the core id -- one
 * instruction, `rN = cnum`, encoded as sreg 6 (see
 * references/fm1-emu/docs/isa-notes.md). That is the whole of this header.
 *
 * WHY IT EXISTS: the second core renders voices alongside the first, and
 * Mutable's `stmlib::Random` keeps its generator state in ONE static word
 * shared by every voice. Two cores stepping that word concurrently is a
 * data race, and -- worse for us -- it makes the output non-deterministic,
 * which takes every hash-based test with it. Per-core storage is the fix,
 * and this is how storage finds out which core it belongs to.
 *
 * Only the DIGITAL Braids shapes draw from that generator;
 * analog_oscillator.cc never does, which is why TRIPLE SAW -- the shape
 * every cycle figure in docs/ was measured with -- would never have shown
 * the problem.
 *
 * On a host there is one core and this is 0, so the same code runs in the
 * tests. That matters more than it looks: the tests are the only place the
 * split can be proven, so host and target must not diverge here.
 */
#ifndef FM1_CORE_H
#define FM1_CORE_H

#include <stdint.h>

/* How many cores anything per-core must size itself for. */
#define FM1_NCORES 2

/* __PI32V2__, UPPERCASE. The compiler defines that and not the lowercase
 * spelling, and getting it wrong does not fail to build -- it quietly
 * compiles the host stub into the firmware, so every core reports 0, the
 * per-core state collapses back to one word and the race returns with no
 * symptom until a digital shape is played on two cores. Verified with
 * `clang -target pi32v2 -dM -E -x c /dev/null`. */
#if defined(__PI32V2__) || defined(FM1_TARGET_PI32V2) || defined(__GCC_PI32V2__)
/* GMACHINE: Braids runs on one core. Returning 0 skips cnum inline asm, which
 * fm1-base's release check rejects outside the BSP. Dual-core Random split is
 * unused here (md-one needed it; we do not). */
static inline uint32_t fm1_core_id(void) { return 0u; }
#else
/* ON A HOST there is no cnum, and returning a constant 0 was WRONG ONCE the
 * test double existed: it runs the worker as a thread in the same process,
 * so both "cores" indexed the same per-core state and every race this
 * header exists to prevent was still live in exactly the place meant to
 * prove it was not. test_split caught it -- two of its modes differed from
 * the single-core render, at a different block each run.
 *
 * So the host carries a thread-local id, which the double sets to 1 in its
 * worker. Anything that never sets it reads 0, so ordinary single-threaded
 * host builds are unchanged. */
extern __thread uint32_t fm1_host_core_id;
static inline uint32_t fm1_core_id(void) { return fm1_host_core_id; }
#endif

#endif /* FM1_CORE_H */
