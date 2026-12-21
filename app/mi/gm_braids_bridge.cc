/* SPDX-License-Identifier: MIT
 * Bridge: BraidsVoice → C API for GMACHINE (float render path). */
#include "gm_braids.h"
#include "fm1_braids.h"

#include <math.h>

#if !defined(__PI32V2__) && !defined(FM1_TARGET_PI32V2)
/* Host thread-local core id for stmlib::Random (see mi/shared/fm1_core.h). */
__thread uint32_t fm1_host_core_id;
#define GM_BRAIDS_POOL
#else
/* MacroOscillator delay lines are ~17KB/voice — keep out of .bss (RAM cap 96KB). */
#define GM_BRAIDS_POOL __attribute__((section(".pool")))
#endif

static fm1::BraidsVoice g_voice[GM_BRAIDS_VOICES] GM_BRAIDS_POOL;
static int16_t g_tmp[256] GM_BRAIDS_POOL;

static const braids::MacroOscillatorShape kPitched[] = {
    braids::MACRO_OSC_SHAPE_CSAW,
    braids::MACRO_OSC_SHAPE_MORPH,
    braids::MACRO_OSC_SHAPE_SAW_SUB,
    braids::MACRO_OSC_SHAPE_SAW_SYNC,
    braids::MACRO_OSC_SHAPE_FM,
    braids::MACRO_OSC_SHAPE_SAW_SWARM,
    braids::MACRO_OSC_SHAPE_PLUCKED,
    braids::MACRO_OSC_SHAPE_HARMONICS,
};

static const braids::MacroOscillatorShape kDrum[] = {
    braids::MACRO_OSC_SHAPE_KICK,
    braids::MACRO_OSC_SHAPE_SNARE,
    braids::MACRO_OSC_SHAPE_CYMBAL,
    braids::MACRO_OSC_SHAPE_STRUCK_DRUM,
    braids::MACRO_OSC_SHAPE_STRUCK_BELL,
};

static const char *const kPitchedName[] = {
    "CSAW", "MORPH", "SAW SUB", "SYNC", "FM", "SWARM", "PLUCK", "HARM"
};
static const char *const kDrumName[] = {
    "KICK", "SNARE", "HAT/CYM", "STR DRUM", "STR BELL"
};

extern "C" void gm_braids_init(float /*sample_rate_hz*/)
{
    for (int i = 0; i < GM_BRAIDS_VOICES; i++)
        g_voice[i].Init();
}

extern "C" void gm_braids_voice_init(int v)
{
    if (v < 0 || v >= GM_BRAIDS_VOICES) return;
    g_voice[v].Init();
}

extern "C" void gm_braids_set_pitched_shape(int v, int shape)
{
    if (v < 0 || v >= GM_BRAIDS_VOICES) return;
    if (shape < 0) shape = 0;
    if (shape >= GM_BRAIDS_PITCHED_N) shape = GM_BRAIDS_PITCHED_N - 1;
    g_voice[v].set_shape(kPitched[shape]);
}

extern "C" void gm_braids_set_drum_shape(int v, int shape)
{
    if (v < 0 || v >= GM_BRAIDS_VOICES) return;
    if (shape < 0) shape = 0;
    if (shape >= GM_BRAIDS_DRUM_N) shape = GM_BRAIDS_DRUM_N - 1;
    g_voice[v].set_shape(kDrum[shape]);
}

extern "C" void gm_braids_set_midi_note(int v, int note)
{
    if (v < 0 || v >= GM_BRAIDS_VOICES) return;
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    g_voice[v].set_pitch(fm1::pitch_from_midi(note));
}

extern "C" void gm_braids_set_timbre_color(int v, int timbre, int color)
{
    if (v < 0 || v >= GM_BRAIDS_VOICES) return;
    if (timbre < 0) timbre = 0;
    if (timbre > 32767) timbre = 32767;
    if (color < 0) color = 0;
    if (color > 32767) color = 32767;
    g_voice[v].set_parameters((int16_t)timbre, (int16_t)color);
}

extern "C" void gm_braids_strike(int v)
{
    if (v < 0 || v >= GM_BRAIDS_VOICES) return;
    g_voice[v].Strike();
}

extern "C" void gm_braids_render(int v, float *out_l, float *out_r, int n)
{
    if (v < 0 || v >= GM_BRAIDS_VOICES || n <= 0) return;
    int done = 0;
    while (done < n) {
        int chunk = n - done;
        if (chunk > 256) chunk = 256;
        g_voice[v].Render(g_tmp, (size_t)chunk);
        for (int i = 0; i < chunk; i++) {
            float s = (float)g_tmp[i] * (1.0f / 32768.0f);
            if (out_l) out_l[done + i] += s;
            if (out_r) out_r[done + i] += s;
        }
        done += chunk;
    }
}

extern "C" const char *gm_braids_pitched_name(int shape)
{
    if (shape < 0 || shape >= GM_BRAIDS_PITCHED_N) return "?";
    return kPitchedName[shape];
}

extern "C" const char *gm_braids_drum_name(int shape)
{
    if (shape < 0 || shape >= GM_BRAIDS_DRUM_N) return "?";
    return kDrumName[shape];
}
