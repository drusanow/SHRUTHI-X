#!/bin/bash
# External EEPROM (24LC64) test of the SHRUTHI X firmware on simavr:
#  A  a chip full of foreign data gets formatted at power-on;
#  B  program change 58 loads user slot U25 from it (TWI reads);
#  C  a background save to U28 (started by poking Storage's write job)
#     lands in the chip (page writes, busy retries).
# Usage: sim/ext_test.sh [firmware.elf]
set -e
cd "$(dirname "$0")"
E=${1:-../dist/shruthi1_bass.elf}
T=exttest; mkdir -p $T
sym() { avr-nm -C $E | awk -v n="$1" '$0 ~ n {print $1; exit}' | sed 's/^0080//'; }
FAB=$(avr-nm -C $E | awk '/ FillAudioBuffer\(\)/{print $1}')
G=$(sym num_glitches_)
PATCH=$(sym 'bass::Engine::patch_$')
WSRC=$(sym 'Storage::write_src_$'); WADR=$(sym 'Storage::write_address_$')
WLEFT=$(sym 'Storage::write_left_$'); WEXT=$(sym 'Storage::write_external_$')
python3 - <<PY
import sys; sys.path.insert(0, '../tools')
import bass_presets as bp
open('$T/foreign.bin', 'wb').write(bytes([0x5a]) * 8192)
rows = {n: bp.patch_bytes(n, o) for n, d, o in bp.PRESETS}
open('$T/hoover.bin', 'wb').write(bytes(rows[__import__('os').environ.get('XPRESET', 'L-Hoover')]))
PY
fail=0
echo "A: format a chip with foreign data"
EXT=$T/foreign.bin EXTOUT=$T/a.bin ./fw_driver $E $FAB $G /dev/null 2.5 2>$T/a.err | tee $T/a.out
grep EXT $T/a.err
python3 - <<PY || fail=1
d = open('$T/a.bin', 'rb').read()
ok = d[0x1ff0] == ord('X') and all(d[s * 82 + 68] == 0xff for s in range(56))
print('ok   formatted' if ok else 'FAIL formatted')
d = bytearray(d); d[0:82] = open('$T/hoover.bin', 'rb').read()
open('$T/b_in.bin', 'wb').write(d)
raise SystemExit(0 if ok else 1)
PY
echo "B: program change 58 loads U25"
echo "2000 c0 3a" > $T/b.mid
EXT=$T/b_in.bin DUMP=$PATCH DUMPN=82 ./fw_driver $E $FAB $G $T/b.mid 2.5 2>$T/b.err | tee $T/b.out
python3 - <<PY || fail=1
dump = bytes(int(x, 16) for x in open('$T/b.err').read().split('DUMP')[1].split('\n')[0].split())
ok = dump == open('$T/hoover.bin', 'rb').read()
print('ok   U25 loaded' if ok else 'FAIL U25 loaded', dump[:12].hex(), dump[68:76])
raise SystemExit(0 if ok else 1)
PY
echo "C: background save to U28"
P=$((16#$PATCH + 0x800000)); P=$((16#$PATCH))
POKES="2300:$WSRC=$(printf %x $((P & 255))),$(printf %x $((16#$WSRC + 1)))=$(printf %x $((P >> 8))),$WADR=f6,$(printf %x $((16#$WADR + 1)))=0,$WEXT=1,$WLEFT=52" \
  EXT=$T/b_in.bin EXTOUT=$T/c.bin DUMP=$PATCH DUMPN=82 ./fw_driver $E $FAB $G $T/b.mid 3.0 2>$T/c.err | tee $T/c.out
grep EXT $T/c.err
python3 - <<PY || fail=1
dump = bytes(int(x, 16) for x in open('$T/c.err').read().split('DUMP')[1].split('\n')[0].split())
d = open('$T/c.bin', 'rb').read()
ok = d[246:246 + 82] == dump and d[0:82] == open('$T/hoover.bin', 'rb').read()
print('ok   U28 saved' if ok else 'FAIL U28 saved', d[246:258].hex(), dump[:12].hex())
raise SystemExit(0 if ok else 1)
PY
for f in a b c; do grep -o "glitches=[0-9]*" $T/$f.out | sed "s/^/$f /"; done
[ $fail = 0 ] && echo "all passed" || { echo FAILED; exit 1; }
