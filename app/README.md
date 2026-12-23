# CAMMY

Cameron's Sequencer for the M-VAVE FM-1, on fm1-base (the port: ../docs/PORT.md).

Four square LFOs sum into five layers, quantised to a user scale over 1–5 octaves; mono plays the
total, poly every layer, only new notes fire. Four timbres on an AR envelope sound an octave up;
notes also go out over USB-MIDI.

| File | What |
| --- | --- |
| `app.h` | The app's settings (name, block size, the store's objects) and its half of the contract with the platform |
| `app.c` | The app: the tick engine, quantise + layers, the voice pool, MIDI out, input, screen, saving |
| `fm1.toml` | Build and site settings: name, package identity, USB names, tagline, source, licence |
| `words.tsv` | The screen reader's words (fm1-reader) |
| `tests/basic.txt` | Host simulator checks: the engine, the controls, saving |
| `tests/screens.txt` | The manual's screenshots |
| `docs/MANUAL.md` | The manual |
| `site/landing.md` | The site's landing page |

## Build

```bash
git submodule update --init --recursive
base/tools/setup_toolchain.sh
source "$EMSDK/emsdk_env.sh"

./build.sh --host          # host simulator
./build.sh --web           # browser emulator
./build.sh --release 0.7   # device package
```

Built on fm1-base (Charles Vestal) and felucca-bsp. MPL-2.0.