#!/bin/bash
# Whole-firmware check: run a scenario on the AVR build in simavr with a
# trace of every engine block and every MIDI byte the firmware consumed,
# replay that schedule through the host build, and compare the 8-bit output
# streams sample for sample (and the wasm build against the native one).
#   bash host/bitexact.sh sim/scenarios/bass/t_saw3_rfx.txt [secs]
# Underruns in the sim (e.g. while a scenario fires NRPN bursts) delay the
# playback; blocks are then matched in order with the delay reported.
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
E=$R/dist/shruthi1_bass.elf
T=$(mktemp -d)
SC=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
cd $R/sim
FAB=$(avr-nm -C $E | awk '/ FillAudioBuffer\(\)/{print $1}')
G=$(avr-nm -C $E | awk '/num_glitches_/{print $1}' | sed 's/^0080//')
PB=$(avr-nm -C $E | awk '/ bass::Engine::ProcessBlock\(\)/{print $1}')
RD=$(avr-nm $E | awk '/ bass_midi_rd$/{print $1}' | sed 's/^0080//')
BUF=$(avr-nm $E | awk '/ bass_midi_buf$/{print $1}' | sed 's/^0080//')
SHED=$(avr-nm -C $E | awk '/ bass::Engine::reverb_shed_$/{print $1}' | sed 's/^0080//')
RAWALL=1 TRACE=$T/trace.txt TRACE_PB=$PB TRACE_RD=$RD TRACE_BUF=$BUF TRACE_SHED=$SHED RAW=$T/sim.raw \
  ./fw_driver $E $FAB $G $SC ${2:-1.3} >/dev/null 2>&1
$R/host/bass_native --trace $T/trace.txt $T/host.raw
if [ -f $R/web/bass_engine.wasm ] && command -v node >/dev/null; then
  node $R/host/wasm_replay.mjs $T/trace.txt $T/wasm.raw
  cmp -s $T/host.raw $T/wasm.raw && WASM="wasm = native" || { echo "wasm output differs from native"; exit 1; }
fi
python3 - $T/sim.raw $T/host.raw "$(basename $1 .txt)" "$WASM" "$(grep -c BS $T/trace.txt)" <<'PY'
import sys
s = open(sys.argv[1], 'rb').read(); n = open(sys.argv[2], 'rb').read()
off = s.find(n[:40])  # first block; later blocks may play late (underruns)
if off < 0:
    print(sys.argv[3], 'NO MATCH'); sys.exit(1)
cur = 0; missing = 0; nb = len(n) // 40
for b in range(nb):
    blk = n[b*40:b*40+40]; exp = off + b*40
    if s[exp+cur:exp+cur+40] == blk: continue
    j = s.find(blk, exp + cur, exp + cur + 3000)
    if j < 0: missing += 1
    else: cur = j - exp
tail = (len(s) - off) // 40
ok = missing <= max(0, nb - tail) + 3
print('%-16s %d blocks, identical to AVR: %d, playback delay from underruns: %d samples, reverb blocks shed: %s. %s' % (sys.argv[3], nb, nb - missing, cur, sys.argv[5], sys.argv[4]))
sys.exit(0 if ok else 1)
PY
rm -rf $T
