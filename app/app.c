/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Gary Burton */
/* Cammy: two square-wave LFOs summed into a "CV", quantised to a selectable scale, with a gate trigger derived
 * from the positive CV. Sends note/gate over USB-MIDI as a generative controller. One Braids voice is the
 * internal monitor (EDIT toggles it), fed the same note/gate. Part of the unity build
 * (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#define GM_BRAIDS 1
#include "fastmath.h"
#include "mi/gm_braids.h"

/* gate rules, ALGO selects. UPPER is the 0.3 rule (sum in the upper half of its own range,
 * which is exactly the old bipolar zero-cross); TOP is the sketch's dots (both LFOs high);
 * ANY is the loosest (either LFO high). */
enum { GATE_ANY = 0, GATE_UPPER = 1, GATE_TOP = 2, GATE_N };
static const char *const GATE_NAME[GATE_N] = {"ANY", "UPPER", "TOP"};

#define SET_MAGIC 0x434D4D35u            /* "CMM5": the settings record; another magic loads defaults */
typedef struct {
    uint32_t magic;
    int8_t octave;                       /* base octave offset, -2 .. +2 */
    uint8_t scale;                       /* index into SCALE_NAME */
    uint8_t run;                         /* 1: LFOs running (PLAY) */
    uint8_t synth;                       /* 1: internal Braids monitor on (EDIT) */
    uint8_t gmode;                       /* gate rule, GATE_* */
    uint8_t spread;                      /* 0..3 extra octaves scattered per trigger */
    uint8_t rsv[1];
} settings_t;
static settings_t set;
static uint8_t set_dirty;

/* LFO parameters, live (not stored): rate in Hz-ish, amount 0..1 */
typedef struct {
    float rate;                          /* cycles per second */
    float amount;                        /* 0..1 amplitude */
    float phase;                         /* 0..1 */
} lfo_t;
static lfo_t lfo[2];

/* scales: semitone offsets within one octave, from the base note */
static const int8_t SCALE_CHROM[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const int8_t SCALE_MAJ[] = {0, 2, 4, 5, 7, 9, 11};
static const int8_t SCALE_MIN[] = {0, 2, 3, 5, 7, 8, 10};
static const int8_t SCALE_PENT[] = {0, 3, 5, 7, 10};
static const int8_t *const SCALE_TBL[] = {SCALE_CHROM, SCALE_MAJ, SCALE_MIN, SCALE_PENT};
static const int SCALE_LEN[] = {12, 7, 7, 5};
static const char *const SCALE_NAME[] = {"CHROM", "MAJOR", "MINOR", "PENT"};
#define N_SCALES 4
/* the CV spans this many semitones of the chosen scale, low to high */
#define CV_SPAN_SEMI 24

static const char *const BTN_NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                         "PLAY", "REC", "OCT-", "OCT+"};
static const char *const ENC_NAME[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};

/* ------------------------------------------------------------------ engine --- */
/* one square LFO step, in volts: 0 or 5.0 * amount (each LFO sits 0-5 V, as on a real CV output) */
static float lfo_step(lfo_t *l, float sr)
{
    l->phase += l->rate / sr;
    if (l->phase >= 1.0f)
        l->phase -= 1.0f;
    return (l->phase < 0.5f ? 5.0f : 0.0f) * l->amount;
}

/* quantise a CV in [0,1] (0 V .. 10 V summed) to a MIDI note within the selected scale,
 * spanning CV_SPAN_SEMI from base */
static int32_t quantise(float u)
{
    const int8_t *sc = SCALE_TBL[set.scale];
    int len = SCALE_LEN[set.scale];
    float t = u;                                       /* 0..1 */
    int semi = (int)(t * (float)CV_SPAN_SEMI + 0.5f);
    if (semi < 0)
        semi = 0;
    if (semi > CV_SPAN_SEMI)
        semi = CV_SPAN_SEMI;
    /* walk the scale: find the degree whose semitone offset is <= semi, largest such */
    int32_t oct = semi / 12;
    int32_t within = semi % 12;
    int32_t best = 0;
    int i;
    for (i = 0; i < len; i++)
        if (sc[i] <= within)
            best = sc[i];
    /* if within is below the first degree, snap to the lowest degree an octave down */
    if (within < sc[0]) {
        best = sc[len - 1] - 12;
        oct -= 1;
    }
    int32_t base = 36 + 12 * (int32_t)set.octave;   /* C2-ish root */
    return base + 12 * oct + best;
}

