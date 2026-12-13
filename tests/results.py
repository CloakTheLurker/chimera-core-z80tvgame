# results.py - reads what the test program left in the RAM domain dump
# (the harness's --dump-domain RAM file: the machine's $8000-$BFFF raw).
#
#   python3 results.py DUMP FIELD
#
# Fields (the program's result block at $8000):
#   chip    detected I/O chip: 0 = 8255, 1 = PIO path (PIO or TVG2)
#   loops   main-loop iterations counted (16-bit)
#   pad0    last raw byte read from port 0 (active low, bits 6-7 set)
#   pad1    last raw byte read from port 1
#   padAcc  every pressed bit ever seen on port 0, OR-accumulated
#   port2   last byte read back from port 2
#   vram    VRAM readback check: $A5 if video RAM read back as written
#   spk     speaker toggle state byte
import struct
import sys


def main():
    dump, field = sys.argv[1], sys.argv[2]
    data = open(dump, 'rb').read()
    if len(data) < 0x10:
        sys.exit('short dump')
    values = {
        'chip': data[0],
        'loops': struct.unpack_from('<H', data, 1)[0],
        'pad0': data[3],
        'pad1': data[4],
        'padAcc': data[5],
        'port2': data[6],
        'vram': data[7],
        'spk': data[8],
    }
    print(values[field])


if __name__ == '__main__':
    main()
