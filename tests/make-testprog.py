# make-testprog.py - the test program for the gate, machine code
# assembled here (a small assembler for the subset used below; no
# external assembler is needed to run the gate).
#
#   python3 make-testprog.py OUT.bin [nopad] > symbols.txt
#
# The program runs on all three variants (8255, Z80PIO, TV Game 2)
# through the usual startup probe, then loops forever:
#   - records which chip the probe detected at $8000
#   - counts main-loop iterations (16-bit) at $8001
#   - stores the raw pad bytes from ports 0 and 1 at $8003/$8004 and
#     accumulates every pressed bit seen on port 0 at $8005
#   - stores the port 2 readback at $8006 (the latch on the original
#     machine, $FF on the TV Game 2)
#   - checks VRAM reads back what was written ($A5 at $C100) at $8007
#   - echoes the inverted pad byte and the loop counter into VRAM so
#     the picture keeps changing, and toggles the speaker each loop
#     with a pad-dependent delay
# The "nopad" variant never reads ports 0/1 in its loop (the probe at
# startup still reads port 1), so every frame of it is a lag frame.
import re
import sys

RESULT = 0x8000


class Asm:
    def __init__(self):
        self.code = bytearray()
        self.labels = {}
        self.fixups = []   # (offset, kind, label) kind: 'jr' | 'abs' | 'call'

    @property
    def pc(self):
        return len(self.code)

    def emit(self, *bs):
        for b in bs:
            self.code.append(b & 0xff)

    def label(self, name):
        self.labels[name] = self.pc

    def abs16(self, label_or_value):
        if isinstance(label_or_value, str):
            self.fixups.append((self.pc, 'abs', label_or_value))
            self.emit(0, 0)
        else:
            self.emit(label_or_value & 0xff, (label_or_value >> 8) & 0xff)

    def forward(self, kind, label, extra=0):
        self.fixups.append((self.pc + extra, kind, label))

    def resolve(self):
        for off, kind, lab in self.fixups:
            target = self.labels[lab]
            if kind == 'abs':
                self.code[off] = target & 0xff
                self.code[off + 1] = (target >> 8) & 0xff
            elif kind == 'call':
                self.code[off] = target & 0xff
                self.code[off + 1] = (target >> 8) & 0xff
            elif kind == 'jr':
                rel = target - (off + 1)
                if not -128 <= rel <= 127:
                    raise ValueError('jr out of range to %s' % lab)
                self.code[off] = rel & 0xff


R8 = {'B': 0, 'C': 1, 'D': 2, 'E': 3, 'H': 4, 'L': 5, '(HL)': 6, 'A': 7}
R16 = {'BC': 0, 'DE': 1, 'HL': 2, 'SP': 3}
CC = {'NZ': 0, 'Z': 1, 'NC': 2, 'C': 3}
RPUSH = {'BC': 0, 'DE': 1, 'HL': 2, 'AF': 3}


def imm(tok):
    tok = tok.strip()
    if tok.startswith('$'):
        return int(tok[1:], 16)
    return int(tok, 0)


def assemble(src_lines, a):
    for raw in src_lines:
        line = raw.split(';')[0].strip()
        if not line:
            continue
        m = re.match(r'^([A-Za-z_][A-Za-z0-9_]*):(.*)$', line)
        if m:
            a.label(m.group(1))
            line = m.group(2).strip()
            if not line:
                continue
        up = line.upper()
        # JP START at the reset vector is written by hand in main()
        if up.startswith('DEFS '):
            a.emit(*([0] * imm(line[5:])))
        elif up == 'DI':
            a.emit(0xf3)
        elif up == 'NOP':
            a.emit(0x00)
        elif up == 'RET':
            a.emit(0xc9)
        elif up == 'CPL':
            a.emit(0x2f)
        elif up == 'LDIR':
            a.emit(0xed, 0xb0)
        elif up.startswith('LD SP,'):
            a.emit(0x31); a.abs16(imm(line[6:]))
        elif up.startswith('LD HL,'):
            a.emit(0x21); a.abs16(imm(line[6:]))
        elif up.startswith('LD BC,'):
            a.emit(0x01); a.abs16(imm(line[6:]))
        elif up.startswith('LD DE,'):
            a.emit(0x11); a.abs16(imm(line[6:]))
        elif up.startswith('LD (HL),'):
            a.emit(0x77)
        elif up.startswith('LD A,(HL)'):
            a.emit(0x7e)
        elif re.match(r'^LD A,\((\S+)\)$', up):
            a.emit(0x3a); a.abs16(imm(line[5:-1].strip('()')))
        elif re.match(r'^LD \((\S+)\),A$', up):
            a.emit(0x32); a.abs16(imm(line[4:line.index(')')].strip('()')))
        elif re.match(r'^LD A,\$', up) or re.match(r'^LD A,\d', up):
            a.emit(0x3e, imm(line[5:]))
        elif re.match(r'^LD ([A-Z]),([A-Z])$', up):
            d, s = R8[up[3]], R8[up[5]]
            a.emit(0x40 | (d << 3) | s)
        elif re.match(r'^LD ([A-Z]),\$', up) or re.match(r'^LD ([A-Z]),\d', up):
            a.emit(0x06 | (R8[up[3]] << 3), imm(line[5:]))
        elif up.startswith('INC ') and up[4:] in R16:
            a.emit(0x03 | (R16[up[4:]] << 4))
        elif up.startswith('DEC ') and up[4:] in R16:
            a.emit(0x0b | (R16[up[4:]] << 4))
        elif up.startswith('INC ') and up[4:] in R8:
            a.emit(0x04 | (R8[up[4:]] << 3))
        elif up.startswith('DEC ') and up[4:] in R8:
            a.emit(0x05 | (R8[up[4:]] << 3))
        elif up.startswith('XOR A'):
            a.emit(0xaf)
        elif up.startswith('XOR '):
            a.emit(0xee, imm(line[4:]))
        elif up.startswith('OR ') and up[3:] in R8:
            a.emit(0xb0 | R8[up[3:]])
        elif up.startswith('AND '):
            a.emit(0xe6, imm(line[4:]))
        elif up.startswith('CP '):
            a.emit(0xfe, imm(line[3:]))
        elif up.startswith('RES 0,'):
            a.emit(0xcb, 0x80 | R8[up[6:]])
        elif up.startswith('SET 0,'):
            a.emit(0xcb, 0xc0 | R8[up[6:]])
        elif up.startswith('IN A,('):
            a.emit(0xdb, imm(line[6:-1]))
        elif up.startswith('OUT ('):
            port = imm(line[5:line.index(')')])
            a.emit(0xd3, port)
        elif up.startswith('PUSH '):
            a.emit(0xc5 | (RPUSH[up[5:]] << 4))
        elif up.startswith('POP '):
            a.emit(0xc1 | (RPUSH[up[4:]] << 4))
        elif up.startswith('CALL '):
            a.emit(0xcd); a.forward('call', line[5:].strip(), 1); a.emit(0, 0)
            # fixup offset already points at the low byte (pc after opcode)
            a.fixups[-1] = (a.pc - 2, 'call', line[5:].strip())
        elif up.startswith('JP '):
            a.emit(0xc3); a.abs16(line[3:].strip())
        elif up.startswith('JR NZ,'):
            a.emit(0x20); a.forward('jr', line[6:].strip(), 0); a.emit(0)
        elif up.startswith('JR Z,'):
            a.emit(0x28); a.forward('jr', line[5:].strip(), 0); a.emit(0)
        elif up.startswith('JR C,'):
            a.emit(0x38); a.forward('jr', line[5:].strip(), 0); a.emit(0)
        elif up.startswith('JR NC,'):
            a.emit(0x30); a.forward('jr', line[6:].strip(), 0); a.emit(0)
        elif up.startswith('JR '):
            a.emit(0x18); a.forward('jr', line[3:].strip(), 0); a.emit(0)
        elif up.startswith('DJNZ '):
            a.emit(0x10); a.forward('jr', line[5:].strip(), 0); a.emit(0)
        else:
            raise ValueError('no encoding for: %r' % raw)
    a.resolve()
    return a


