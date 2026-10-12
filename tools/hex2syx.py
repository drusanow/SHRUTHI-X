"""Python 3 port of avril's hex2sysex (--syx --obsolete_manufacturer_id),
matching Shruthi-1 firmware update files byte for byte."""
import sys

def load_hex(path):
    mem = {}
    base = 0
    for line in open(path):
        line = line.strip()
        if not line.startswith(':'):
            continue
        n = int(line[1:3], 16); addr = int(line[3:7], 16); typ = int(line[7:9], 16)
        data = bytes.fromhex(line[9:9 + 2 * n])
        if typ == 0:
            for i, b in enumerate(data):
                mem[base + addr + i] = b
        elif typ == 2:
            base = int.from_bytes(data, 'big') << 4
        elif typ == 4:
            base = int.from_bytes(data, 'big') << 16
    size = max(mem) + 1
    return bytes(mem.get(i, 0xff) for i in range(size))

def nibblize(block):
    out = bytearray()
    for b in list(block) + [sum(block) % 256]:
        out += bytes([b >> 4, b & 0x0f])
    return bytes(out)

def hex2syx(hex_path, syx_path, page_size=128):
    data = load_hex(hex_path)
    page = page_size * 2
    head = b'\xf0\x00\x20\x77' + (2).to_bytes(2, 'big')
    out = bytearray()
    for i in range(0, len(data), page):
        block = data[i:i + page]
        block += b'\x00' * (page - len(block))
        out += head + b'\x7e\x00' + nibblize(block) + b'\xf7'
    out += head + b'\x7f\x00' + b'\xf7'
    open(syx_path, 'wb').write(out)
    return len(data), len(out)

if __name__ == '__main__':
    print(hex2syx(sys.argv[1], sys.argv[2]))
