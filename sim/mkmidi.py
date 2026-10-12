import sys
# mkmidi.py out.txt "off=val,off=val,..." note
out, spec, note = sys.argv[1], sys.argv[2], int(sys.argv[3])
lines = []; t = int(__import__("os").environ.get("T0", "600"))
for kv in filter(None, spec.split(',')):
    off, val = [int(x) for x in kv.split('=')]
    v = val & 0xff
    msg = [0xB0, 99, 0, 0xB0, 98, off]
    if v > 127: msg += [0xB0, 6, 1]
    msg += [0xB0, 38, v & 0x7f]
    lines.append('%d %s' % (t, ' '.join('%02x' % b for b in msg))); t += int(__import__("os").environ.get("DT", "10"))
lines.append('%d 90 %02x 64' % (t + 20, note))
open(out, 'w').write('\n'.join(lines) + '\n')