/* gate + note state, shared between the audio interrupt (which computes cv) and the UI */
static volatile float cv_now;                    /* latest summed CV, -1..1 */
static volatile int32_t cv_note;                 /* current quantised note */
static volatile uint8_t gate_now;                /* 1 while cv > 0 */
static volatile uint32_t trig_count;             /* rising-edge count, for the screen and tests */

static void engine_reset(void)
{
    lfo[0].phase = 0.0f;
    lfo[1].phase = 0.5f;                         /* offset so they do not lock */
    cv_now = 0.0f;
    cv_note = quantise(0.5f);
    gate_now = 0;
}

/* the internal monitor: one Braids voice rendered into these, gated by a simple amp envelope */
static float mon_l[APP_BLOCK], mon_r[APP_BLOCK];
static float amp;
static float last_u1, last_u2;             /* LFO levels at the last sample, for a stopped gate rule */

/* xorshift32: the generative scatter, so repeated triggers don't land on the same pitch */
static uint32_t cammy_rng = 0x12345678u;
static uint32_t cammy_rnd(void)
{
    cammy_rng ^= cammy_rng << 13;
    cammy_rng ^= cammy_rng >> 17;
    cammy_rng ^= cammy_rng << 5;
    return cammy_rng;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i;
    float sr = 44100.0f;
    float gain = (float)master_q12 / 4096.0f;
    int32_t prev_gate = (int32_t)gate_now;
    for (i = 0; i < n; i++) {
        mon_l[i] = 0.0f;
        mon_r[i] = 0.0f;
    }
    if (set.synth)
        gm_braids_render(0, mon_l, mon_r, (int)n);
    for (i = 0; i < n; i++) {
        float cv, s, sum_v, u1, u2;
        if (set.run) {
            u1 = lfo_step(&lfo[0], sr);
            u2 = lfo_step(&lfo[1], sr);
            sum_v = u1 + u2;                                       /* 0..10 V */
            cv = sum_v * 0.1f;                                     /* 0..1 */
            last_u1 = u1;
            last_u2 = u2;
        } else {
            cv = cv_now;
            sum_v = cv * 10.0f;
            u1 = last_u1;
            u2 = last_u2;
        }
        cv_now = cv;
        /* gate rule, ALGO selects */
        if (set.gmode == GATE_ANY)
            gate_now = (sum_v > 0.0f) ? 1u : 0u;
        else if (set.gmode == GATE_TOP)
            gate_now = (u1 > 0.0f && u2 > 0.0f) ? 1u : 0u;
        else
            gate_now = (sum_v > 2.5f * (lfo[0].amount + lfo[1].amount)) ? 1u : 0u;
        if (gate_now && !prev_gate) {                          /* rising edge: trigger */
            cv_note = quantise(cv);
            if (set.spread)                                    /* scatter extra octaves per trigger */
                cv_note += 12 * (int32_t)(cammy_rnd() % (uint32_t)(set.spread + 1));
            trig_count++;
            /* note on over USB-MIDI (CIN 9 note-on, channel 0) */
            plat_midi_send(0x09u | 0x90u << 8 | (uint32_t)cv_note << 16 | 100u << 24, TO_USB);
            if (set.synth) {                                   /* and the internal voice */
                gm_braids_set_midi_note(0, cv_note);
                gm_braids_strike(0);
            }
        } else if (!gate_now && prev_gate) {                   /* falling edge: note off */
            plat_midi_send(0x08u | 0x80u << 8 | (uint32_t)cv_note << 16, TO_USB);
        }
        prev_gate = (int32_t)gate_now;
        /* amp envelope on the monitor: ~3 ms up, ~60 ms down */
        int g = (int)gate_now;
        amp += ((g ? 1.0f : 0.0f) - amp) * (g ? 0.0076f : 0.0004f);
        s = set.synth ? mon_l[i] * amp * 0.3f * gain : 0.0f;
        lr[2 * i] = (int32_t)(s * 8300000.0f);
        lr[2 * i + 1] = (int32_t)(s * 8300000.0f);
    }
}

void app_panic(void)
{
    gate_now = 0;
    cv_now = 0.0f;
}