def build(nopad):
    a = Asm()
    # reset vector: JP START (assembled in pass below via label)
    a.emit(0xc3)
    a.abs16('START')
    a.emit(*([0] * (0x100 - 3)))

    def inp(port):
        return 'LD A,$FF' if nopad else 'IN A,(%s)' % port

    lines = [
        'START: DI',
        'LD SP,$C000',
        # clear $8000-$DFFF: zero byte then LDIR over the rest
        'XOR A',
        'LD HL,$8000',
        'LD (HL),A',
        'LD DE,$8001',
        'LD BC,$5FFF',
        'LDIR',
        # the startup probe: $90 to port 3, $AA to port 1, read port 1
        'LD A,$90',
        'OUT ($03),A',
        'LD A,$AA',
        'OUT ($01),A',
        'IN A,($01)',
        'CP $AA',
        'JR Z,det8255',
        'JR detPIO',
        'det8255: LD A,$55',
        'OUT ($01),A',
        'IN A,($01)',
        'CP $55',
        'JR NZ,detPIO',
        'LD A,$90',
        'OUT ($03),A',
        'LD A,0',
        'LD ($8000),A',
        'JR detDone',
        'detPIO: LD A,$4F',
        'OUT ($01),A',
        'LD A,$0F',
        'OUT ($03),A',
        'LD A,1',
        'LD ($8000),A',
        'detDone:',
        # VRAM readback probe (Isizu's Scramble Attacker does this)
        'LD A,$A5',
        'LD HL,$C100',
        'LD (HL),A',
        'LD A,(HL)',
        'LD ($8007),A',
        # picture corners of the rendered window ($C040..$DAB3)
        'LD A,$FF',
        'LD ($C040),A',
        'LD ($C055),A',
        'LD ($DA9E),A',
        'LD ($DAB3),A',
        'XOR A',
        'OUT ($02),A',
        'loop:',
        'LD HL,$8001',
        'INC (HL)',
        'JR NZ,nocarry',
        'INC HL',
        'INC (HL)',
        'nocarry:',
        inp('$00'),
        'LD ($8003),A',
        'CPL',
        'AND $3F',
        'LD B,A',
        'LD A,($8005)',
        'OR B',
        'LD ($8005),A',
        inp('$01'),
        'LD ($8004),A',
        'IN A,($02)',
        'LD ($8006),A',
        'LD A,($8003)',
        'CPL',
        'LD ($C050),A',
        'LD A,($8001)',
        'LD ($C060),A',
        'LD A,($8008)',
        'XOR $01',
        'LD ($8008),A',
        'OUT ($02),A',
        'LD A,($8003)',
        'LD B,A',
        'reload: LD C,$04',
        'delay: DEC C',
        'JR NZ,delay',
        'DEC B',
        'JR NZ,reload',
        'JR loop',
    ]
    start_pc = a.pc
    assemble(lines, a)
    for lab in ('loop', 'START'):
        print('%s=0x%04x' % (lab, a.labels[lab]))
    return bytes(a.code)


def main():
    if len(sys.argv) < 2:
        sys.exit('usage: make-testprog.py OUT.bin [nopad]')
    data = build(nopad=len(sys.argv) > 2 and sys.argv[2] == 'nopad')
    with open(sys.argv[1], 'wb') as f:
        f.write(data)


if __name__ == '__main__':
    main()
