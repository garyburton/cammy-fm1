/* SPDX-License-Identifier: MIT
 *
 * The host's core id, for host targets that do NOT link the engine.
 *
 * `dsp/shared/fm1_core.h` declares `fm1_host_core_id` extern on a host, and
 * the only definition was in `engine/fm1_drone.cc`. That is fine for every
 * target that links the engine and fatal for the ones that link only the
 * vendored Mutable tree -- render_braids, bench_braids and the 96 kHz
 * reference build in scripts/compare-braids-ref.sh. All three stopped
 * linking the moment the per-core RNG patch made random.h call
 * fm1_core_id(), and nothing noticed, because scripts/check-all.sh does not
 * build any of them and the binaries already on disk were stale.
 *
 * Deliberately a separate TU and deliberately NOT in fm1_core.h: the header
 * is included from C and from C++, and from target builds where there is no
 * thread-local storage at all. A definition belongs in exactly one place
 * that only host link lines pull in.
 */
#include <stdint.h>

__thread uint32_t fm1_host_core_id;