/* --------------------------------------------------------------- settings --- */
static void settings_defaults(void)
{
    set.magic = SET_MAGIC;
    set.octave = 0;
    set.scale = 1;                           /* major */
    set.run = 1;
    set.synth = 1;                           /* internal monitor on by default */
    set.gmode = GATE_UPPER;
    set.spread = 2;                      /* scatter a couple of octaves by default */
    lfo[0].rate = 2.0f;
    lfo[0].amount = 1.0f;
    lfo[1].rate = 3.0f;
    lfo[1].amount = 0.7f;
}

static void settings_load(void)
{
    int loaded = plat_store_load(OBJ_SETTINGS, &set, sizeof set) == (int)sizeof set && set.magic == SET_MAGIC
                 && set.octave >= -2 && set.octave <= 2 && set.scale < N_SCALES && set.synth <= 1
                 && set.gmode < GATE_N && set.spread <= 3;
    if (!loaded)
        settings_defaults();          /* run defaults to 1 (running) */
}

void app_init(void)
{
    settings_load();
    engine_reset();
    gm_braids_init(44100.0f);
    gm_braids_voice_init(0);
    gm_braids_set_pitched_shape(0, GM_BRAIDS_PLUCKED);   /* a pluck per trigger: the sequence's shape */
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys, btn;
    uint8_t vel[NKEYS], prs[NKEYS];
    int32_t turns[NE];
    uint32_t turned_at[NE];
    uint8_t redraw;
    float lfo_trace[2][64];                   /* recent cv samples for the scope, per LFO + sum */
    uint8_t trace_i;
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
    text_cat(b, N[note % 12]);
    int_text(note / 12 - 1, o);
    text_cat(b, o);
}

