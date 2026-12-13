/*
Portable ZX-Spectrum emulator.
Copyright (C) 2001-2013 SMT, Dexus, Alone Coder, deathsoft, djdron, scor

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

/* ED opcodes */

#ifndef	__Z80_OP_ED_H__
#define	__Z80_OP_ED_H__

#pragma once

void Ope40() { // in b,(c)
	memptr = bc+1;
	b = IoRead(bc);
	qw = 1, f = log_f[b] | (f & CF);
}
void Ope41() { // out (c),b
	memptr = bc+1;
	IoWrite(bc, b);
}
void Ope42() { // sbc hl,bc
	memptr = hl+1;
	byte fl = NF;
	fl |= (((hl & 0x0FFF) - (bc & 0x0FFF) - (af & CF)) >> 8) & 0x10; /* HF */
	unsigned tmp = (hl & 0xFFFF) - (bc & 0xFFFF) - (af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(tmp & 0xFFFF)) fl |= ZF;
	int ri = (int)(short)hl - (int)(short)bc - (int)(af & CF);
	if (ri < -0x8000 || ri >= 0x8000) fl |= PV;
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope43() { // ld (nnnn),bc
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	Write(adr, c);
	Write(adr+1, b);
}
void Ope44() { // neg
	qw = 1, f = sbcf[a];
	a = -a;
}
void Ope45() { // retn
	iff1 = iff2;
	unsigned addr = Read(sp++);
	addr += 0x100*Read(sp++);
	pc = addr;
	memptr = addr;
}
void Ope46() { // im 0
	im = 0;
}
void Ope47() { // ld i,a
	i = a;
	t++;
}
void Ope48() { // in c,(c)
	memptr = bc+1;
	c = IoRead(bc);
	qw = 1, f = log_f[c] | (f & CF);
}
void Ope49() { // out (c),c
	memptr = bc+1;
	IoWrite(bc, c);
}
void Ope4A() { // adc hl,bc
	memptr = hl+1;
	byte fl = (((hl & 0x0FFF) + (bc & 0x0FFF) + (af & CF)) >> 8) & 0x10; /* HF */
	unsigned tmp = (hl & 0xFFFF) + (bc & 0xFFFF) + (af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(tmp & 0xFFFF)) fl |= ZF;
	int ri = (int)(short)hl + (int)(short)bc + (int)(af & CF);
	if (ri < -0x8000 || ri >= 0x8000) fl |= PV;
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope4B() { // ld bc,(nnnn)
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	c = Read(adr);
	b = Read(adr+1);
}
void Ope4C() { Ope44(); } // neg
void Ope4D() { // reti
	iff1 = iff2;
	unsigned addr = Read(sp++);
	addr += 0x100*Read(sp++);
	pc = addr;
	memptr = addr;
}
void Ope4E() { // im 0 (undocumented encoding)
	im = 0;
}
void Ope4F() { // ld r,a
	r_low = a;
	r_hi = a & 0x80;
	t++;
}
void Ope50() { // in d,(c)
	memptr = bc+1;
	d = IoRead(bc);
	qw = 1, f = log_f[d] | (f & CF);
}
void Ope51() { // out (c),d
	memptr = bc+1;
	IoWrite(bc, d);
}
void Ope52() { // sbc hl,de
	memptr = hl+1;
	byte fl = NF;
	fl |= (((hl & 0x0FFF) - (de & 0x0FFF) - (af & CF)) >> 8) & 0x10; /* HF */
	unsigned tmp = (hl & 0xFFFF) - (de & 0xFFFF) - (af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(tmp & 0xFFFF)) fl |= ZF;
	int ri = (int)(short)hl - (int)(short)de - (int)(af & CF);
	if (ri < -0x8000 || ri >= 0x8000) fl |= PV;
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope53() { // ld (nnnn),de
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	Write(adr, e);
	Write(adr+1, d);
}
void Ope54() { Ope44(); } // neg
void Ope55() { Ope45(); } // retn
void Ope56() { // im 1
	im = 1;
}
void Ope57() { // ld a,i
	a = i;
	qw = 1, f = (log_f[a] | (f & CF)) & ~PV;
	if (iff2) qw = 1, f |= PV;
	t++;
}
void Ope58() { // in e,(c)
	memptr = bc+1;
	e = IoRead(bc);
	qw = 1, f = log_f[e] | (f & CF);
}
void Ope59() { // out (c),e
	memptr = bc+1;
	IoWrite(bc, e);
}
void Ope5A() { // adc hl,de
	memptr = hl+1;
	byte fl = (((hl & 0x0FFF) + (de & 0x0FFF) + (af & CF)) >> 8) & 0x10; /* HF */
	unsigned tmp = (hl & 0xFFFF) + (de & 0xFFFF) + (af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(tmp & 0xFFFF)) fl |= ZF;
	int ri = (int)(short)hl + (int)(short)de + (int)(af & CF);
	if (ri < -0x8000 || ri >= 0x8000) fl |= PV;
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope5B() { // ld de,(nnnn)
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	e = Read(adr);
	d = Read(adr+1);
}
void Ope5C() { Ope44(); } // neg
void Ope5D() { Ope4D(); } // reti
void Ope5E() { // im 2
	im = 2;
}
void Ope5F() { // ld a,r
	a = r_low;
	qw = 1, f = (log_f[a] | (f & CF)) & ~PV;
	if (iff2) qw = 1, f |= PV;
	t++;
}
void Ope60() { // in h,(c)
	memptr = bc+1;
	h = IoRead(bc);
	qw = 1, f = log_f[h] | (f & CF);
}
void Ope61() { // out (c),h
	memptr = bc+1;
	IoWrite(bc, h);
}
void Ope62() { // sbc hl,hl
	memptr = hl+1;
	byte fl = NF;
	fl |= (f & CF) << 4; /* HF - copy from CF */
	unsigned tmp = 0-(af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(tmp & 0xFFFF)) fl |= ZF;
	// never set PV
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope63() { Op22(); } // ld (nnnn),hl
void Ope64() { Ope44(); } // neg
void Ope65() { Ope45(); } // retn
void Ope66() { Ope46(); } // im 0
void Ope67() { // rrd
	byte tmp = Read(hl);
	memptr = hl+1;
	t += 4;
	Write(hl, (a << 4) | (tmp >> 4));
	a = (a & 0xF0) | (tmp & 0x0F);
	qw = 1, f = log_f[a] | (f & CF);
}
void Ope68() { // in l,(c)
	memptr = bc+1;
	l = IoRead(bc);
	qw = 1, f = log_f[l] | (f & CF);
}
void Ope69() { // out (c),l
	memptr = bc+1;
	IoWrite(bc, l);
}
void Ope6A() { // adc hl,hl
	memptr = hl+1;
	byte fl = ((h << 1) & 0x10); /* HF */
	unsigned tmp = (hl & 0xFFFF)*2 + (af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(tmp & 0xFFFF)) fl |= ZF;
	int ri = 2*(int)(short)hl + (int)(af & CF);
	if (ri < -0x8000 || ri >= 0x8000) fl |= PV;
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope6B() { Op2A(); } // ld hl,(nnnn)
void Ope6C() { Ope44(); } // neg
void Ope6D() { Ope4D(); } // reti
void Ope6E() { Ope46(); } // im 0 (undocumented encoding)
void Ope6F() { // rld
	byte tmp = Read(hl);
	memptr = hl+1;
	t += 4;
	Write(hl, (a & 0x0F) | (tmp << 4));
	a = (a & 0xF0) | (tmp >> 4);
	qw = 1, f = log_f[a] | (f & CF);
}
void Ope70() { // in (c)
	memptr = bc+1;
	qw = 1, f = log_f[IoRead(bc)] | (f & CF);
}
void Ope71() { // out (c),0
	memptr = bc+1;
	IoWrite(bc, 0);
}
void Ope72() { // sbc hl,sp
	memptr = hl+1;
	byte fl = NF;
	fl |= (((hl & 0x0FFF) - (sp & 0x0FFF) - (af & CF)) >> 8) & 0x10; /* HF */
	unsigned tmp = (hl & 0xFFFF) - (sp & 0xFFFF) - (af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(tmp & 0xFFFF)) fl |= ZF;
	int ri = (int)(short)hl - (int)(short)sp - (int)(af & CF);
	if (ri < -0x8000 || ri >= 0x8000) fl |= PV;
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope73() { // ld (nnnn),sp
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	Write(adr, sp_l);
	Write(adr+1, sp_h);
}
void Ope74() { Ope44(); } // neg
void Ope75() { Ope45(); } // retn
void Ope76() { // im 1
	im = 1;
}
void Ope77() { Op00(); } // nop
void Ope78() { // in a,(c)
	memptr = bc+1;
	a = IoRead(bc);
	qw = 1, f = log_f[a] | (f & CF);
}
void Ope79() { // out (c),a
	memptr = bc+1;
	IoWrite(bc, a);
}
void Ope7A() { // adc hl,sp
	memptr = hl+1;
	byte fl = (((hl & 0x0FFF) + (sp & 0x0FFF) + (af & CF)) >> 8) & 0x10; /* HF */
	unsigned tmp = (hl & 0xFFFF) + (sp & 0xFFFF) + (af & CF);
	if (tmp & 0x10000) fl |= CF;
	if (!(unsigned short)tmp) fl |= ZF;
	int ri = (int)(short)hl + (int)(short)sp + (int)(af & CF);
	if (ri < -0x8000 || ri >= 0x8000) fl |= PV;
	hl = tmp;
	qw = 1, f = fl | (h & (F3|F5|SF));
	t += 7;
}
void Ope7B() { // ld sp,(nnnn)
	unsigned adr = Read(pc++);
	adr += Read(pc++)*0x100;
	memptr = adr+1;
	sp_l = Read(adr);
	sp_h = Read(adr+1);
}
void Ope7C() { Ope44(); } // neg
void Ope7D() { Ope4D(); } // reti
void Ope7E() { Ope5E(); } // im 2
void Ope7F() { Op00(); } // nop
// Block instructions. Flag rules follow the documented and undocumented behaviour
// (X/Y from A+value for LDx, from A-value-H for CPx, from B and k for block I/O).

// LDI/LDD: H=0, N=0, PV=(BC != 0 after decrement), X=bit3 and Y=bit1 of (A+value).
void BlockLdFlags(byte value)
{
	byte n = value + a;
	qw = 1, f = (f & (SF|ZF|CF)) | (n & F3) | ((n << 4) & F5) | (((bc & 0xFFFF) != 0) ? PV : 0);
}
// CPI/CPD: N=1, C preserved, H=half borrow, PV=(BC != 0 after decrement), X/Y from A-value-H.
void BlockCpFlags(byte value, bool bc_nonzero)
{
	byte result = a - value;
	byte h = (a ^ value ^ result) & HF;
	byte n = result - (h ? 1 : 0);
	qw = 1, f = (f & CF) | (result & SF) | ((result == 0) ? ZF : 0) | h | NF | (n & F3) | ((n << 4) & F5) | (bc_nonzero ? PV : 0);
}
// INI/IND/OUTI/OUTD: S,Z,X,Y from the new B, N=bit7 of the transferred value,
// H=C=(k > 255), PV=parity((k & 7) ^ B).
void BlockIoFlags(byte value, int k)
{
	qw = 1, f = (log_f[b] & (SF|ZF|F3|F5)) | (log_f[(k & 7) ^ b] & PV) | ((value & 0x80) ? NF : 0) | ((k > 0xFF) ? (HF|CF) : 0);
}

void OpeA0() { // ldi
	byte value = Read(hl++);
	Write(de++, value);
	bc = (bc - 1) & 0xFFFF;
	BlockLdFlags(value);
	t += 2;
}
void OpeA1() { // cpi
	byte value = Read(hl++);
	bc = (bc - 1) & 0xFFFF;
	BlockCpFlags(value, (bc & 0xFFFF) != 0);
	memptr++;
	t += 5;
}
void OpeA2() { // ini
	memptr = bc + 1;
	t += 1;
	byte value = IoRead(bc);
	--b;
	Write(hl++, value);
	BlockIoFlags(value, value + ((c + 1) & 0xFF));
}
void OpeA3() { // outi
	t += 1;
	byte value = Read(hl++);
	--b;
	IoWrite(bc, value);
	BlockIoFlags(value, value + l);
	memptr = bc + 1;
}
void OpeA8() { // ldd
	byte value = Read(hl--);
	Write(de--, value);
	bc = (bc - 1) & 0xFFFF;
	BlockLdFlags(value);
	t += 2;
}
void OpeA9() { // cpd
	byte value = Read(hl--);
	bc = (bc - 1) & 0xFFFF;
	BlockCpFlags(value, (bc & 0xFFFF) != 0);
	memptr--;
	t += 5;
}
void OpeAA() { // ind
	memptr = bc - 1;
	t += 1;
	byte value = IoRead(bc);
	--b;
	Write(hl--, value);
	BlockIoFlags(value, value + ((c - 1) & 0xFF));
}
void OpeAB() { // outd
	t += 1;
	byte value = Read(hl--);
	--b;
	IoWrite(bc, value);
	BlockIoFlags(value, value + l);
	memptr = bc - 1;
}
// Repeating block instructions take X and Y from bits 3 and 5 of the high byte of PC.
void RepeatXY()
{
	f = (f & ~(F3|F5)) | ((pc >> 8) & (F3|F5));
}
void OpeB0() { // ldir
	OpeA0();
	if (bc & 0xFFFF) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}
void OpeB1() { // cpir
	OpeA1();
	if ((bc & 0xFFFF) && !(f & ZF)) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}
void OpeB2() { // inir
	OpeA2();
	if (b) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}
void OpeB3() { // otir
	OpeA3();
	if (b) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}
void OpeB8() { // lddr
	OpeA8();
	if (bc & 0xFFFF) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}
void OpeB9() { // cpdr
	OpeA9();
	if ((bc & 0xFFFF) && !(f & ZF)) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}
void OpeBA() { // indr
	OpeAA();
	if (b) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}
void OpeBB() { // otdr
	OpeAB();
	if (b) { pc -= 2; t += 5; memptr = pc + 1; RepeatXY(); }
}

void OpED()
{
	byte opcode = Fetch();
	(this->*ext_opcodes[opcode])();
}

#endif//__Z80_OP_ED_H__
