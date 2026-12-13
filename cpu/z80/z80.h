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

#ifndef	__Z80_H__
#define	__Z80_H__

#include "z80_op_tables.h"
#include "../platform/endian.h"
#include "../devices/memory.h"

#pragma once

class eMemory;
class eRom;
class eUla;
class eDevices;

namespace xZ80
{

#ifdef USE_BIG_ENDIAN
#define DECLARE_REG16(reg, low, high)\
union\
{\
	struct\
	{\
		byte reg##xx;\
		byte reg##x;\
		byte high;\
		byte low;\
	};\
	int reg;\
};
#else//USE_BIG_ENDIAN
#define DECLARE_REG16(reg, low, high)\
union\
{\
	struct\
	{\
		byte low;\
		byte high;\
		byte reg##x;\
		byte reg##xx;\
	};\
	int reg;\
};
#endif//USE_BIG_ENDIAN

enum eFlags
{
	CF = 0x01,
	NF = 0x02,
	PV = 0x04,
	F3 = 0x08,
	HF = 0x10,
	F5 = 0x20,
	ZF = 0x40,
	SF = 0x80
};

//*****************************************************************************
//	eZ80
//-----------------------------------------------------------------------------
class eZ80
{
public:
	eZ80(eMemory* m, eDevices* d, dword frame_tacts = 0);
	void Reset();
	void Update(int int_len, int* nmi_pending);
	void Replay(int fetches);

	dword FrameTacts() const { return frame_tacts; }
	byte Q() const { return q_prev; }
	dword T() const { return t; }

	class eHandlerIo
	{
	public:
		virtual byte Z80_IoRead(word port, int tact) = 0;
	};
	void HandlerIo(eHandlerIo* h) { handler.io = h; }
	eHandlerIo* HandlerIo() const { return handler.io; }

	class eHandlerStep
	{
	public:
		virtual void Z80_Step(eZ80* z80) = 0;
	};
	void HandlerStep(eHandlerStep* h) { handler.step = h; }
	eHandlerStep* HandlerStep() const { return handler.step; }

	// Optional bus observer. Called for every memory and IO access with the T-state (relative to the start of
	// the current instruction) at which the access happens. Used by the bus-cycle test suite; null by default.
	enum eBusKind { BUS_MEM_READ = 1, BUS_MEM_WRITE = 2, BUS_IO_READ = 3, BUS_IO_WRITE = 4 };
	class eHandlerBus
	{
	public:
		virtual void Z80_Bus(int t, byte kind, word addr, byte data) = 0;
	};
	void HandlerBus(eHandlerBus* h) { handler.bus = h; }
	eHandlerBus* HandlerBus() const { return handler.bus; }

	// Optional memory and IO contention. A null handler (the default) adds no delays.
	class eHandlerContention
	{
	public:
		// Extra T-states for a memory access of 'ticks' contended cycles starting at T-state t.
		virtual int Z80_MemContention(word addr, int t, int ticks) = 0;
		// Extra T-states for an IO access starting at T-state t.
		virtual int Z80_IoContention(word port, int t) = 0;
	};
	void HandlerContention(eHandlerContention* h) { handler.contention = h; }
	eHandlerContention* HandlerContention() const { return handler.contention; }

