# CAMMY

CAMMY is a generative MIDI controller for the M-VAVE FM-1. Two square-wave LFOs are summed into a
CV; the CV is quantised to a selectable scale to pick a pitch, and the gate fires while the CV is
positive. Note and gate go out over USB-MIDI, so CAMMY can play your DAW or synth on its own — or
you can steer the LFOs live and shape the sequence as it runs.

![CAMMY at rest: the name and RUN at the top, the scope with the two square LFOs and their summed CV, then SCALE, OCT, GATE and the knob names](img/screen-ready.png "CAMMY at rest")

---

## Contents

1. Install
2. The screen
3. Controls
4. Saving
5. MIDI
6. Troubleshooting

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

- **Top row**: the name, RUN or STOP, and the note the gate is holding (or will fire next).
- **The scope**: the two square LFOs (amber LFO1, white LFO2), each sitting 0–5 V, and their summed
  0–10 V CV stepping between them; 0 V is the bottom line. A dot marks each place where the sum
  enters the upper half of its own range — those are the triggers. The marker on the right edge is
  the CV right now.
- **Scope row labels**: LFO1 and LFO2 rates in Hz, and the TRIG count since power-on.
- **Bottom**: the SCALE in use, the OCTave offset, the GATE rule and its state (HIGH/LOW), the
  SYNTH state, and the seven knob names. A knob's name lights for a moment after you turn it.

---

## 3. Controls

| Control | What it does |
| --- | --- |
| K1 | LFO1 rate, 0.1–20.0 Hz |
| K2 | LFO1 amount, 0–100% |
| K3 | LFO2 rate, 0.1–20.0 Hz |
| K4 | LFO2 amount, 0–100% |
| SELECT | the scale: CHROM, MAJOR, MINOR, PENT |
| ALGO | the gate rule: ANY, UPPER or TOP (see below) |
| PRESET | the note spread: 0–3 extra octaves scattered per trigger (see below) |
| K1 / K2 | the selected LFO pair's A: rate / amount |
| K3 / K4 | the selected LFO pair's B: rate / amount |
| LFO | add an LFO (up to 8) |
| FX | remove an LFO (down to 1) |
| SEL | cycle the LFO pair the K knobs edit |
| OCT- / OCT+ | the base octave, -2 to +2 |
| PLAY | run or stop the LFOs |
| EDIT | the internal synth on or off (its LED lit while on) |
| GLO | reset both LFOs' phase |
| SAVE | store the settings |
| the keys | light on the screen (sound comes from the internal synth or the MIDI out) |

The CV is the two 0–5 V squares summed, 0–10 V, spanning two octaves of the chosen scale from the
base note. Where the summed CV sits picks the degree. The gate rule is on ALGO:

- **ANY** — either LFO high. The loosest gate; long notes.
- **UPPER** — the sum in the upper half of its own range. With the amounts equal that is the
  both-high plateau; once the amounts differ, the louder LFO's high counts too. (This is also the
  old bipolar zero-cross rule, same thing seen from the other side.)
- **TOP** — both LFOs high, the sketch's dots. The strictest gate; short notes.

Two square waves only make four summed levels, so on their own the CV picks just four pitches and
the sequence can sound like a couple of notes on repeat. The **spread** (PRESET, 0–3) scatters
each trigger over that many extra octaves at random, so repeated triggers land on different
notes and the range opens up. 0 is the plain four-pitch behaviour; OCT- / OCT+ move the whole
range's base.

More LFOs make it more interesting: each extra square adds another summed level, so more pitches.
**LFO** adds one (up to 8), **FX** removes one (down to 1). The K knobs edit one pair at a time —
**SEL** cycles which pair (1-2, 3-4, 5-6, 7-8); the scope draws the selected pair's two LFOs as
thin traces under the summed CV, and the top row shows the pair's rates and the current page.

---

## 4. Saving

Changes mark SAVE lit. Press SAVE to store them; they come back at the next power-on. The saved
settings can also be kept as a file by the companion services.

---

## 5. MIDI

The FM-1 has no MIDI out jack — the TRS port is in only — but it sends MIDI over USB, and CAMMY
uses that: on each trigger a note-on (channel 1, velocity 100) with the quantised pitch, and a
note-off when the CV falls back negative. Point your DAW or synth at the FM-1's MIDI port and it
plays itself.

To hear it without any hardware, turn the internal synth on with EDIT: one Braids voice (a pluck
shape) takes the same note and gate as the MIDI out, through the FM-1's own output. EDIT toggles
it; its LED is lit while it is on.

---

## 6. Troubleshooting

- **No notes out**: check RUN is lit in the top row, and that your DAW is listening on the FM-1's
  USB-MIDI port.
- **Nothing moves**: GLO resets the phase; if the LFOs are at amount 0 the sum never leaves zero,
  so raise K2/K4.
- **The sequence is too fast or slow**: the rates are in Hz on the scope row; K1/K3 step by 0.25.