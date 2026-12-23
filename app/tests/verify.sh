#!/usr/bin/env bash
# Fidelity check: the firmware's USB-MIDI note-ons vs the browser app's own engine (node).
#   ./app/tests/verify.sh          (needs node, and a host build: ./build.sh --host)
# Four scenarios — mono, poly, free LFOs, major scale at range 2 — 400 steps each at 110 BPM.
# The note sequences must match exactly; onsets may differ by the host simulator's scheduling
# jitter (a fraction of a tick), never drift.
set -euo pipefail
cd "$(dirname "$0")/../.."
HOST=app/build/host/cammy_host
[ -x "$HOST" ] || { echo "build the host first: ./build.sh --host"; exit 1; }
command -v node >/dev/null || { echo "node is needed for the browser engine"; exit 1; }
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
python3 - "$TMP" <<'EOF'
import json, sys
tmp = sys.argv[1]
lfos = [dict(sync=True, rate=r, hz=h, amount=a) for r, h, a in
        [(8, 20, 4), (4, 15, 9), (2, 11, 7), (6, 24, 5)]]
free = [dict(l, sync=False) for l in lfos]
pent, major = [0, 2, 4, 7, 9], [0, 2, 4, 5, 7, 9, 11]
scen = {
    'mono':   (dict(lfos=lfos, scale=pent, bpm=110, poly=False, range=4), ""),
    'poly':   (dict(lfos=lfos, scale=pent, bpm=110, poly=True, range=4), "tap ARP\n"),
    'free':   (dict(lfos=free, scale=pent, bpm=110, poly=False, range=4),
               "tap LFO\ntap FX\ntap SEL\ntap LFO\ntap FX\ntap SEL\n"),
    'major2': (dict(lfos=lfos, scale=major, bpm=110, poly=True, range=2),
               "turn PRESET 1\nturn ALGO -2\ntap ARP\n"),
}
for name, (cfg, pre) in scen.items():
    json.dump(cfg, open(f'{tmp}/{name}.json', 'w'))
    open(f'{tmp}/{name}.txt', 'w').write(f"wait 600\n{pre}tap PLAY\nwait 3410\ntap PLAY\nwait 400\n")
EOF
fail=0
for name in mono poly free major2; do
  mkdir -p "$TMP/$name.out"
  node app/tests/browser-engine.js "$TMP/$name.json" > "$TMP/$name.browser"
  "$HOST" "$TMP/$name.txt" "$TMP/$name.out" >/dev/null
  python3 - "$TMP" "$name" <<'EOF' || fail=1
import json, re, sys
tmp, name = sys.argv[1], sys.argv[2]
b = json.load(open(f'{tmp}/{name}.browser'))
fw = [(int(m.group(1)), int(m.group(2), 16)) for m in
      (re.match(r'(\d+) ms: 90 ([0-9A-F]{2}) 64', l) for l in open(f'{tmp}/{name}.out/midi_out.txt')) if m]
cfg = json.load(open(f'{tmp}/{name}.json'))
tick = 15 / cfg['bpm'] / 16 * 1000
seq = [n for _, n in b] == [n for _, n in fw]
err = max((abs(s - (ms - fw[0][0]) / tick) for (s, _), (ms, _) in zip(b, fw)), default=99)
ok = seq and err < 1.0
print(f"{name:8} events {len(b)}/{len(fw)}  sequence {'OK' if seq else 'DIFF'}  max onset err {err:.2f} ticks  {'PASS' if ok else 'FAIL'}")
sys.exit(0 if ok else 1)
EOF
done
exit $fail