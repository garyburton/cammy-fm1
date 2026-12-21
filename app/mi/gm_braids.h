/* C API for vendored Braids (MIT). Safe to include from app.c / gm_core.c. */
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    GM_BRAIDS_CSAW = 0,
    GM_BRAIDS_MORPH,
    GM_BRAIDS_SAW_SUB,
    GM_BRAIDS_SAW_SYNC,
    GM_BRAIDS_FM,
    GM_BRAIDS_SAW_SWARM,
    GM_BRAIDS_PLUCKED,
    GM_BRAIDS_HARMONICS,
    GM_BRAIDS_PITCHED_N
};

enum {
    GM_BRAIDS_KICK = 0,
    GM_BRAIDS_SNARE,
    GM_BRAIDS_CYMBAL,
    GM_BRAIDS_STRUCK_DRUM,
    GM_BRAIDS_STRUCK_BELL,
    GM_BRAIDS_DRUM_N
};

#define GM_BRAIDS_VOICES 8

void gm_braids_init(float sample_rate_hz);
void gm_braids_voice_init(int v);
void gm_braids_set_pitched_shape(int v, int shape); /* GM_BRAIDS_* pitched */
void gm_braids_set_drum_shape(int v, int shape);    /* GM_BRAIDS_* drum */
void gm_braids_set_midi_note(int v, int note);      /* 0..127 */
void gm_braids_set_timbre_color(int v, int timbre, int color); /* 0..32767 */
void gm_braids_strike(int v);
void gm_braids_render(int v, float *out_l, float *out_r, int n); /* mono→both, float -1..1 */

const char *gm_braids_pitched_name(int shape);
const char *gm_braids_drum_name(int shape);

#ifdef __cplusplus
}
#endif
