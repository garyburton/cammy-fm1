/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Gary Burton */
/* Cammy: Cameron's Sequencer, ported from the browser app (docs/PORT.md). Four square LFOs
 * (sync to 16th steps, or free Hz) sum into five layers, each quantised to a user scale over
 * 1-5 octaves; mono plays the total, poly every layer. Only new notes fire; keys set the scale
 * (stopped) or a pending transpose (playing). Four timbres per note on an AR envelope, an
 * octave up; notes also go out over USB-MIDI. Part of the unity build (device/unity.c,
 * host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"

#define NLFO 4
#define SUB 16                          /* ticks to a 16th, as the browser */
#define GROUND 36                       /* C1 */
#define SR 44100.0f
#define NVOICES 12
#define WAVE_TBL 1024

static const uint8_t PERIODS[11] = {64, 48, 32, 24, 16, 12, 8, 6, 4, 3, 2};   /* cycle in 16ths */
static const char *const LFO_NAME[NLFO] = {"SMUDGE", "HAMISH", "DIGBY", "DORIS"};
/* timbres: bit 0 sine (Smudge), 1 casio pulse (Hamish), 2 triangle (Digby), 3 saw (Doris) */
static const float LEVELS[4] = {1.0f, 0.7f, 1.0f, 0.45f};

#define SET_MAGIC 0x434D5331u           /* "CMS1": the settings record; another magic loads defaults */
typedef struct {
    uint8_t sync;                       /* 1: steps (rate indexes PERIODS), 0: free Hz (hz knob) */
    uint8_t rate;                       /* 0..10 */
    uint8_t hz;                         /* 0..30 */
    uint8_t amount;                     /* 0..12 */
} lfo_set_t;
typedef struct {
    uint32_t magic;
    lfo_set_t lfo[NLFO];
    uint16_t scale;                     /* 12-bit pitch-class mask */
    uint16_t bpm;                       /* 40..220 */
    uint8_t poly, range;                /* range 1..5 octaves */
    uint8_t env_a, env_r;               /* knobs 0..20 */
    int8_t transpose;
    uint8_t page;                       /* K knobs' pair: 0 = LFO 1-2, 1 = LFO 3-4 */
    uint8_t synth;                      /* internal monitor (EDIT) */
    uint8_t envpage;                    /* K knobs edit Attack/Release/Range/Tempo (ENV) */
    uint8_t run;
    uint8_t rsv[1];
} settings_t;
static settings_t set;
static uint8_t set_dirty;

/* scale presets: PENT is the browser's default [0,2,4,7,9] */
static const uint16_t SCALE_PRESET[4] = {661, 2741, 1453, 4095};
static const char *const PRESET_NAME[4] = {"PENT", "MAJOR", "MINOR", "CHROM"};

static const char *const BTN_NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                         "PLAY", "REC", "OCT-", "OCT+"};
static const char *const ENC_NAME[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};

/* ------------------------------------------------------------------ engine --- */
static uint32_t tick;                   /* ticks since Play */
static float tick_sec;                  /* 15/bpm/16 */
static float free_sec;                  /* seconds at the current tick: the free LFOs' anchor */
static float time_acc;                  /* samples' seconds toward the next tick */
static float hz_freq[NLFO];             /* free Hz, from the knob (recomputed on change) */
static int32_t transpose, pending;
static uint32_t held[4];                /* 128-bit set of sounding notes */
static uint32_t trig_count;
static volatile int32_t last_note = -1;

static float free_hz(int v) { return 0.05f * fm_exp2f((float)v * (7.9068906f / 30.0f)); }   /* 0.05..12 Hz */
static float env_sec(int v) { return 0.005f * fm_exp2f((float)v * (9.2288187f / 20.0f)); }  /* 5 ms..3 s */

static void tempo_update(void) { tick_sec = 15.0f / (float)set.bpm / (float)SUB; }

static int held_has(int n) { return n >= 0 && n < 128 && (held[n >> 5] & (1u << (n & 31))); }
static void held_add(int n) { if (n >= 0 && n < 128) held[n >> 5] |= 1u << (n & 31); }
static void held_clear(void) { held[0] = held[1] = held[2] = held[3] = 0; }

/* the browser's quantise: walk outward d = 0..11, v-d then v+d, first pitch class in the scale */
static int32_t quantise(int32_t v)
{
    int d;
    for (d = 0; d < 12; d++) {
        int32_t lo = v - d, hi = v + d;
        if (set.scale & (1u << (uint32_t)(((lo % 12) + 12) % 12)))
            return lo;
        if (set.scale & (1u << (uint32_t)(((hi % 12) + 12) % 12)))
            return hi;
    }
    return v;
}

