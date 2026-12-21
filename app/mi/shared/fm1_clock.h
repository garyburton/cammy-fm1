/* SPDX-License-Identifier: MIT
 *
 * WHERE AN EVENT HAPPENED INSIDE A BLOCK.
 *
 * The engine applies everything at a block boundary. That is 256 frames at
 * 44.1 kHz -- 5.804 ms -- and it is the largest timing error in the
 * instrument: larger than USB framing (1 ms), larger than a DAW's own
 * scheduling jitter. Worse, it is not a constant: a note played 37% of the
 * way through a block waits 63% of a block, the next one waits 10%, and what
 * a player hears is not latency but LOOSENESS.
 *
 * So an event is STAMPED when it is received and the stamp is turned into a
 * sample index when it is drained, one block later. An event that arrived
 * 37% of the way through block N is applied 37% of the way through block
 * N+1. The delay becomes CONSTANT -- one block, always -- and a constant
 * delay is musically invisible. Nothing here makes anything faster, and
 * nothing here is allowed to reorder two events to try.
 *
 * TWO THINGS LIVE HERE, and they are separate on purpose:
 *
 *   1. the CLOCK SEAM. `dsp/` is MIT and must stay free of GPL code, and the
 *      FM-1's 24 MHz timer lives behind firmware/hal/fm1_time.h, which is
 *      GPL-3.0. So the engine calls through a function pointer the firmware
 *      binds at boot -- the same shape fm1_par.h already uses, and for the
 *      same reason. Unbound, every stamp reads zero, every offset comes out
 *      zero, and the engine behaves exactly as it did before any of this
 *      existed. That is the honest degradation for a source that cannot be
 *      stamped: offset 0, said out loud, rather than a made-up position.
 *
 *   2. the CONVERSION, which is arithmetic and therefore testable on a host.
 *
 * THE CONVERSION, AND ITS RESOLUTION.
 *
 * The tick is 24 MHz and the frame is 44.1 kHz, so
 *
 *     samples = ticks * 44100 / 24000000 = ticks * 147 / 80000
 *
 * exactly -- gcd(44100, 24000000) is 300. No rounding is invented and no
 * 64-bit division is needed: one block is 139,320 ticks, 139320 * 147 is
 * 20.5 million, and the whole thing fits in 32 bits with room to spare. The
 * divisor is a compile-time constant, so the compiler strength-reduces it to
 * a multiply and a shift (dsp/target/check.sh would refuse __udivdi3; this
 * is not that).
 *
 * The stamp itself is stored in TWELVE BITS of the note-queue entry --
 * bits 20..31, the only ones that were free -- as the tick counter shifted
 * right by FM1_STAMP_SHIFT. That costs nothing: no second array, no second
 * store, and the single-aligned-store publish the queue's ordering argument
 * rests on is untouched.
 *
 *   shift 7  =>  one stamp unit is 128 ticks = 5.33 us = 0.235 samples
 *                and 12 bits span 524,288 ticks = 21.8 ms = 3.76 blocks
 *
 * So the ARITHMETIC resolves to a quarter of a sample, and a difference of
 * two truncated stamps is wrong by at most one sample. The span matters as
 * much as the step: it has to cover more than one block (an event is always
 * drained one block after it was stamped) with enough margin left that an
 * event which is SEVERAL blocks late still reads as "too old" rather than
 * aliasing back into a plausible offset.
 *
 * WHAT ACTUALLY LIMITS THE ACCURACY is none of this. On the device a USB
 * MIDI event is stamped inside usb_poll, which runs from the 10 kHz timer
 * interrupt: its arrival time is known to 100 us, or 4.4 frames. The
 * conversion is twenty times finer than the thing it is converting, which is
 * where it should sit -- and 100 us against 5,804 us is the measurement that
 * matters.
 */
#ifndef FM1_CLOCK_H
#define FM1_CLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The free-running counter's rate, and the engine's frame rate. Both are
 * plain numbers -- a crystal frequency is not a copyrightable expression --
 * and both are checked against the ratio below by a static assertion in
 * fm1_drone.cc, so changing one without the other fails the build rather
 * than silently mis-timing every note. */
#ifndef FM1_TICK_HZ
#define FM1_TICK_HZ   24000000u
#endif
#ifndef FM1_SAMPLE_HZ
#define FM1_SAMPLE_HZ    44100u
#endif

/* 44100 / 24000000 in lowest terms. */
#define FM1_TS_NUM  147u
#define FM1_TS_DEN  80000u

/* How far the tick counter is shifted before it is stored in an event. */
#define FM1_STAMP_SHIFT 7
#define FM1_STAMP_BITS  12
#define FM1_STAMP_MASK  ((1u << FM1_STAMP_BITS) - 1u)

/* Ticks -> frames. Exact, 32-bit, no division by a runtime value.
 *
 * The caller must keep `ticks` below one wrap of the stamp field; everything
 * in the engine does, because the only caller subtracts two stamps that are
 * already masked to FM1_STAMP_BITS. */
static inline uint32_t fm1_ticks_to_frames(uint32_t ticks)
{
    return (ticks * FM1_TS_NUM) / FM1_TS_DEN;
}

/* The difference between two STORED stamps, in frames.
 *
 * Both arguments are the counter shifted by FM1_STAMP_SHIFT; only the low
 * FM1_STAMP_BITS of the difference are meaningful, which is also what makes
 * the counter's own 32-bit wrap (every 178.9 s) a non-event. */
static inline uint32_t fm1_stamp_frames(uint32_t later, uint32_t earlier)
{
    uint32_t d = (later - earlier) & FM1_STAMP_MASK;
    return fm1_ticks_to_frames(d << FM1_STAMP_SHIFT);
}

/* THE SEAM. Bound once, before any render, and read-only afterwards.
 *
 * Unbound it reads zero, which is the answer "this build has no clock" --
 * and a zero stamp against a zero block start is a zero offset, so an
 * unbound build is bit-for-bit the engine that had no sub-block timing at
 * all. Nothing has to be switched off. */
extern uint32_t (*fm1_clock)(void);

void fm1_clock_bind(uint32_t (*ticks)(void));

/* Read it, or 0 when nothing is bound. */
static inline uint32_t fm1_clock_now(void)
{
    return fm1_clock ? fm1_clock() : 0u;
}

#ifdef __cplusplus
}
#endif

#endif /* FM1_CLOCK_H */
