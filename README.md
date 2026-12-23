# cammy-fm1

**Cameron's Sequencer** for the [M-VAVE FM-1](https://www.m-vave.com), built on
[fm1-base](https://github.com/charlesvestal/fm1-base) — the same toolchain as
[gmachine-fm1](https://github.com/garyburton/gmachine-fm1). A port of the browser app
(`Camerons Sequencer.html`); the assessment and mapping live in [docs/PORT.md](docs/PORT.md).

## The idea

Four **square-wave LFOs** — Smudge, Hamish, Digby, Doris — each **Sync** (a cycle of 2–64 sixteenth
steps) or **Free** (0.05–12 Hz), with an amount of 0–12 semitones. Their running total gives five
layers (ground, then after each LFO); each layer is **quantised to your scale** over **1–5 octaves**.
**Mono** plays the total; **Poly** plays every layer. Only **new notes fire**, and a pending
transpose (the keys while playing) lands on the next new note.

```
LFO1 ─┐
LFO2 ─┤            ┌─ layer 1 ─┐
LFO3 ─┼─ running ──┼─ layer 2 ─┼─ quantise(scale) ─► notes (mono: the total)
LFO4 ─┘   sums     ├─ layer 3 ─┤                     │
                   └─ total ───┘                     └─► USB-MIDI + the internal synth
```

Each note is one **attack–release envelope** (no sustain) with four timbres — a sine bleep, a
vibrato'd 25% pulse, triangle, saw — an octave up. Notes go out as **USB-MIDI** note-on/off to a
DAW or synth, and sound through the FM-1 itself (EDIT toggles the monitor).

The screen shows the stepped layers as a scope with note dots and a playhead — the browser's
picture.

## Controls

| Control | Action |
|---|---|
| **K1 / K2** | LFO A rate / amount (SEL pages pairs 1-2 / 3-4) |
| **K3 / K4** | LFO B rate / amount |
| **ENV** | K knobs become Attack / Release / Range / Tempo |
| **SELECT** | tempo 40–220 |
| **ALGO** | range 1–5 octaves |
| **PRESET** | scale presets PENT / MAJOR / MINOR / CHROM |
| **LFO / FX** | Sync ↔ Free for LFO A / B |
| **ARP** | Mono ↔ Poly |
| **PLAY / GLO** | run/stop · restart from the top |
| **OCT- / OCT+ / HOME** | transpose (pending while playing) · home to C |
| **EDIT / SAVE** | internal synth · store settings |
| keys | stopped: edit the scale · playing: transpose |

## Build

Same as gmachine-fm1:

```bash
git submodule update --init --recursive   # base/ → fm1-base, bsp/ → felucca-bsp
base/tools/setup_toolchain.sh             # pinned JieLi + AC79 SDK
source "$EMSDK/emsdk_env.sh"              # emscripten, for --web

./build.sh --host          # host simulator   → app/build/host/cammy_host
./build.sh --web           # browser emulator → app/build/emu/app.wasm
./build.sh --release 0.7   # device package   → app/build/cammy-0.7.fwsc
```

Verify the engine on the host simulator:

```bash
./app/build/host/cammy_host app/tests/basic.txt app/build/host
```

The engine is also checked tick-for-tick against the browser app's own JavaScript (mono, poly,
free LFOs, scale/range changes): identical note sequences, onsets within the simulator's scheduling
jitter. See docs/PORT.md.

## Status

v0.7 — Cameron's Sequencer: four sync/free square LFOs, five quantised layers, mono/poly,
pending transpose, scale editing on the keys, four timbres on AR envelopes, USB-MIDI note/on-off,
settings in flash. Host + web + device builds verified. Not yet flashed. The previous generative
CV/gate design (v0.1–v0.6) is in git history, tag `pre-cameron-port`.

Built on fm1-base (Charles Vestal) and felucca-bsp. MPL-2.0.