/* one square LFO at tick t: low the first half of the cycle, then high */
static float lfo_value(int i, uint32_t t)
{
    const lfo_set_t *l = &set.lfo[i];
    if (l->sync) {
        uint32_t p = PERIODS[l->rate];
        return ((t / SUB) % p >= (p + 1) / 2) ? (float)l->amount : 0.0f;
    }
    float sec = free_sec + (float)((int32_t)t - (int32_t)tick) * tick_sec;   /* secondsAt, anchored */
    float ph = sec * hz_freq[i];
    return (ph - fm_floorf(ph) >= 0.5f) ? (float)l->amount : 0.0f;
}

/* the five layers: ground, then the running total after each LFO, quantised and transposed */
static void layers_at(uint32_t t, int32_t *out)
{
    float sum = 0.0f;
    int i;
    out[0] = quantise(GROUND) + transpose;
    for (i = 0; i < NLFO; i++) {
        sum += lfo_value(i, t);
        out[i + 1] = quantise(GROUND + (int32_t)fm_floorf(sum * (float)set.range / 4.0f + 0.5f)) + transpose;
    }
}

/* mono: the total only; poly: every layer, merging doubles. returns the count */
static int pick(const int32_t *layers, int32_t *notes)
{
    int n = 0, i, j;
    if (!set.poly) {
        notes[0] = layers[NLFO];
        return 1;
    }
    for (i = 0; i <= NLFO; i++) {
        for (j = 0; j < n; j++)
            if (notes[j] == layers[i])
                break;
        if (j == n)
            notes[n++] = layers[i];
    }
    return n;
}

/* ------------------------------------------------------------------- sound --- */
typedef struct {
    uint8_t active, waves;              /* timbre bitmask */
    uint32_t age, a_n, r_n;             /* samples: envelope attack, release */
    float phase[4], freq[4], level[4];
    float vib_ph;
} voice_t;
static voice_t voice[NVOICES];
static float casio_wave[WAVE_TBL];      /* the browser's 25% pulse: 15 harmonics, normalised */
static float fade = 1.0f;               /* Stop's fade, tau ~20 ms */
static uint32_t fade_age;               /* samples since Stop; voices cleared at 300 ms */
static uint8_t stopping;

static void casio_init(void)
{
    float peak = 0.0f;
    uint32_t i;
    int k;
    for (i = 0; i < WAVE_TBL; i++) {
        float x = (float)i / (float)WAVE_TBL, s = 0.0f;
        for (k = 1; k < 16; k++) {
            float re = fm_sinf((float)k * 1.5707963f) / (float)k;         /* sin(pi k/2)/k */
            float im = (1.0f - fm_cosf((float)k * 1.5707963f)) / (float)k;
            s += re * fm_cosf(6.2831853f * (float)k * x) + im * fm_sinf(6.2831853f * (float)k * x);
        }
        casio_wave[i] = s;
        if (fm_fabsf(s) > peak)
            peak = fm_fabsf(s);
    }
    if (peak > 0.0f)
        for (i = 0; i < WAVE_TBL; i++)
            casio_wave[i] /= peak;
}

static float casio_at(float ph)
{
    float f = ph * (float)WAVE_TBL;
    uint32_t i = (uint32_t)f;
    float t = f - (float)i;
    float a = casio_wave[i & (WAVE_TBL - 1)], b = casio_wave[(i + 1) & (WAVE_TBL - 1)];
    return a + (b - a) * t;
}

/* polyBLEP: the bandlimited edge correction for the saw */
static float blep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static void voices_clear(void)
{
    int i;
    for (i = 0; i < NVOICES; i++)
        voice[i].active = 0;
}

/* which timbres sound a note: mono stacks all four; poly the layers that match it, else sine */
static uint8_t waves_for(int32_t n, const int32_t *layers)
{
    uint8_t w = 0;
    int i;
    if (!set.poly)
        return 0x0F;
    for (i = 0; i < NLFO; i++)
        if (layers[i + 1] == n)
            w |= (uint8_t)(1u << i);
    return w ? w : 0x01;
}

static void note_on(int32_t n, uint8_t waves)
{
    int i, slot = -1;
    uint32_t oldest = 0;
    voice_t *v;
    float base;
    int nw = 0;
    for (i = 0; i < 4; i++)
        if (waves & (1u << i))
            nw++;
    for (i = 0; i < NVOICES; i++) {
        if (!voice[i].active) {
            slot = i;
            break;
        }
        if (voice[i].age >= oldest) {
            oldest = voice[i].age;
            slot = i;
        }
    }
    v = &voice[slot];
    v->active = 1;
    v->waves = waves;
    v->age = 0;
    v->a_n = (uint32_t)(env_sec(set.env_a) * SR);
    v->r_n = (uint32_t)(env_sec(set.env_r) * SR);
    if (v->a_n < 1) v->a_n = 1;
    if (v->r_n < 1) v->r_n = 1;
    v->vib_ph = 0.0f;
    base = 440.0f * fm_exp2f(((float)n + 12.0f - 69.0f) / 12.0f);   /* an octave up, as the browser */
    for (i = 0; i < 4; i++) {
        v->phase[i] = 0.0f;
        v->freq[i] = (i == 0 ? base * 2.0f : base) / SR;            /* Smudge another octave up */
        v->level[i] = LEVELS[i] / (float)nw;
    }
}

