# CAMMY

A generative MIDI controller for the M-VAVE FM-1, on fm1-base.

Two square-wave LFOs are summed into a CV. The CV is quantised to a selectable scale to pick a
pitch; the gate fires while the CV is positive. Note-on on the rising edge, note-off on the
falling edge, over USB-MIDI.

| File | What |
| --- | --- |
| `app.h` | The app's settings (name, block size, the store's objects) and its half of the contract with the platform |
| `app.c` | The app: the LFO engine, quantise + gate, MIDI out, input, screen, saving |
| `fm1.toml` | Build and site settings: name, package identity, USB names, tagline, source, licence |
| `words.tsv` | The screen reader's words (fm1-reader) |
| `tests/basic.txt` | Host simulator checks: the engine triggers, the controls, saving |
| `tests/screens.txt` | The manual's screenshots |
| `site/landing.md` | The site's landing page |

## Build

```bash
git submodule update --init --recursive
base/tools/setup_toolchain.sh
source "$EMSDK/emsdk_env.sh"

./build.sh --host          # host simulator
./build.sh --web           # browser emulator
./build.sh --release 0.1   # device package
```

Built on fm1-base (Charles Vestal) and felucca-bsp. MPL-2.0.