/* a rate as "X.Y" (e.g. 2.0, 12.5) into b */
static void rate_text(float r, char *b)
{
    int32_t whole = (int32_t)r;
    int32_t frac = (int32_t)((r - (float)whole) * 10.0f + 0.5f);
    if (frac >= 10) {
        whole++;
        frac = 0;
    }
    b[0] = 0;
    int_text(whole, b);
    text_cat(b, ".");
    char f[2] = {(char)('0' + frac), 0};
    text_cat(b, f);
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

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {            /* keys: local monitor only (the controller's notes come from the LFOs) */
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            ui.vel[k] = (uint8_t)touch_vel(k);
            ui.prs[k] = 0;
            ui.redraw = 1;
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        char t[12];
        if (k == B_PLAY) {
            set.run = (uint8_t)!set.run;
            set_dirty = 1;
            app_say("RUN", set.run ? "ON" : "OFF");
        } else if (k == B_EDIT) {                              /* the internal Braids monitor */
            set.synth = (uint8_t)!set.synth;
            set_dirty = 1;
            app_say("SYNTH", set.synth ? "ON" : "OFF");
        } else if (k == B_GLO) {
            engine_reset();
            app_say("PHASE", "RESET");
        } else if (k == B_OCTDN || k == B_OCTUP) {
            int32_t o = clamp(set.octave + (k == B_OCTUP ? 1 : -1), -2, 2);
            if (o != set.octave) {
                set.octave = (int8_t)o;
                set_dirty = 1;
                int_text(set.octave, t);
                app_say("OCT", t);
            }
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
        char t[12];
        if ((e = plat_enc((int)k)) == 0)
            continue;
        ui.turns[k] += e;
        ui.turned_at[k] = plat_ms();
        ui.redraw = 1;
        if (k == EN_SELECT) {                                  /* scale */
            int s = (int)((set.scale + e) % N_SCALES);
            if (s < 0)
                s += N_SCALES;
            set.scale = (uint8_t)s;
            set_dirty = 1;
            app_say("SCALE", SCALE_NAME[set.scale]);
        } else if (k == EN_PRESET) {                            /* note spread, extra octaves */
            int32_t sp = clamp(set.spread + e, 0, 3);
            set.spread = (uint8_t)sp;
            set_dirty = 1;
            int_text(set.spread, t);
            app_say("SPREAD", t);
        } else if (k == EN_ALGO) {                              /* gate rule */
            int gm = (int)((set.gmode + e) % GATE_N);
            if (gm < 0)
                gm += GATE_N;
            set.gmode = (uint8_t)gm;
            set_dirty = 1;
            app_say("GATE", GATE_NAME[set.gmode]);
        } else if (k == EN_K1) {                                /* LFO1 rate */
            float r = lfo[0].rate + (float)e * 0.25f;
            lfo[0].rate = fm_clampf(r, 0.1f, 20.0f);
            rate_text(lfo[0].rate, t);
            app_say("LFO1 RATE", t);
        } else if (k == EN_K2) {                                /* LFO1 amount */
            float a = lfo[0].amount + (float)e * 0.05f;
            lfo[0].amount = fm_clampf(a, 0.0f, 1.0f);
            int_text((int32_t)(lfo[0].amount * 100), t);
            app_say("LFO1 AMT", t);
        } else if (k == EN_K3) {                                /* LFO2 rate */
            float r = lfo[1].rate + (float)e * 0.25f;
            lfo[1].rate = fm_clampf(r, 0.1f, 20.0f);
            rate_text(lfo[1].rate, t);
            app_say("LFO2 RATE", t);
        } else if (k == EN_K4) {                                /* LFO2 amount */
            float a = lfo[1].amount + (float)e * 0.05f;
            lfo[1].amount = fm_clampf(a, 0.0f, 1.0f);
            int_text((int32_t)(lfo[1].amount * 100), t);
            app_say("LFO2 AMT", t);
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
    plat_leds(btn | (set_dirty ? 1u << B_SAVE : 0u) | (set.synth ? 1u << B_EDIT : 0u), keys);
}

void app_input_only(void) { input(); }

/* draw the two 0-5 V square LFOs and their summed 0-10 V CV as a scope, with a trigger dot
 * where the sum enters the upper half of its range (the sketch: two squares summed, dots on
 * the positive plateaus) */
static void draw_scope(void)
{
    int32_t x;
    const int32_t W = 232, X0 = 4, BOT = 88, SPAN = 76;   /* 0 V at BOT, 10 V at BOT-SPAN */
    const float half = 2.5f * (lfo[0].amount + lfo[1].amount);
    int prev_pos = 0;
    float prev_sum = 0.0f;
    /* frame + the 0 V line */
    cv_rect(X0, 8, W, 84, C_LINE);
    cv_line(X0, BOT, X0 + W, BOT, C_LINE);
    for (x = 0; x < W; x++) {
        float t = (float)x / (float)W;
        float p1 = lfo[0].phase + t * 2.0f;          /* two cycles of the display window */
        float p2 = lfo[1].phase + t * 2.0f;
        float s1 = (p1 - (float)(int)p1 < 0.5f ? 5.0f : 0.0f) * lfo[0].amount;
        float s2 = (p2 - (float)(int)p2 < 0.5f ? 5.0f : 0.0f) * lfo[1].amount;
        float sum = s1 + s2;                          /* 0..10 V */
        int pos;
        if (set.gmode == GATE_ANY)
            pos = (sum > 0.0f);
        else if (set.gmode == GATE_TOP)
            pos = (s1 > 0.0f && s2 > 0.0f);
        else
            pos = (sum > half);
        int32_t y1 = BOT - (int32_t)(s1 * 0.1f * (float)SPAN);
        int32_t y2 = BOT - (int32_t)(s2 * 0.1f * (float)SPAN);
        int32_t ys = BOT - (int32_t)(sum * 0.1f * (float)SPAN);
        int32_t yp = BOT - (int32_t)(prev_sum * 0.1f * (float)SPAN);
        /* LFO squares, thin, rising from 0 V */
        cv_line(X0 + x, y1, X0 + x, y1 + 1, C_HI);
        cv_line(X0 + x, y2, X0 + x, y2 + 1, C_WHITE);
        /* summed CV step */
        cv_line(X0 + x, yp, X0 + x, ys, pos ? C_GRAY : C_DIM);
        /* trigger dot where the sum enters the upper half */
        if (pos && !prev_pos)
            cv_rect(X0 + x - 1, ys - 3, 3, 3, C_HI);
        prev_sum = sum;
        prev_pos = pos;
    }
    /* current CV marker on the right edge */
    int32_t yc = BOT - (int32_t)(cv_now * 10.0f * 0.1f * (float)SPAN);
    cv_rect(X0 + W - 3, yc - 2, 3, 4, gate_now ? C_HI : C_DIM);
}

static void draw(void)
{
    char t[24];
    uint32_t now = plat_ms();
    int32_t note = cv_note;
    /* header */
    cv_begin(240, 32, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(10, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], C_HI);
    } else {
        int32_t x = cv_text(10, 6, &FONT_B, APP_NAME, C_WHITE);
        cv_text(x + 8, 10, &FONT_XS, set.run ? "RUN" : "STOP", set.run ? C_HI : C_DIM);
    }
    if (note >= 0) {
        int32_t x;
        note_name(note, t);
        x = 230 - text_w(&FONT_B, t);
        cv_text(x, 6, &FONT_B, t, C_HI);
    }
    cv_blit(0, 0);
    /* scope: the two LFOs and the summed CV with the gate */
    cv_begin(240, 100, C_BLACK);
    draw_scope();
    cv_text(8, 4, &FONT_XS, "LFO1", C_HI);
    rate_text(lfo[0].rate, t);
    text_cat(t, "Hz");
    cv_text(44, 4, &FONT_XS, t, C_GRAY);
    cv_text(96, 4, &FONT_XS, "LFO2", C_WHITE);
    rate_text(lfo[1].rate, t);
    text_cat(t, "Hz");
    cv_text(132, 4, &FONT_XS, t, C_GRAY);
    cv_text(184, 4, &FONT_XS, "TRIG", C_GRAY);
    int_text((int32_t)(trig_count % 10000), t);
    cv_text(212, 4, &FONT_XS, t, C_HI);
    cv_blit(0, 36);
    /* controls: scale + octave + run, and the encoder values */
    cv_begin(240, 104, C_BLACK);
    cv_text(8, 6, &FONT_XS, "SCALE", C_GRAY);
    cv_text(56, 6, &FONT_XS, SCALE_NAME[set.scale], C_HI);
    cv_text(8, 26, &FONT_XS, "OCT", C_GRAY);
    int_text(set.octave, t);
    cv_text(40, 26, &FONT_XS, t, C_HI);
    cv_text(64, 26, &FONT_XS, "SPRD", C_GRAY);
    int_text(set.spread, t);
    cv_text(96, 26, &FONT_XS, t, C_HI);
    cv_text(8, 46, &FONT_XS, "GATE", C_GRAY);
    int g = (int)gate_now;
    char gt[16];
    text_cat(gt, GATE_NAME[set.gmode % GATE_N]);
    text_cat(gt, g ? " HIGH" : " LOW");
    cv_text(56, 46, &FONT_XS, gt, g ? C_HI : C_DIM);
    cv_text(8, 66, &FONT_XS, "SYNTH", C_GRAY);
    cv_text(56, 66, &FONT_XS, set.synth ? "ON" : "OFF", set.synth ? C_HI : C_DIM);
    int i;
    for (i = 0; i < NE; i++) {
        int32_t x = 120 + (int32_t)(i % 4u) * 30, y2 = 6 + (int32_t)(i / 4u) * 30;
        static const char *const ENC_SHORT[NE] = {"SEL", "ALG", "PRE", "K1", "K2", "K3", "K4"};
        int lit = ui.turned_at[i] && now - ui.turned_at[i] < 300u;
        cv_text(x, y2, &FONT_XS, ENC_SHORT[i], lit ? C_HI : C_GRAY);
    }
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
    static uint32_t last_gate, last_note;
    uint32_t now = plat_ms();
    input();
    /* the scope and gate light change continuously while running: redraw at ~30 Hz */
    if (set.run) {
        static uint32_t last_draw;
        if (now - last_draw >= 33) {
            last_draw = now;
            ui.redraw = 1;
        }
    }
    if (gate_now != last_gate || (uint32_t)cv_note != last_note) {
        last_gate = gate_now;
        last_note = (uint32_t)cv_note;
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
    set_dirty = 0;
    ui.redraw = 1;
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strncmp(what, "turns", 5))
        *got = ui.turns[atoi(what + 5) % NE];
    else if (!strcmp(what, "scale"))
        *got = set.scale;
    else if (!strcmp(what, "octave"))
        *got = set.octave;
    else if (!strcmp(what, "run"))
        *got = set.run;
    else if (!strcmp(what, "synth"))
        *got = set.synth;
    else if (!strcmp(what, "gmode"))
        *got = set.gmode;
    else if (!strcmp(what, "spread"))
        *got = set.spread;
    else if (!strcmp(what, "gate"))
        *got = (int)gate_now;
    else if (!strcmp(what, "note"))
        *got = cv_note;
    else if (!strcmp(what, "trig"))
        *got = (int)trig_count;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else
        return 0;
    return 1;
}
#endif