	// Optional memory hook, added for ZX-Poly (see LOCAL_CHANGES.md). Called
	// for every memory read with the value the memory answered, and for every
	// write before the value is stored. A read hook returns the byte that
	// appears on the bus; a write hook returns false to suppress the store.
	// Null by default: behaviour and timing are exactly the vendored core's.
	class eHandlerMemory
	{
	public:
		// The M1 cycle is starting at pc: the ZX-Poly register window and its
		// stop-address wait are decided here, before the opcode is fetched.
		virtual void Z80_M1(word pc) = 0;
		// An opcode or operand byte is about to be fetched from addr. Fetch
		// calls this before the read, so a handler can tell a fetch from a data
		// read without guessing from the address (core/debug.cpp's watches).
		virtual void Z80_Fetch(word addr) {}
		virtual byte Z80_MemRead(word addr, byte value, int t) = 0;
		virtual bool Z80_MemWrite(word addr, byte* value, int t) = 0;
	};
	void HandlerMemory(eHandlerMemory* h) { handler.memory = h; }
	eHandlerMemory* HandlerMemory() const { return handler.memory; }

protected:
	void Int();
	void Nmi();
	void Step();
	void StepF();
	// Opcode fetch: M1 cycle, 3 contendable T-states plus the refresh T-state.
	byte Fetch()
	{
		--fetches;
		r_low = ((r_low + 1)&0x7f)|(r_low&0x80);
		if(handler.contention) t += handler.contention->Z80_MemContention(pc, t, 3);
		// The M1 memory read happens in the second T-state of the opcode fetch.
		if(handler.memory) handler.memory->Z80_Fetch(pc);
		byte v = memory->Read(pc);
		if(handler.memory) v = handler.memory->Z80_MemRead(pc, v, t + 1);
		if(handler.bus) handler.bus->Z80_Bus(t + 1, BUS_MEM_READ, pc, v);
		pc++;
		t += 4;
		return v;
	}
	byte IoRead(word port);
	void IoWrite(word port, byte v);
	// Memory read. Handlers add the base T-states of the instruction themselves; this adds only the contention delay.
	byte Read(word addr)
	{
		if(handler.contention) t += handler.contention->Z80_MemContention(addr, t, 3);
		byte v = memory->Read(addr);
		if(handler.memory) v = handler.memory->Z80_MemRead(addr, v, t + 1);
		// A memory cycle is 3 T-states; the read strobe is in its second T-state.
		if(handler.bus) handler.bus->Z80_Bus(t + 1, BUS_MEM_READ, addr, v);
		t += 3;
		return v;
	}
	void Write(word addr, byte v);

	typedef void (eZ80::*CALLFUNC)();
	typedef byte (eZ80::*CALLFUNCI)(byte);

	#include "z80_op.h"
	#include "z80_op_noprefix.h"
	#include "z80_op_cb.h"
	#include "z80_op_dd.h"
	#include "z80_op_ed.h"
	#include "z80_op_fd.h"
	#include "z80_op_ddcb.h"

	void InitOpNoPrefix();
	void InitOpCB();
	void InitOpDD();
	void InitOpED();
	void InitOpFD();
	void InitOpDDCB();

protected:
	eMemory*	memory;
	eRom*		rom;
	eUla*		ula;
	eDevices*	devices;

	struct eHandler
	{
		eHandler() : io(NULL), step(NULL), contention(NULL), bus(NULL), memory(NULL) {}
		eHandlerIo*	io;
		eHandlerStep* step;
		eHandlerContention* contention;
		eHandlerBus* bus;
		eHandlerMemory* memory;
	};
	eHandler handler;

	int		t;
	int		im;
	int		eipos;
	int		frame_tacts; 	// t-states per frame
	int		fetches;		// .rzx replay fetches
	byte	qw;			// set to 1 by an instruction that writes F
	byte	q_prev;		// internal Q register: F after the previous instruction if it wrote F, else 0

	DECLARE_REG16(pc, pc_l, pc_h)
	DECLARE_REG16(sp, sp_l, sp_h)
	DECLARE_REG16(ir, r_low, i)
	union
	{
		struct
		{
			byte r_hi;
			byte iff1;
			byte iff2;
			byte halted;
		};
		dword int_flags;
	};
	DECLARE_REG16(memptr, mem_l, mem_h)	// undocumented register
	DECLARE_REG16(ix, xl, xh)
	DECLARE_REG16(iy, yl, yh)

	DECLARE_REG16(bc, c, b)
	DECLARE_REG16(de, e, d)
	DECLARE_REG16(hl, l, h)
	DECLARE_REG16(af, f, a)
	struct eAlt
	{
		DECLARE_REG16(bc, c, b)
		DECLARE_REG16(de, e, d)
		DECLARE_REG16(hl, l, h)
		DECLARE_REG16(af, f, a)
	} alt;

	CALLFUNC normal_opcodes[0x100];
	CALLFUNC logic_opcodes[0x100];
	CALLFUNC ix_opcodes[0x100];
	CALLFUNC iy_opcodes[0x100];
	CALLFUNC ext_opcodes[0x100];
	CALLFUNCI logic_ix_opcodes[0x100];

	typedef byte (eZ80::*REGP);
	REGP reg_offset[8];
	byte reg_unused;
};

}//namespace xZ80

#endif//__Z80_H__
