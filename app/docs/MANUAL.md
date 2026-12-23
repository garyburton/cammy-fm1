# CAMMY

CAMMY is **Cameron's Sequencer** on the M-VAVE FM-1 — a playable, self-running step sequencer
ported from the browser app. Four square-wave LFOs (Smudge, Hamish, Digby, Doris) sum into five
layers; each layer is quantised to your scale over 1–5 octaves. Mono plays the total, Poly plays
every layer. Only new notes fire, so the sequence breathes instead of stuttering. Notes go out
over USB-MIDI to your DAW or synth, and four timbres on an attack–release envelope sound them an
octave up through the FM-1 itself.

![CAMMY running: the stepped scope with note dots and the playhead, the LFO pair and scale below](img/screen-playing.png "CAMMY on the FM-1's screen")

---

## Contents

1. Install
2. The screen
3. Controls
4. The engine
5. Saving
6. MIDI and sound
7. Troubleshooting

---

## 1. Install

To try it first, open the emulator. It runs the same code in your browser, with sound.

To install it from the browser, use Chrome or Edge. Connect the FM-1 by USB, open the installer and
press Install. The browser asks once to allow MIDI, so allow it. Don't unplug the cable while it
writes.

To install it from a terminal, run `python3 tools/fm1_install.py cammy-VERSION.fwsc`.

To go back to the stock firmware, use the installer's last section, which writes M-VAVE's own
firmware back. For details, see felucca-bsp's `tools/fm1_rescue.sh`.

---

## 2. The screen

- **Top row**: the name, RUN or STOP, the tempo, and the last note fired.
- **The scope**: the next 32 sixteenths as stepped waves. The bright trace is the total (the note
  Mono plays); in Poly the three layer traces sit under it. A white dot marks each new note; the
  amber line is the playhead. MONO/POLY, RANGE and the TRIG count label the strip.
- **Bottom**: the LFO pair the K knobs edit (name, rate in steps or Hz, amount %), the PAIR page,
  the SCALE, the TRANSpose, SYNTH on/off, and the seven knob names. A knob's name lights for a
  moment after you turn it. With ENV on, the strip shows Attack, Release, Range and Tempo instead.

---

## 3. Controls

| Control | What it does |
| --- | --- |
| K1 / K2 | LFO A rate / amount |
| K3 / K4 | LFO B rate / amount |
| SEL | page the K knobs: pair 1-2 (Smudge/Hamish) or 3-4 (Digby/Doris) |
| ENV | the K knobs become Attack / Release / Range / Tempo |
| SELECT | tempo, 40–220 BPM |
| ALGO | range, 1–5 octaves (the whole stack spans it) |
| PRESET | scale presets: PENT, MAJOR, MINOR, CHROM |
| LFO / FX | LFO A / B of the page: Sync ↔ Free |
| ARP | Mono ↔ Poly |
| PLAY | run or stop (starting resets the sequence and the transpose) |
| GLO | restart the sequence from the top |
| EDIT | the internal synth on or off (its LED lit while on) |
| OCT- / OCT+ | transpose down / up a semitone (while playing) |
| HOME | transpose home to C |
| SAVE | store the settings |
| the keys | **stopped**: toggle that note in the scale (every octave at once); **playing**: transpose the whole scale to that note, taking effect on the next new note |

A rate is **Sync** — the LFO's cycle length in 16th steps (64, 48, 32, 24, 16, 12, 8, 6, 4, 3, 2),
low for the first half of the cycle then high — or **Free**, 0.05–12 Hz, running on its own clock.
Amount is 0–100% of that LFO's 12 semitones.

---

## 4. The engine

The four amounts sum; the running total after each LFO gives five layers (ground, then after LFO
1–4). Each layer becomes `quantise(C1 + round(sum × range / 4)) + transpose`. Quantise walks
outward from the raw pitch, taking the first note in your scale. The scale is yours: the keys
toggle pitch classes while stopped (at least one stays), PRESET jumps to a preset, and anything
else reads CUSTOM.

Only **new** notes fire — a note that stays in the layers sounds no retrigger. While playing, a
key (or OCT- / OCT+) sets a *pending* transpose that lands on the next new note; C is home.

Each note is one attack–release envelope, no sustain, so nothing can drone. Attack and Release
are 5 ms–3 s (ENV page, K1/K2). Mono stacks all four timbres on the one note; Poly gives each
layer's note its own timbre:

| LFO | Timbre | Character |
| --- | --- | --- |
| Smudge | sine | a high, hard, very short bleep (an octave up again) |
| Hamish | 25% pulse | a thin, reedy toy keyboard, with a 6 Hz vibrato |
| Digby | triangle | plain and round |
| Doris | sawtooth | the buzzy one, quieter |

Everything sounds an octave up so small speakers can play it. The port's engine is verified
tick-for-tick against the browser app (see `docs/PORT.md`).

---

## 5. Saving

Changes mark SAVE lit. Press SAVE to store them; they come back at the next power-on. The saved
settings can also be kept as a file by the companion services.

---

## 6. MIDI and sound

The FM-1 has no MIDI out jack — the TRS port is in only — but it sends MIDI over USB, and CAMMY
uses that: a note-on (channel 1, velocity 100) when a note fires, a note-off when it leaves the
layers or on Stop. Point your DAW or synth at the FM-1's MIDI port and it plays itself.

To hear it without any hardware, the internal synth is on by default (EDIT toggles it): the four
timbres render through the FM-1's own output, with a soft limiter taming overlapping tails. Stop
fades everything out, tails included.

---

## 7. Troubleshooting

- **No notes out**: check RUN in the top row, and that your DAW is listening on the FM-1's
  USB-MIDI port.
- **One note on repeat**: raise the amounts (K2/K4) or open the RANGE (ALGO) — with everything at
  amount 0 the sum never leaves the ground note.
- **Too fast or slow**: SELECT sets the tempo; Sync rates are in 16th steps, so they follow it.
- **A note you don't want**: stop, and tap its key to take it out of the scale.