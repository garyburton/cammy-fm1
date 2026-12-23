# Cameron's Sequencer — assessment and port

Source: `Camerons Sequencer.html` (single-file browser app, Web Audio API).
Port: this firmware, v0.7. The browser app's engine is reproduced tick-for-tick;
the panel, screen and sound are adapted to the FM-1.

## What the browser app does

**Clock.** Time is counted in *ticks*, 16 to a 16th note (`SUB = 16`); a tick is
`15 / bpm / 16` seconds (tempo 40–220 BPM). A 20 ms `setInterval` schedules notes
0.1 s ahead on the AudioContext clock. Synced LFOs only change on whole 16th
steps; free LFOs run in seconds and can change at any tick.

**Four square LFOs** (Smudge, Hamish, Digby, Doris). Each is either *Sync* —
period chosen from `{64,48,32,24,16,12,8,6,4,3,2}` 16ths, low for the first half
of the cycle then high — or *Free* — 0.05–12 Hz (`0.05·240^(knob/30)`), high when
the fractional phase ≥ 0.5. Amount is 0–12. A tempo change re-anchors the free
LFOs' seconds clock so they stay smooth.

**Pitch.** The four amounts sum; the running total after each LFO gives five
layers `[0, +LFO1, +LFO2, +LFO3, +LFO4]`. Each layer becomes
`quantise(36 + round(sum·range/4)) + transpose` — ground C1, `range` 1–5 octaves
spanning the whole stack. `quantise` walks outward d = 0…11 semitones, checking
`v−d` then `v+d`, and takes the first note whose pitch class is in the scale.
The scale is a user-editable set of pitch classes (default major pentatonic
0,2,4,7,9); the keyboard toggles classes while stopped.

**Mono / Poly.** Mono plays only the total; Poly plays every layer, merging
duplicates. Only *new* notes fire (a `held` set); a note that stays sounds no
retrigger. While playing, keys set a *pending* transpose that takes effect on
the next new note (C is home); Play resets transpose to 0.

**Sound.** Each note is one attack–release envelope (no sustain, nothing can
drone): linear ramp to 0.3 over `a`, back to 0 over `r`; both knobs map
`0.005·600^(v/20)` s (5 ms–3 s). Which oscillators sound a note: Mono stacks all
four timbres; Poly gives each layer's note its own timbre (a note no layer
matches borrows sine). Timbres, each with a fixed level divided by the count:

| Name | Wave | Level | Extra |
|---|---|---|---|
| Smudge | sine | 1.0 | octave up; hard 50 ms bleep (peak to 45 ms, gone at 50 ms) |
| Hamish | "casio" 25% pulse | 0.7 | 15-harmonic PeriodicWave; 6 Hz vibrato, ±8 cents |
| Digby | triangle | 1.0 | — |
| Doris | sawtooth | 0.45 | — |

Every note sounds an octave up (`440·2^((n+12−69)/12)`) for small speakers.
Master gain 0.8 into a DynamicsCompressor (tames overlapping tails). Stop fades
the bus (τ ≈ 20 ms) and starts a new one. Settings persist in localStorage.

**Screen.** A stepped scope: the layer traces (Poly) under the total, note dots
where a new note fires, a playhead; pages of 32/64 16ths.

## The port

**Engine** (`app.c`): the same tick clock, run sample-accurate inside
`app_render` (the audio interrupt) instead of a JS lookahead loop — a tick
advances when its `15/bpm/16` seconds of samples have passed. Same PERIODS,
same free-Hz curve, same anchor behaviour (a seconds accumulator re-anchored by
tempo changes), same outward quantise, same five layers, same held-set firing
and pending transpose. Defaults are the browser's (rates 8/4/2/6, amounts
4/9/7/5, pentatonic, 110 BPM, range 4, A 0 / R 7).

**Sound**: a 12-voice pool renders the four timbres directly — sine via
`fm_sin_turns` (octave up, 50 ms bleep), Hamish from a wavetable built at boot
from the browser's exact 15-harmonic Fourier coefficients (normalised), triangle,
and a polyBLEP sawtooth (the browser's oscillators are bandlimited; naive saw
aliases). Vibrato is ±8 cents at 6 Hz on Hamish. The AR envelope, per-timbre
levels, octave-up and 0.8 master are the browser's; the compressor is stood in
for by a `tanh` soft limiter. Stop fades τ ≈ 20 ms and clears after 300 ms.
Braids is gone — the app renders its own voices.

**MIDI** (the FM-1's reason to exist): note-on over USB-MIDI channel 1 when a
note fires; note-off when it leaves the held set or on Stop (the browser has no
MIDI — this is the controller extension). The internal synth is the monitor,
EDIT toggles it.

**Panel** (the browser's 8+ knobs and keyboard onto 4 K knobs, 3 encoders,
14 buttons, 27 keys):

| Control | Action |
|---|---|
| K1 / K2 | LFO A rate / amount (SEL pages pairs 1-2 / 3-4) |
| K3 / K4 | LFO B rate / amount |
| ENV | K knobs become Attack / Release / Range / Tempo |
| SELECT | tempo 40–220 |
| ALGO | range 1–5 octaves |
| PRESET | scale presets PENT / MAJOR / MINOR / CHROM |
| LFO / FX | Sync↔Free for LFO A / B of the page |
| ARP | Mono ↔ Poly |
| PLAY | run / stop (start resets tick and transpose) |
| GLO | restart the sequence from tick 0 |
| EDIT | internal synth on/off |
| OCT- / OCT+ | transpose ∓1 semitone (pending while playing) |
| HOME | transpose home (C) |
| SAVE | store settings |
| keys | stopped: toggle that pitch class in the scale; playing: pending transpose |

**Screen**: header (name, run state, last note, BPM), the stepped scope with
layer traces, note dots and playhead, and a controls strip (page LFOs, scale,
range, A/R, transpose, mode).

**Kept**: settings in flash (SAVE, companion file), screen-reader words, host
simulator tests, web emulator, device package. **Cleared**: the old generative
CV/gate design (v0.1–v0.6, in git history and tag `pre-cameron-port`), its
Braids vendoring, manual screenshots and words.