/* one sample of the synth: the voice pool, the AR envelope, the master soft limit */
static float synth_sample(void)
{
    float s = 0.0f;
    int i, w;
    for (i = 0; i < NVOICES; i++) {
        voice_t *v = &voice[i];
        float amp;
        if (!v->active)
            continue;
        if (v->age >= v->a_n + v->r_n) {
            v->active = 0;
            continue;
        }
        amp = v->age < v->a_n ? 0.3f * (float)v->age / (float)v->a_n
                              : 0.3f * (1.0f - (float)(v->age - v->a_n) / (float)v->r_n);
        for (w = 0; w < 4; w++) {
            float ph, osc, lvl;
            if (!(v->waves & (1u << w)))
                continue;
            ph = v->phase[w];
            lvl = v->level[w];
            if (w == 0) {                                   /* Smudge: the hard 50 ms bleep */
                float gate;
                osc = fm_sin_turns(ph);
                if (v->age < (uint32_t)(0.045f * SR))
                    gate = 1.0f;
                else if (v->age < (uint32_t)(0.05f * SR))
                    gate = 1.0f - (float)(v->age - (uint32_t)(0.045f * SR)) / (0.005f * SR);
                else
                    gate = 0.0f;
                lvl *= gate;
            } else if (w == 1) {                            /* Hamish: the toy pulse + vibrato */
                float cents = 8.0f * fm_sin_turns(v->vib_ph);
                float mult = fm_exp2f(cents * (1.0f / 1200.0f));
                osc = casio_at(ph);
                v->phase[w] = ph + v->freq[w] * mult;
                if (v->phase[w] >= 1.0f)
                    v->phase[w] -= 1.0f;
                s += osc * lvl * amp;
                continue;
            } else if (w == 2) {                            /* Digby: triangle */
                float t = ph + 0.25f;
                if (t >= 1.0f)
                    t -= 1.0f;
                osc = 2.0f * fm_fabsf(2.0f * t - 1.0f) - 1.0f;
            } else {                                        /* Doris: bandlimited saw */
                osc = 2.0f * ph - 1.0f - blep(ph, v->freq[w]);
            }
            v->phase[w] = ph + v->freq[w];
            if (v->phase[w] >= 1.0f)
                v->phase[w] -= 1.0f;
            s += osc * lvl * amp;
        }
        v->vib_ph += 6.0f / SR;
        if (v->vib_ph >= 1.0f)
            v->vib_ph -= 1.0f;
        v->age++;
    }
    return fm_tanhf(s * 0.8f);                              /* master 0.8, the compressor's stand-in */
}

/* --------------------------------------------------------------- sequencer --- */
static void midi_note(int32_t n, uint8_t on)
{
    if (n < 0 || n > 127)
        return;
    if (on)
        plat_midi_send(0x09u | 0x90u << 8 | (uint32_t)n << 16 | 100u << 24, TO_USB);
    else
        plat_midi_send(0x08u | 0x80u << 8 | (uint32_t)n << 16, TO_USB);
}

static void all_notes_off(void)
{
    int n;
    for (n = 0; n < 128; n++)
        if (held_has(n))
            midi_note(n, 0);
    held_clear();
}

/* one tick: the layers, the pending transpose, only new notes fire */
static void fire_tick(void)
{
    int32_t layers[NLFO + 1], notes[NLFO + 1];
    int n, i, j, fresh = 0;
    layers_at(tick, layers);
    n = pick(layers, notes);
    if (pending != transpose) {
        for (i = 0; i < n; i++)
            if (!held_has(notes[i])) {
                fresh = 1;
                break;
            }
        if (fresh) {
            transpose = pending;
            held_clear();
            layers_at(tick, layers);
            n = pick(layers, notes);
        }
    }
    for (i = 0; i < n; i++) {
        if (!held_has(notes[i])) {
            note_on(notes[i], waves_for(notes[i], layers));
            midi_note(notes[i], 1);
            last_note = notes[i];
            trig_count++;
        }
    }
    for (j = 0; j < 128; j++) {                             /* notes that left: note off (the MIDI extension) */
        if (held_has(j)) {
            for (i = 0; i < n; i++)
                if (notes[i] == j)
                    break;
            if (i == n)
                midi_note(j, 0);
        }
    }
    held_clear();
    for (i = 0; i < n; i++)
        held_add(notes[i]);
}

