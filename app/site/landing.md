# CAMMY

CAMMY is a generative MIDI controller for the M-VAVE FM-1: two square-wave LFOs sit at 0–5 V each
and sum to 0–10 V; the summed CV is quantised to a selectable scale, and the gate fires while the
sum is in the upper half of its range — note and gate go out over USB-MIDI to your DAW or synth.

![CAMMY while running: the two square LFO traces and their summed CV with a trigger dot on the positive plateau](manual/img/screen-playing.png "CAMMY on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk, and the installer can put M-VAVE's own firmware back.

- [Try it in the browser](emu/). It runs the same code as the FM-1, so you don't need one.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- The [Manual](manual/) explains the screen, the controls, saving and MIDI.
- [Download {{PKG}}](firmware/{{PKG}}) to use the command-line installer: `python3 tools/fm1_install.py {{PKG}}`.
- The [Source](https://github.com/garyburton/cammy-fm1) is under MPL-2.0. It's built on fm1-base and
  felucca-bsp, which come from Felucca by Leo Kuroshita, Hügelton Instruments.

M-VAVE and FM-1 are trademarks of their owners. CAMMY is not affiliated with M-VAVE.