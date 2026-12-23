# CAMMY

CAMMY is **Cameron's Sequencer** on the M-VAVE FM-1: four square-wave LFOs sum into five layers,
quantised to your scale over 1–5 octaves. Mono plays the total, Poly every layer; only new notes
fire. Notes go out over USB-MIDI to your DAW or synth, and four timbres on an attack–release
envelope sound them an octave up through the FM-1 itself.

![CAMMY running: the stepped scope with note dots and the playhead](manual/img/screen-playing.png "CAMMY on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk, and the installer can put M-VAVE's own firmware back.

- [Try it in the browser](emu/). It runs the same code as the FM-1, so you don't need one.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- The [Manual](manual/) explains the screen, the controls, the engine, saving and MIDI.
- [Download {{PKG}}](firmware/{{PKG}}) to use the command-line installer: `python3 tools/fm1_install.py {{PKG}}`.
- The [Source](https://github.com/garyburton/cammy-fm1) is under MPL-2.0. It's built on fm1-base and
  felucca-bsp, which come from Felucca by Leo Kuroshita, Hügelton Instruments.

M-VAVE and FM-1 are trademarks of their owners. CAMMY is not affiliated with M-VAVE.