static void advance_tick(void)
{
    tick++;
    free_sec += tick_sec;
    fire_tick();
}

static void engine_start(void)
{
    tick = 0;
    free_sec = 0.0f;
    time_acc = 0.0f;
    transpose = pending = 0;
    held_clear();
    voices_clear();
    fade = 1.0f;
    stopping = 0;
    tempo_update();
    if (set.run)
        fire_tick();                       /* step 0 sounds at once, as the browser's first schedule */
}

static void engine_stop(void)
{
    all_notes_off();
    stopping = 1;
    fade_age = 0;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i;
    float gain = (float)master_q12 / 4096.0f;
    for (i = 0; i < n; i++) {
        float s;
        if (set.run) {
            time_acc += 1.0f / SR;
            while (time_acc >= tick_sec) {
                time_acc -= tick_sec;
                advance_tick();
            }
        }
        s = synth_sample();
        if (stopping) {                                     /* Stop: fade the tails, then clear */
            fade += (0.0f - fade) * (1.0f / (0.02f * SR));
            fade_age++;
            if (fade_age >= (uint32_t)(0.3f * SR)) {
                voices_clear();
                stopping = 0;
                fade = 0.0f;
            }
            s *= fade;
        }
        s *= gain;
        lr[2 * i] = (int32_t)(s * 8300000.0f);
        lr[2 * i + 1] = (int32_t)(s * 8300000.0f);
    }
}

void app_panic(void)
{
    voices_clear();
    fade = 0.0f;
    stopping = 0;
    held_clear();
}

/* --------------------------------------------------------------- settings --- */
static void settings_defaults(void)
{
    static const uint8_t RATE[NLFO] = {8, 4, 2, 6};
    static const uint8_t AMT[NLFO] = {4, 9, 7, 5};
    static const uint8_t HZ[NLFO] = {20, 15, 11, 24};
    int i;
    set.magic = SET_MAGIC;
    for (i = 0; i < NLFO; i++) {
        set.lfo[i].sync = 1;
        set.lfo[i].rate = RATE[i];
        set.lfo[i].hz = HZ[i];
        set.lfo[i].amount = AMT[i];
        hz_freq[i] = free_hz(HZ[i]);
    }
    set.scale = SCALE_PRESET[0];
    set.bpm = 110;
    set.poly = 0;
    set.range = 4;
    set.env_a = 0;
    set.env_r = 7;
    set.transpose = 0;
    set.page = 0;
    set.synth = 1;
    set.envpage = 0;
    set.run = 0;
}

static void settings_load(void)
{
    int i, loaded = plat_store_load(OBJ_SETTINGS, &set, sizeof set) == (int)sizeof set && set.magic == SET_MAGIC
                 && set.scale && set.scale <= 4095 && set.bpm >= 40 && set.bpm <= 220
                 && set.poly <= 1 && set.range >= 1 && set.range <= 5 && set.env_a <= 20 && set.env_r <= 20
                 && set.transpose >= -12 && set.transpose <= 24 && set.page <= 1 && set.synth <= 1
                 && set.envpage <= 1 && set.run <= 1;
    if (loaded)
        for (i = 0; i < NLFO; i++)
            if (set.lfo[i].sync > 1 || set.lfo[i].rate > 10 || set.lfo[i].hz > 30 || set.lfo[i].amount > 12)
                loaded = 0;
    if (!loaded) {
        settings_defaults();
        return;
    }
    for (i = 0; i < NLFO; i++)
        hz_freq[i] = free_hz(set.lfo[i].hz);
}

