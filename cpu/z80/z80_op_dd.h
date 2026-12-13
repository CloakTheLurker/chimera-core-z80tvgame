/*
Portable ZX-Spectrum emulator.
Copyright (C) 2001-2010 SMT, Dexus, Alone Coder, deathsoft, djdron, scor

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

/* DD prefix opcodes */

#ifndef	__Z80_OP_DD_H__
#define	__Z80_OP_DD_H__

#pragma once

void Opx09() { // add ix,bc
	memptr = ix+1;
	qw = 1, f = (f & ~(NF | CF | F5 | F3 | HF));
	qw = 1, f |= (((ix & 0x0FFF) + (bc & 0x0FFF)) >> 8) & 0x10; /* HF */
	ix = (ix & 0xFFFF) + (bc & 0xFFFF);
	if (ix & 0x10000) qw = 1, f |= CF;
	qw = 1, f |= (xh & (F5 | F3));
	t += 7;
}
void Opx19() { // add ix,de
	memptr = ix+1;
	qw = 1, f = (f & ~(NF | CF | F5 | F3 | HF));
	qw = 1, f |= (((ix & 0x0FFF) + (de & 0x0FFF)) >> 8) & 0x10; /* HF */
	ix = (ix & 0xFFFF) + (de & 0xFFFF);
	if (ix & 0x10000) qw = 1, f |= CF;
	qw = 1, f |= (xh & (F5 | F3));
	t += 7;
}
void Opx21() { // ld ix,nnnn
	xl = Read(pc++);
	xh = Read(pc++);
}
void Opx22() { // ld (nnnn),ix
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	Write(adr, xl);
	Write(adr+1, xh);
}
void Opx23() { // inc ix
	ix++;
	t += 2;
}
void Opx24() { // inc xh
	inc8(xh);
}
void Opx25() { // dec xh
	dec8(xh);
}
void Opx26() { // ld xh,nn
	xh = Read(pc++);
}
void Opx29() { // add ix,ix
	memptr = ix+1;
	qw = 1, f = (f & ~(NF | CF | F5 | F3 | HF));
	qw = 1, f |= ((ix >> 7) & 0x10); /* HF */
	ix = (ix & 0xFFFF)*2;
	if (ix & 0x10000) qw = 1, f |= CF;
	qw = 1, f |= (xh & (F5 | F3));
	t += 7;
}
void Opx2A() { // ld ix,(nnnn)
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	xl = Read(adr);
	xh = Read(adr+1);
}
void Opx2B() { // dec ix
	ix--;
	t += 2;
}
void Opx2C() { // inc xl
	inc8(xl);
}
void Opx2D() { // dec xl
	dec8(xl);
}
void Opx2E() { // ld xl,nn
	xl = Read(pc++);
}
void Opx34() { // inc (ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	byte v = Read(memptr);
	inc8(v);
	t += 1;
	Write(memptr, v);
}
void Opx35() { // dec (ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	byte v = Read(memptr);
	dec8(v);
	t += 1;
	Write(memptr, v);
}
void Opx36() { // ld (ix+nn),nn
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	byte v = Read(pc++);
	t += 2;
	Write(memptr, v);
}
void Opx39() { // add ix,sp
	memptr = ix+1;
	qw = 1, f = (f & ~(NF | CF | F5 | F3 | HF));
	qw = 1, f |= (((ix & 0x0FFF) + (sp & 0x0FFF)) >> 8) & 0x10; /* HF */
	ix = (ix & 0xFFFF) + (sp & 0xFFFF);
	if (ix & 0x10000) qw = 1, f |= CF;
	qw = 1, f |= (xh & (F5 | F3));
	t += 7;
}
void Opx44() { // ld b,xh
	b = xh;
}
void Opx45() { // ld b,xl
	b = xl;
}
void Opx46() { // ld b,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	b = Read(memptr);
}
void Opx4C() { // ld c,xh
	c = xh;
}
void Opx4D() { // ld c,xl
	c = xl;
}
void Opx4E() { // ld c,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	c = Read(memptr);
}
void Opx54() { // ld d,xh
	d = xh;
}
void Opx55() { // ld d,xl
	d = xl;
}
void Opx56() { // ld d,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	d = Read(memptr);
}
void Opx5C() { // ld e,xh
	e = xh;
}
void Opx5D() { // ld e,xl
	e = xl;
}
void Opx5E() { // ld e,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	e = Read(memptr);
}
void Opx60() { // ld xh,b
	xh = b;
}
void Opx61() { // ld xh,c
	xh = c;
}
void Opx62() { // ld xh,d
	xh = d;
}
void Opx63() { // ld xh,e
	xh = e;
}
void Opx65() { // ld xh,xl
	xh = xl;
}
void Opx66() { // ld h,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	h = Read(memptr);
}
void Opx67() { // ld xh,a
	xh = a;
}
void Opx68() { // ld xl,b
	xl = b;
}
void Opx69() { // ld xl,c
	xl = c;
}
void Opx6A() { // ld xl,d
	xl = d;
}
void Opx6B() { // ld xl,e
	xl = e;
}
void Opx6C() { // ld xl,xh
	xl = xh;
}
void Opx6E() { // ld l,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	l = Read(memptr);
}
void Opx6F() { // ld xl,a
	xl = a;
}
void Opx70() { // ld (ix+nn),b
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	Write(memptr, b);
}
void Opx71() { // ld (ix+nn),c
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	Write(memptr, c);
}
void Opx72() { // ld (ix+nn),d
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	Write(memptr, d);
}
void Opx73() { // ld (ix+nn),e
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	Write(memptr, e);
}
void Opx74() { // ld (ix+nn),h
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	Write(memptr, h);
}
void Opx75() { // ld (ix+nn),l
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	Write(memptr, l);
}
void Opx77() { // ld (ix+nn),a
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	Write(memptr, a);
}
void Opx7C() { // ld a,xh
	a = xh;
}
void Opx7D() { // ld a,xl
	a = xl;
}
void Opx7E() { // ld a,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	a = Read(memptr);
}
void Opx84() { // add a,xh
	add8(xh);
}
void Opx85() { // add a,xl
	add8(xl);
}
void Opx86() { // add a,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	add8(Read(memptr));
}
void Opx8C() { // adc a,xh
	adc8(xh);
}
void Opx8D() { // adc a,xl
	adc8(xl);
}
void Opx8E() { // adc a,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	adc8(Read(memptr));
}
void Opx94() { // sub xh
	sub8(xh);
}
void Opx95() { // sub xl
	sub8(xl);
}
void Opx96() { // sub (ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	sub8(Read(memptr));
}
void Opx9C() { // sbc a,xh
	sbc8(xh);
}
void Opx9D() { // sbc a,xl
	sbc8(xl);
}
void Opx9E() { // sbc a,(ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	sbc8(Read(memptr));
}
void OpxA4() { // and xh
	and8(xh);
}
void OpxA5() { // and xl
	and8(xl);
}
void OpxA6() { // and (ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	and8(Read(memptr));
}
void OpxAC() { // xor xh
	xor8(xh);
}
void OpxAD() { // xor xl
	xor8(xl);
}
void OpxAE() { // xor (ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	xor8(Read(memptr));
}
void OpxB4() { // or xh
	or8(xh);
}
void OpxB5() { // or xl
	or8(xl);
}
void OpxB6() { // or (ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	or8(Read(memptr));
}
void OpxBC() { // cp xh
	cp8(xh);
}
void OpxBD() { // cp xl
	cp8(xl);
}
void OpxBE() { // cp (ix+nn)
	signed char ofs = Read(pc++);
	memptr = ix + ofs;
	t += 5;
	cp8(Read(memptr));
}
void OpxE1() { // pop ix
	xl = Read(sp++);
	xh = Read(sp++);
}
void OpxE3() { // ex (sp),ix
	unsigned tmp = Read(sp) + 0x100*Read(sp + 1);
	t += 1;
	Write(sp+1, xh);
	Write(sp, xl);
	t += 2;
	memptr = tmp;
	ix = tmp;
}
void OpxE5() { // push ix
	t += 1;
	Write(--sp, xh);
	Write(--sp, xl);
}
void OpxE9() { // jp (ix)
	pc = ix;
}
void OpxF9() { // ld sp,ix
	sp = ix;
	t += 2;
}

#endif//__Z80_OP_DD_H__
