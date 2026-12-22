# cammy-fm1

A **generative MIDI controller** for the [M-VAVE FM-1](https://www.m-vave.com), built on
[fm1-base](https://github.com/charlesvestal/fm1-base) — the same toolchain as
[gmachine-fm1](https://github.com/garyburton/gmachine-fm1).

## The idea

Two **square-wave LFOs** sit at **0–5 V** each and sum to **0–10 V** — that sum is the **CV**. The
CV is **quantised to a selectable scale** to pick a pitch, and a **gate trigger** is derived from
the sum's position: while it is in the **upper half of its range** a note fires; when it falls
back, the note ends. The result is a self-playing, generative sequence you can steer with the
panel, sent out as **USB-MIDI** note/gate to a DAW or synth — or heard straight off the FM-1
through one internal Braids voice (EDIT).

```
LFO1 (square) ─┐
               ├─ sum ──► CV ──► quantise(scale) ──► note
LFO2 (square) ─┘         │
                         └─ sum in upper half ──► gate trigger (note on) / else (note off)
```

The screen shows the two square traces and their summed CV as a scope, with a trigger dot on each
positive plateau — the same picture as the original sketch.

## Controls

| Control | Action |
|---|---|
| **K1 / K2** | LFO1 rate / amount |
| **K3 / K4** | LFO2 rate / amount |
| **SELECT** | scale (CHROM / MAJOR / MINOR / PENT) |
| **PRESET** | base octave |
| **OCT- / OCT+** | transpose |
| **PLAY** | run / stop the LFOs |
| **GLO** | reset LFO phase |
| **SAVE** | store settings |
| keys | local square monitor of the gated note |

## MIDI

The FM-1 has **no MIDI out jack** (the TRS port is in only), but it **sends MIDI over USB**
(`plat_midi_send(pkt, TO_USB)`) and, when the firmware enables it, over **Bluetooth MIDI**. Cammy
sends note-on / note-off over USB-MIDI on channel 1 as the gate fires.

## Build

Same as gmachine-fm1:

```bash
git submodule update --init --recursive   # base/ → fm1-base, bsp/ → felucca-bsp
base/tools/setup_toolchain.sh             # pinned JieLi + AC79 SDK
source "$EMSDK/emsdk_env.sh"              # emscripten, for --host / --web

./build.sh --host          # host simulator   → app/build/host/cammy_host
./build.sh --web           # browser emulator → app/build/emu/app.wasm
./build.sh --release 0.1   # device package   → app/build/cammy-0.1.fwsc
```

Verify the engine on the host simulator:

```bash
./app/build/host/cammy_host app/build/verify.txt
```

## Status

v0.6 — up to 8 square LFOs (LFO adds, FX removes) summed to a CV, scale-quantised, gate on ALGO
(ANY/UPPER/TOP), note spread on PRESET, pair paging on SEL, USB-MIDI notes, plus one internal
Braids pluck voice (EDIT). Host + web + device builds verified. Not yet flashed.

Built on fm1-base (Charles Vestal) and felucca-bsp. MPL-2.0.