void app_init(void)
{
    settings_load();
    tempo_update();
    casio_init();
    set.run = 0;                       /* boot stopped, as the browser; PLAY starts */
    engine_start();
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys, btn;
    int32_t turns[NE];
    uint32_t turned_at[NE];
    uint8_t redraw;
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void note_name(int32_t note, char *b)
{
    static const char *const N[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char o[12];
    b[0] = 0;
    text_cat(b, N[((note % 12) + 12) % 12]);
    int_text(note / 12 - 1, o);
    text_cat(b, o);
}

/* a pitch class alone, as the browser's keyboard shows it (C is home) */
static void pc_name(int32_t pc, char *b)
{
    static const char *const N[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    b[0] = 0;
    text_cat(b, N[((pc % 12) + 12) % 12]);
}

static void ms_text(float sec, char *b)
{
    if (sec < 1.0f) {
        int_text((int32_t)(sec * 1000.0f + 0.5f), b);
        text_cat(b, "ms");
    } else {
        int_text((int32_t)sec, b);
        text_cat(b, ".");
        char f[2] = {(char)('0' + (int32_t)(sec * 10.0f) % 10), 0};
        text_cat(b, f);
        text_cat(b, "s");
    }
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
    if (ann_on()) {
        char t[48];
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void page_lfos(int *a, int *b)
{
    *a = set.page * 2;
    *b = *a + 1;
}

static const char *scale_name(void)
{
    int i;
    for (i = 0; i < 4; i++)
        if (set.scale == SCALE_PRESET[i])
            return PRESET_NAME[i];
    return "CUSTOM";
}

static void rate_say(int i)
{
    char t[16];
    if (set.lfo[i].sync) {
        int_text(PERIODS[set.lfo[i].rate], t);
        text_cat(t, " STEPS");
    } else {
        int_text((int32_t)(hz_freq[i] * 10.0f + 0.5f) / 10, t);
        text_cat(t, ".");
        char f[2] = {(char)('0' + (int32_t)(hz_freq[i] * 10.0f + 0.5f) % 10), 0};
        text_cat(t, f);
        text_cat(t, " HZ");
    }
    app_say("RATE", t);
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            int pc = (int)((53 + k) % 12);                  /* key 0 is F3 */
            if (set.run) {
                pending = pc;                               /* transpose on the next new note */
                char t[4];
                pc_name(pc, t);
                app_say("TRANSPOSE", t);
            } else {
                if (set.scale & (1u << pc)) {
                    if (set.scale != (1u << pc))            /* keep at least one note */
                        set.scale &= (uint16_t)~(1u << pc);
                } else {
                    set.scale |= (uint16_t)(1u << pc);
                }
                set_dirty = 1;
                app_say("SCALE", scale_name());
            }
            ui.redraw = 1;
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        char t[16];
        int ia, ib;
        page_lfos(&ia, &ib);
        if (k == B_PLAY) {
            set.run = (uint8_t)!set.run;
            set_dirty = 1;
            if (set.run)
                engine_start();
            else
                engine_stop();
            app_say(set.run ? "PLAY" : "STOP", "");
        } else if (k == B_SEL) {
            set.page = (uint8_t)!set.page;
            page_lfos(&ia, &ib);
            int_text(ia + 1, t);
            text_cat(t, "-");
            int_text(ib + 1, t + 2);
            app_say("PAIR", t);
        } else if (k == B_ENV) {
            set.envpage = (uint8_t)!set.envpage;
            app_say("KNOBS", set.envpage ? "OUTPUT" : "LFOS");
        } else if (k == B_LFO || k == B_FX) {
            int i = k == B_LFO ? ia : ib;
            set.lfo[i].sync = (uint8_t)!set.lfo[i].sync;
            set_dirty = 1;
            app_say(LFO_NAME[i], set.lfo[i].sync ? "SYNC" : "FREE");
        } else if (k == B_ARP) {
            set.poly = (uint8_t)!set.poly;
            set_dirty = 1;
            app_say("MODE", set.poly ? "POLY" : "MONO");
        } else if (k == B_EDIT) {
            set.synth = (uint8_t)!set.synth;
            set_dirty = 1;
            app_say("SYNTH", set.synth ? "ON" : "OFF");
        } else if (k == B_GLO) {
            set.run = 1;
            engine_start();
            app_say("PHASE", "RESET");
        } else if (k == B_OCTDN || k == B_OCTUP) {
            if (set.run) {
                pending = (pending + (k == B_OCTUP ? 1 : -1) + 12) % 12;
                char tn[4];
                pc_name(pending, tn);
                app_say("TRANSPOSE", tn);
            } else {
                app_say("TRANSPOSE", "WHILE PLAYING");
            }
        } else if (k == B_HOME) {
            pending = 0;
            if (!set.run)
                transpose = 0;
            app_say("TRANSPOSE", "C");
        } else if (k == B_SAVE) {
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else {
                app_say("SAVE", "FAILED");
            }
        } else {
            app_say("BUTTON", BTN_NAME[k]);
        }
    }
    for (k = 0; k < NE; k++) {
        char t[16];
        int ia, ib;
        if ((e = plat_enc((int)k)) == 0)
            continue;
        ui.turns[k] += e;
        ui.turned_at[k] = plat_ms();
        ui.redraw = 1;
        page_lfos(&ia, &ib);
        if (set.envpage && k >= EN_K1) {                    /* the output page: A, R, range, tempo */
            if (k == EN_K1) {
                set.env_a = (uint8_t)clamp(set.env_a + e, 0, 20);
                set_dirty = 1;
                ms_text(env_sec(set.env_a), t);
                app_say("ATTACK", t);
            } else if (k == EN_K2) {
                set.env_r = (uint8_t)clamp(set.env_r + e, 0, 20);
                set_dirty = 1;
                ms_text(env_sec(set.env_r), t);
                app_say("RELEASE", t);
            } else if (k == EN_K3) {
                set.range = (uint8_t)clamp(set.range + e, 1, 5);
                set_dirty = 1;
                int_text(set.range, t);
                app_say("RANGE", t);
            } else {
                set.bpm = (uint16_t)clamp(set.bpm + e, 40, 220);
                set_dirty = 1;
                tempo_update();
                int_text(set.bpm, t);
                app_say("TEMPO", t);
            }
            continue;
        }
        if (k == EN_SELECT) {
            set.bpm = (uint16_t)clamp(set.bpm + e, 40, 220);
            set_dirty = 1;
            tempo_update();
            int_text(set.bpm, t);
            app_say("TEMPO", t);
        } else if (k == EN_ALGO) {
            set.range = (uint8_t)clamp(set.range + e, 1, 5);
            set_dirty = 1;
            int_text(set.range, t);
            app_say("RANGE", t);
        } else if (k == EN_PRESET) {
            int i, cur = 0;
            for (i = 0; i < 4; i++)
                if (set.scale == SCALE_PRESET[i])
                    cur = i;
            set.scale = SCALE_PRESET[((cur + e) % 4 + 4) % 4];
            set_dirty = 1;
            app_say("SCALE", scale_name());
        } else if (k == EN_K1 || k == EN_K3) {              /* rate of pair A / B */
            int i = k == EN_K1 ? ia : ib;
            if (set.lfo[i].sync)
                set.lfo[i].rate = (uint8_t)clamp(set.lfo[i].rate + e, 0, 10);
            else {
                set.lfo[i].hz = (uint8_t)clamp(set.lfo[i].hz + e, 0, 30);
                hz_freq[i] = free_hz(set.lfo[i].hz);
            }
            set_dirty = 1;
            rate_say(i);
        } else if (k == EN_K2 || k == EN_K4) {              /* amount of pair A / B */
            int i = k == EN_K2 ? ia : ib;
            set.lfo[i].amount = (uint8_t)clamp(set.lfo[i].amount + e, 0, 12);
            set_dirty = 1;
            int_text(set.lfo[i].amount * 100 / 12, t);
            app_say("AMOUNT", t);
        } else {
            int_text(ui.turns[k], t);
            app_say(ENC_NAME[k], t);
        }
    }
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);
    {
        uint32_t lit = (set.run ? 1u << B_PLAY : 0u) | (set_dirty ? 1u << B_SAVE : 0u)
                     | (set.synth ? 1u << B_EDIT : 0u) | (set.poly ? 1u << B_ARP : 0u)
                     | (set.envpage ? 1u << B_ENV : 0u);
        int ia, ib;
        uint32_t klit = 0;
        page_lfos(&ia, &ib);
        if (set.lfo[ia].sync)
            lit |= 1u << B_LFO;
        if (set.lfo[ib].sync)
            lit |= 1u << B_FX;
        for (k = 0; k < NKEYS; k++) {                       /* the scale's pitch classes light */
            int pc = (int)((53 + k) % 12);
            if (set.scale & (1u << pc))
                klit |= 1u << k;
        }
        plat_leds(lit, klit);
    }
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------------------ screen --- */
/* the stepped scope: 32 16ths from the current page, the layers under the total, note dots,
 * the playhead — the browser's picture */
static void draw_scope(void)
{
    const int32_t W = 232, X0 = 4, H = 84;
    const uint32_t TICKS = 32 * SUB;
    uint32_t page = (tick / TICKS) * TICKS;
    int32_t prev[NLFO + 1], cur[NLFO + 1], prev_notes[NLFO + 1];
    int prev_n = 0, x, i, j;
    int32_t span = 12 * (int32_t)set.range;
    cv_rect(X0, 4, W, H, C_LINE);
    for (x = 0; x < W; x++) {
        uint32_t t = page + (uint32_t)((x * (int32_t)TICKS) / W);
        int32_t notes[NLFO + 1];
        int n;
        layers_at(t, cur);
        n = pick(cur, notes);
        for (i = 0; i <= NLFO; i++) {
            int32_t y = 8 + (H - 12) - (int32_t)(((float)(cur[i] - GROUND) / (float)span) * (float)(H - 12));
            int32_t yp = x ? 8 + (H - 12) - (int32_t)(((float)(prev[i] - GROUND) / (float)span) * (float)(H - 12)) : y;
            uint16_t c;
            if (y < 6) y = 6;
            if (y > H + 2) y = H + 2;
            if (yp < 6) yp = 6;
            if (yp > H + 2) yp = H + 2;
            if (i == NLFO)
                c = C_HI;
            else if (!set.poly)
                c = C_DIM;
            else
                c = i == 1 ? C_AMB : i == 2 ? C_GRAY : C_DIM;
            if (set.poly || i == NLFO) {
                cv_line(X0 + x, yp, X0 + x, y, c);
                if (x)
                    cv_line(X0 + x - 1, y, X0 + x, y, c);
            }
        }
        for (j = 0; j < n; j++) {                           /* a new note: a dot */
            int had = 0;
            for (i = 0; i < prev_n; i++)
                if (prev_notes[i] == notes[j])
                    had = 1;
            if (!had) {
                int32_t y = 8 + (H - 12) - (int32_t)(((float)(notes[j] - GROUND) / (float)span) * (float)(H - 12));
                if (y < 6) y = 6;
                if (y > H + 2) y = H + 2;
                cv_rect(X0 + x - 1, y - 1, 3, 3, C_WHITE);
            }
        }
        for (i = 0; i <= NLFO; i++)
            prev[i] = cur[i];
        for (i = 0; i < n; i++)
            prev_notes[i] = notes[i];
        prev_n = n;
    }
    if (set.run) {                                          /* the playhead */
        int32_t xp = X0 + (int32_t)(((tick - page) * (uint32_t)W) / TICKS);
        cv_line(xp, 5, xp, H + 3, C_AMB);
    }
}

static void draw(void)
{
    char t[24];
    uint32_t now = plat_ms();
    int ia, ib, i;
    page_lfos(&ia, &ib);
    /* header */
    cv_begin(240, 32, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(10, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], C_HI);
    } else {
        int32_t x = cv_text(10, 6, &FONT_B, APP_NAME, C_WHITE);
        cv_text(x + 8, 10, &FONT_XS, set.run ? "RUN" : "STOP", set.run ? C_HI : C_DIM);
        cv_text(120, 10, &FONT_XS, "BPM", C_GRAY);
        int_text(set.bpm, t);
        cv_text(146, 10, &FONT_XS, t, C_HI);
    }
    if (last_note >= 0) {
        note_name(last_note, t);
        int32_t x = 230 - text_w(&FONT_B, t);
        cv_text(x, 6, &FONT_B, t, C_HI);
    }
    cv_blit(0, 0);
    /* scope */
    cv_begin(240, 100, C_BLACK);
    draw_scope();
    cv_text(8, 2, &FONT_XS, set.poly ? "POLY" : "MONO", C_HI);
    cv_text(48, 2, &FONT_XS, "RANGE", C_GRAY);
    int_text(set.range, t);
    cv_text(84, 2, &FONT_XS, t, C_HI);
    cv_text(104, 2, &FONT_XS, "TRIG", C_GRAY);
    int_text((int32_t)(trig_count % 10000), t);
    cv_text(136, 2, &FONT_XS, t, C_HI);
    cv_blit(0, 36);
    /* controls */
    cv_begin(240, 104, C_BLACK);
    if (set.envpage) {
        cv_text(8, 6, &FONT_XS, "ATTACK", C_GRAY);
        ms_text(env_sec(set.env_a), t);
        cv_text(56, 6, &FONT_XS, t, C_HI);
        cv_text(120, 6, &FONT_XS, "RELEASE", C_GRAY);
        ms_text(env_sec(set.env_r), t);
        cv_text(176, 6, &FONT_XS, t, C_HI);
        cv_text(8, 26, &FONT_XS, "RANGE", C_GRAY);
        int_text(set.range, t);
        cv_text(56, 26, &FONT_XS, t, C_HI);
        cv_text(120, 26, &FONT_XS, "TEMPO", C_GRAY);
        int_text(set.bpm, t);
        cv_text(176, 26, &FONT_XS, t, C_HI);
    } else {
        for (i = 0; i < 2; i++) {
            int li = i == 0 ? ia : ib;
            int32_t y = 6 + i * 20;
            cv_text(8, y, &FONT_XS, LFO_NAME[li], C_GRAY);
            if (set.lfo[li].sync) {
                int_text(PERIODS[set.lfo[li].rate], t);
                text_cat(t, "ST");
            } else {
                int_text((int32_t)(hz_freq[li] * 10.0f + 0.5f) / 10, t);
                text_cat(t, ".");
                char f[2] = {(char)('0' + (int32_t)(hz_freq[li] * 10.0f + 0.5f) % 10), 0};
                text_cat(t, f);
                text_cat(t, "HZ");
            }
            cv_text(64, y, &FONT_XS, t, set.lfo[li].sync ? C_HI : C_AMB);
            int_text(set.lfo[li].amount * 100 / 12, t);
            text_cat(t, "%");
            cv_text(110, y, &FONT_XS, t, C_HI);
        }
        cv_text(150, 6, &FONT_XS, "PAIR", C_GRAY);
        int_text(set.page + 1, t);
        cv_text(184, 6, &FONT_XS, t, C_HI);
        cv_text(150, 26, &FONT_XS, "SCALE", C_GRAY);
        cv_text(190, 26, &FONT_XS, scale_name(), C_HI);
    }
    cv_text(8, 50, &FONT_XS, "SCALE", C_GRAY);
    cv_text(48, 50, &FONT_XS, scale_name(), C_HI);
    cv_text(104, 50, &FONT_XS, "TRANS", C_GRAY);
    {
        static const char *const N[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        int32_t pc = ((set.run ? pending : transpose) % 12 + 12) % 12;
        cv_text(144, 50, &FONT_XS, N[pc], C_HI);
    }
    cv_text(184, 50, &FONT_XS, "SYNTH", C_GRAY);
    cv_text(220, 50, &FONT_XS, set.synth ? "ON" : "OFF", set.synth ? C_HI : C_DIM);
    for (i = 0; i < NE; i++) {
        int32_t x = 120 + (int32_t)(i % 4u) * 30, y2 = 70 + (int32_t)(i / 4u) * 18;
        static const char *const ENC_SHORT[NE] = {"SEL", "ALG", "PRE", "K1", "K2", "K3", "K4"};
        int lit = ui.turned_at[i] && now - ui.turned_at[i] < 300u;
        cv_text(x, y2, &FONT_XS, ENC_SHORT[i], lit ? C_HI : C_GRAY);
    }
    cv_text(8, 70, &FONT_XS, "ENV", C_GRAY);
    cv_text(32, 70, &FONT_XS, set.envpage ? "OUT" : "LFO", set.envpage ? C_HI : C_DIM);
    cv_blit(0, 140);
}

void app_ui_init(void)
{
    touch_on(1);
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_note_drawn;
    static uint32_t last_draw;
    uint32_t now = plat_ms();
    input();
    if (set.run && now - last_draw >= 33) {                 /* the scope moves while running */
        last_draw = now;
        ui.redraw = 1;
    }
    if ((uint32_t)last_note != last_note_drawn) {
        last_note_drawn = (uint32_t)last_note;
        ui.redraw = 1;
    }
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    if (ui.redraw) {
        ui.redraw = 0;
        draw();
    }
}

/* ------------------------------------------------------------ companion --- */
int app_file_busy(void) { return 0; }
void app_file_changed(uint32_t obj)
{
    if (obj != OBJ_SETTINGS)
        return;
    settings_load();
    tempo_update();
    set_dirty = 0;
    ui.redraw = 1;
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    int i;
    if (!strncmp(what, "turns", 5))
        *got = ui.turns[atoi(what + 5) % NE];
    else if (!strcmp(what, "run"))
        *got = set.run;
    else if (!strcmp(what, "note"))
        *got = last_note;
    else if (!strcmp(what, "trig"))
        *got = (int)trig_count;
    else if (!strcmp(what, "scale"))
        *got = set.scale;
    else if (!strcmp(what, "bpm"))
        *got = set.bpm;
    else if (!strcmp(what, "poly"))
        *got = set.poly;
    else if (!strcmp(what, "range"))
        *got = set.range;
    else if (!strcmp(what, "transpose"))
        *got = transpose;
    else if (!strcmp(what, "pending"))
        *got = pending;
    else if (!strcmp(what, "synth"))
        *got = set.synth;
    else if (!strcmp(what, "page"))
        *got = set.page;
    else if (!strcmp(what, "envpage"))
        *got = set.envpage;
    else if (!strcmp(what, "enva"))
        *got = set.env_a;
    else if (!strcmp(what, "envr"))
        *got = set.env_r;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "tick"))
        *got = (int)tick;
    else if (!strcmp(what, "voices")) {
        int n = 0;
        for (i = 0; i < NVOICES; i++)
            if (voice[i].active)
                n++;
        *got = n;
    } else if (!strncmp(what, "lfo", 3) && what[3] >= '0' && what[3] <= '3') {
        i = what[3] - '0';
        if (!strcmp(what + 4, "sync"))
            *got = set.lfo[i].sync;
        else if (!strcmp(what + 4, "rate"))
            *got = set.lfo[i].rate;
        else if (!strcmp(what + 4, "hz"))
            *got = set.lfo[i].hz;
        else if (!strcmp(what + 4, "amount"))
            *got = set.lfo[i].amount;
        else
            return 0;
    } else
        return 0;
    return 1;
}
#endif