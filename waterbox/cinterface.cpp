// cinterface.cpp - the Z80 TV Game as a Chimera core: the functions
// Chimera calls.
//
// The machine is Mr. Isizu's 1987 homebrew console (and Alex Lowry's
// two-player Z80 TV Game 2): a Z80 at 4 MHz, a 32 KB cartridge ROM, 16 KB
// of system RAM, an 8 KB 1-bit video RAM fetched by discrete counters
// from its own clock (nothing on the video side reaches the CPU), a
// 1-bit speaker, and a pad on I/O port 0. The original machine's I/O
// chip is an Intel 8255 or a Zilog Z80PIO depending on the build -
// software tells them apart at startup, and this core models both
// (the ioChip setting); the TV Game 2 replaces the chip with 74LS
// logic and a second pad on port 1. Programs are raw ROM images
// loaded at $0000; there is no firmware.
//
// The CPU is the Z80 vendored in cpu/ (see cpu/README.md), stepped one
// instruction at a time for exactly one 60 Hz frame's worth of its own
// cycles (4,000,000 a second). The picture is taken from video RAM at
// the frame's end - the video circuit free-runs against the CPU, so
// software cannot observe the beam - and the sound is the speaker
// level sampled by cycle time into 32,768 samples a second with
// integer arithmetic. The same numbers in the native and the
// sandboxed build.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <cstring>

#include <emulibc.h>
#include <waterbox_settings.h>
#include <waterbox_slots.h>

/* this core's windows in Chimera's Emulator menu: miniBox's ready-made ones,
 * built on its exports (Chimera has no tool of its own for a core) */
#define WBX_WINDOWS_IMPLEMENTATION
#include <waterbox_windows.h>

#include "std.h"
#include "z80/z80.h"
#include "devices/device.h"
#include "devices/memory.h"
#include "devices/ula.h"

// Chimera's error texts carry their arguments after a \x1f separator.
#define TEXT_ARG "\x1f"

// The machine's own clock is never the computer's; nothing in the core
// asks for the time, but the C library's time() is linked in regardless.
extern "C" time_t time(time_t *t)
{
	if (t)
		*t = 0;
	return 0;
}

// ---- constants ---------------------------------------------------------

enum { kCpuHz = 4000000 };
enum { kSampleHz = 32768 };
enum { kWidth = 176, kHeight = 226 };
enum { kVramBase = 0x40 };   // first rendered byte: VRAM $C040, stride 30
enum { kStride = 30 };
enum { kRomSize = 0x8000, kSysSize = 0x4000, kCvSize = 0x4000 };
enum { kAudioCap = 1024 };

// ---- the picture -------------------------------------------------------
// ECL_INVISIBLE: in no savestate. Each frame drawn makes it afresh from
// video RAM, and a frame run without drawing (a Turbo seek) leaves it
// as it was, so a state stored undrawn is the state stored drawn.
ECL_INVISIBLE static uint32_t g_picture[kWidth * kHeight];
ECL_INVISIBLE static int g_rendering = 1;

// ---- the buttons -------------------------------------------------------
// Two pads of six: Up, Down, Left, Right, Fire, Start each, in this
// order in the core and in waterbox.config alike. On the hardware
// port they are bits 0-5 active low in that order (up, down, left,
// right, trigger 1, trigger 2).
enum { kButtons = 12 };
static const char *const kButtonNames[kButtons] = {
	"Up", "Down", "Left", "Right", "Fire", "Start",
	"P2 Up", "P2 Down", "P2 Left", "P2 Right", "P2 Fire", "P2 Start",
};
static bool g_held[kButtons];
static bool g_inputRead;

// Chimera's function to call at each read of the pads, so a Lua
// script's event.oninputpoll runs there. It is the same callback slot in
// every session and no savestate carries it.
ECL_INVISIBLE static uintptr_t (*g_inputPoll)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
ECL_EXPORT void SetInputPollCallback(uint64_t fn)
{
	g_inputPoll = (uintptr_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t))(uintptr_t)fn;
}

// ---- the trace and the memory watches ----------------------------------
// The trace is recorded at the CPU's fetch hook and the watches at its
// memory hooks; both live in invisible memory (in no savestate), so a
// load keeps the watches in the same session and tracing resumes in a
// new sandbox, as the engine promises. The buffer is drained and
// cleared by the engine once a frame; on overflow lines are dropped
// and the flag is left set for the frontend to report.

enum { kTraceBytes = 8 << 20 };
ECL_INVISIBLE static char g_trace[kTraceBytes];
ECL_INVISIBLE static int g_traceUsed, g_traceLines, g_traceEnabled, g_traceOverflow;

static void trace_clear_buffer()
{
	g_traceUsed = g_traceLines = g_traceOverflow = 0;
	g_trace[0] = '\0';
}

static void trace_append(const char *line)
{
	const int n = (int)strlen(line);
	if (g_traceUsed + n + 1 > kTraceBytes)
	{
		g_traceOverflow = 1;
		return;
	}
	memcpy(g_trace + g_traceUsed, line, n);
	g_traceUsed += n;
	g_trace[g_traceUsed++] = '\0';
	g_traceLines++;
}

// Kinds: 0 an instruction about to run, 1 a read, 2 a write, of the one
// system bus (scope 0). Hits carry the access's byte (0 for an
// instruction); for kinds 1 and 2 the engine's answer may replace that
// byte before the machine uses it (GetMemoryCallbackReplaceable offers
// bits 1 and 2). An opcode fetch is not a data read, and pokes through
// PokeBus are debugger writes, so they do not count as hits.
enum { kWatchKinds = 3, kWatchMax = 64 };
ECL_INVISIBLE static uint64_t g_memCallback;
ECL_INVISIBLE static uint64_t g_memPc;
ECL_INVISIBLE static uint16_t g_watchAddr[kWatchKinds][kWatchMax];
ECL_INVISIBLE static uint8_t g_watchCount[kWatchKinds];
ECL_INVISIBLE static bool g_watchAny[kWatchKinds];
ECL_INVISIBLE static int g_watchTotal;
ECL_INVISIBLE static uint16_t g_instrPc;   // the instruction in flight

typedef uintptr_t (*MemCall)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);

static bool WatchHit(int kind, uint32_t address)
{
	if (g_watchAny[kind])
		return true;
	for (int i = 0; i < g_watchCount[kind]; ++i)
		if (g_watchAddr[kind][i] == address)
			return true;
	return false;
}

// One watch hit, if any watch covers this access: the callback slot's
// answers are (kind, scope, address, value, size 1, replacement pointer
// or 0); a nonzero answer with a replacement pointer replaces the byte.
static bool FireWatch(int kind, uint32_t address, unsigned value, unsigned *replacement)
{
	if (!g_memCallback || !WatchHit(kind, address))
		return false;
	g_memPc = g_instrPc;
	uint64_t rv = value;
	const uintptr_t ret = ((MemCall)g_memCallback)(kind, 0, address, value, 1,
		replacement ? (uintptr_t)&rv : 0);
	if (replacement && ret)
	{
		*replacement = (unsigned)rv;
		return true;
	}
	return false;
}

// the instruction whose bytes the trace is collecting
struct PendingTrace
{
	bool active = false;
	uint16_t pc = 0;
	uint16_t af = 0, bc = 0, de = 0, hl = 0, ix = 0, iy = 0, sp = 0;
	uint8_t bytes[8] = {};
	int count = 0;
};
ECL_INVISIBLE static PendingTrace g_pending;

// ---- the machine -------------------------------------------------------

struct Machine;

struct TvgMemory : eMemory, xZ80::eZ80::eHandlerMemory
{
	Machine *mch = nullptr;
	bool fetching = false;

	void Map(uint8_t *rom, uint8_t *sys, uint8_t *cv)
	{
		bank_read[0] = rom;
		bank_read[1] = rom + 0x4000;
		bank_read[2] = sys;
		bank_read[3] = cv;
		bank_write[0] = nullptr;   // ROM: writes go nowhere
		bank_write[1] = nullptr;
		bank_write[2] = sys;
		bank_write[3] = cv;
		memory = rom;
	}

	// eHandlerMemory: the trace and watch hooks. With nothing enabled
	// and nothing watched these pass every byte through untouched.
	virtual void Z80_M1(word pc);
	virtual void Z80_Fetch(word) { fetching = true; }
	virtual byte Z80_MemRead(word addr, byte value, int t);
	virtual bool Z80_MemWrite(word addr, byte *value, int t);
};

struct TvgDevices : eDevices
{
	void Register(eDeviceId id, eDevice *d) { _Add(id, d); }
};

struct TvgCpu : xZ80::eZ80
{
	TvgCpu(eMemory *m, eDevices *d) : xZ80::eZ80(m, d, 0) {}

	// register access for the trace snapshot and the Registers panel
	uint16_t AF() const { return af; }
	uint16_t BC() const { return bc; }
	uint16_t DE() const { return de; }
	uint16_t HL() const { return hl; }
	uint16_t IX() const { return ix; }
	uint16_t IY() const { return iy; }
	uint16_t SP() const { return sp; }
	uint16_t PC() const { return pc; }
	uint16_t AFShadow() const { return alt.af; }
	uint16_t BCShadow() const { return alt.bc; }
	uint16_t DEShadow() const { return alt.de; }
	uint16_t HLShadow() const { return alt.hl; }
	uint8_t I() const { return i; }
	uint8_t R() const { return (byte)((r_low & 0x7f) | (r_low & 0x80)); }
	void SetAF(uint16_t v) { af = v; }
	void SetBC(uint16_t v) { bc = v; }
	void SetDE(uint16_t v) { de = v; }
	void SetHL(uint16_t v) { hl = v; }
	void SetIX(uint16_t v) { ix = v; }
	void SetIY(uint16_t v) { iy = v; }
	void SetSP(uint16_t v) { sp = v; }
	void SetPC(uint16_t v) { pc = v; }
	void SetAFShadow(uint16_t v) { alt.af = v; }
	void SetBCShadow(uint16_t v) { alt.bc = v; }
	void SetDEShadow(uint16_t v) { alt.de = v; }
	void SetHLShadow(uint16_t v) { alt.hl = v; }
	void SetI(uint8_t v) { i = v; }
	void SetR(uint8_t v) { r_low = v; }

	// One instruction, or one halt cycle (4 T-states and a refresh).
	// The frame_tacts of 0 keeps the vendored core's HALT shortcut -
	// burning the rest of a frame in one go - out of the way: the
	// frame loop here counts cycles itself.
	int StepOnce()
	{
		if (halted)
		{
			r_low = (byte)(((r_low + 1) & 0x7f) | (r_low & 0x80));
			return 4;
		}
		t = 0;
		Step();
		if (halted)
			--pc;   // the halt re-fetches the HALT opcode
		int spent = (int)t;
		t = 0;
		return spent;
	}
};

struct PortDevice : eDevice
{
	Machine *mch = nullptr;

	static eDeviceId Id() { return D_BEEPER; }
	virtual dword IoNeed() const { return ION_READ | ION_WRITE; }
	virtual bool IoRead(word) const { return true; }
	virtual bool IoWrite(word) const { return true; }
	virtual void IoRead(word port, byte *v, int tact);
	virtual void IoWrite(word port, byte v, int tact);
};

struct Machine
{
	enum Variant { VAR_8255, VAR_PIO, VAR_2 };

	// memory, as the machine maps it. cv holds $C000-$FFFF: video RAM
	// in the low half, the unused $E000-$FFFF (reads $FF) above it.
	uint8_t rom[kRomSize];
	uint8_t sysram[kSysSize];
	uint8_t cv[kCvSize];

	TvgMemory mem;
	TvgDevices devs;
	// heap-owned by devs (its destructor frees them at exit; they must
	// not be members, or that free would be of subobjects)
	eRom *romdev = nullptr;
	eUla *uladev = nullptr;
	PortDevice *portdev = nullptr;
	TvgCpu *cpu = nullptr;
	bool built = false;

	Variant variant = VAR_8255;

	// 8255 / PIO / TVG2 state. For the 8255: ppiDir[ch] is the input
	// mask (bits 1 = input), ppiLatch the output latches (PA, PB, PC).
	// For the PIO: pioMode[ch] is bits 7-6 of the mode word (00 output,
	// 40 input, 80 bidirectional, C0 control); pioDir derives from it.
	// TVG2 stores only the speaker latch.
	uint8_t ppiLatch[3] = {0, 0, 0};
	uint8_t ppiDir[3] = {0xff, 0xff, 0xff};   // power-on: all inputs
	uint8_t pioMode[2] = {0x40, 0x40};        // power-on: input
	uint8_t pioLatch[2] = {0, 0};
	uint8_t spkLatch = 0;

	uint8_t joy1 = 0xff, joy2 = 0xff;

	// cycle and audio bookkeeping: all plain guest memory, hence in
	// every savestate. stepStart is set by the frame loop before each
	// instruction and read by the port device during it; states are
	// only ever taken between frames, when it is stale but stable.
	uint64_t absCycles = 0;
	uint64_t frameNo = 0;
	uint64_t stepStart = 0;
	uint64_t sampleIdx = 0;
	uint64_t windowStart = 0;
	uint64_t lastCycle = 0;
	uint32_t windowHigh = 0;
	bool speakerBit = false;

	int16_t audio[kAudioCap * 2];
	int audioSamples = 0;

	// the low-pass setting (read at Init only) and its state: plain
	// guest memory, so a savestate carries the filter mid-note
	bool lowPass = true;
	int32_t lpState = 0;

	Machine();

	void EnsureBuilt();
	void ResetMachine();
	void Frame();
	void Render();
	void AccountTo(uint64_t cycle);
	void SpeakerTo(bool level, int tact);
	void Poll();
	void BeginTrace();
	void EndTrace();
};

// PortDevice::IoRead/IoWrite are defined after Machine, which they call into.

Machine::Machine()
{
	mem.mch = this;
	memset(rom, 0xff, sizeof rom);
}

void Machine::BeginTrace()
{
	g_pending.af = cpu->AF();
	g_pending.bc = cpu->BC();
	g_pending.de = cpu->DE();
	g_pending.hl = cpu->HL();
	g_pending.ix = cpu->IX();
	g_pending.iy = cpu->IY();
	g_pending.sp = cpu->SP();
}

void Machine::EndTrace()
{
	if (!g_pending.active)
		return;
	g_pending.active = false;
	char ops[8 * 3 + 1];
	int at = 0;
	if (g_pending.count <= 0)
	{
		at += snprintf(ops + at, sizeof ops - at, "??");
	}
	else
	{
		for (int i = 0; i < g_pending.count && at < (int)sizeof ops; ++i)
			at += snprintf(ops + at, sizeof ops - at, i == 0 ? "%02X" : " %02X", g_pending.bytes[i]);
	}
	char line[192];
	int n = snprintf(line, sizeof line,
		"PC:%04X OP:%s\tAF:%04X BC:%04X DE:%04X HL:%04X IX:%04X IY:%04X SP:%04X",
		g_pending.pc, ops, g_pending.af, g_pending.bc, g_pending.de, g_pending.hl,
		g_pending.ix, g_pending.iy, g_pending.sp);
	if (n <= 0 || n >= (int)sizeof line)
	{
		g_traceOverflow = 1;
		return;
	}
	trace_append(line);
}

void Machine::EnsureBuilt()
{
	if (built)
		return;
	built = true;
	mem.Map(rom, sysram, cv);
	romdev = new eRom(&mem);
	uladev = new eUla(&mem);
	portdev = new PortDevice();
	portdev->mch = this;
	devs.Register(D_ROM, romdev);
	devs.Register(D_ULA, uladev);
	devs.Register(D_BEEPER, portdev);
	devs.Init();
	cpu = new TvgCpu(&mem, &devs);
	cpu->HandlerMemory(&mem);
}

void Machine::ResetMachine()
{
	memset(sysram, 0, sizeof sysram);
	memset(cv, 0, sizeof cv);
	memset(cv + 0x2000, 0xff, 0x2000);   // $E000-$FFFF reads $FF
	memset(ppiLatch, 0, sizeof ppiLatch);
	ppiDir[0] = ppiDir[1] = ppiDir[2] = 0xff;
	pioMode[0] = pioMode[1] = 0x40;
	memset(pioLatch, 0, sizeof pioLatch);
	spkLatch = 0;
	joy1 = joy2 = 0xff;
	absCycles = frameNo = stepStart = 0;
	sampleIdx = windowStart = lastCycle = 0;
	windowHigh = 0;
	speakerBit = false;
	audioSamples = 0;
	cpu->Reset();
}

static uint64_t SampleBoundary(uint64_t k)
{
	return (k * (uint64_t)kCpuHz) / kSampleHz;
}

void Machine::AccountTo(uint64_t cycle)
{
	for (;;)
	{
		uint64_t b = SampleBoundary(sampleIdx + 1);
		if (cycle < b)
			break;
		if (speakerBit)
			windowHigh += (uint32_t)(b - lastCycle);
		lastCycle = b;
		++sampleIdx;
		uint64_t len = b - windowStart;
		int32_t v = (int32_t)(((int64_t)windowHigh * 2 - (int64_t)len) * 32767 / (int64_t)len);
		if (v > 32767)
			v = 32767;
		if (v < -32768)
			v = -32768;
		// the project's low-pass setting: a one-pole filter (a quarter
		// of the way to each sample, about 1.5 kHz at 32,768 Hz)
		// softens the 1-bit speaker's edges, whose harmonics alias
		// at this rate. Its state is plain guest memory, so a
		// savestate carries it and the filtered sound continues
		// identically after a load.
		if (lowPass)
		{
			lpState += (v - lpState) >> 2;
			v = lpState;
		}
		if (audioSamples < kAudioCap)
		{
			audio[audioSamples * 2] = (int16_t)v;
			audio[audioSamples * 2 + 1] = (int16_t)v;
			++audioSamples;
		}
		windowStart = b;
		windowHigh = 0;
	}
	if (speakerBit)
		windowHigh += (uint32_t)(cycle - lastCycle);
	lastCycle = cycle;
}

void Machine::SpeakerTo(bool level, int tact)
{
	if (level == speakerBit)
		return;
	// the write strobe is in the third T-state of the IO cycle; the
	// device is called with the cycle count at the IO cycle's end
	uint64_t at = stepStart + (uint64_t)(tact - 2);
	AccountTo(at);
	speakerBit = level;
}

void Machine::Poll()
{
	g_inputRead = true;
	if (g_inputPoll)
		g_inputPoll(0, 0, 0, 0, 0, 0);
}

void Machine::Frame()
{
	uint8_t j1 = 0xff, j2 = 0xff;
	for (int i = 0; i < 6; ++i)
	{
		if (g_held[i])
			j1 &= (uint8_t)~(1u << i);
		if (g_held[i + 6])
			j2 &= (uint8_t)~(1u << i);
	}
	joy1 = j1;
	joy2 = j2;
	g_inputRead = false;
	audioSamples = 0;

	uint64_t end = ((frameNo + 1) * (uint64_t)kCpuHz) / 60;
	while (absCycles < end)
	{
		stepStart = absCycles;
		absCycles += (uint64_t)cpu->StepOnce();
		EndTrace();
	}
	AccountTo(absCycles);
	++frameNo;

	if (g_rendering)
		Render();
}

void Machine::Render()
{
	const uint8_t *v = cv;   // VRAM at $C000
	for (int y = 0; y < kHeight; ++y)
	{
		const uint8_t *row = v + kVramBase + y * kStride;
		uint32_t *dst = g_picture + y * kWidth;
		for (int x = 0; x < kWidth; ++x)
			dst[x] = ((row[x >> 3] >> (x & 7)) & 1) ? 0xffffffffu : 0xff000000u;
	}
}

// ---- the memory hooks (trace bytes and watch hits) ---------------------

void TvgMemory::Z80_M1(word pc)
{
	g_instrPc = pc;
	if (g_traceEnabled)
	{
		g_pending.active = true;
		g_pending.pc = pc;
		g_pending.count = 0;
		if (mch)
			mch->BeginTrace();
	}
	if (g_memCallback)
		FireWatch(0, pc, 0, nullptr);
}

byte TvgMemory::Z80_MemRead(word addr, byte value, int t)
{
	(void)t;
	const bool fetch = fetching;
	fetching = false;
	if (!g_traceEnabled && g_watchTotal == 0)
		return value;

	// An opcode byte arrives flagged by Z80_Fetch; an operand byte is
	// read with PC already past it, so it lies between the
	// instruction's first byte and the PC as it stands now. Neither
	// is a data read, traced or watched.
	bool instructionByte = fetch;
	if (!instructionByte && mch && mch->cpu)
	{
		const uint16_t now = mch->cpu->PC();
		const uint16_t off = (uint16_t)(addr - g_instrPc);
		const uint16_t len = (uint16_t)(now - g_instrPc);
		instructionByte = off > 0 && off < len;
	}
	if (instructionByte)
	{
		if (g_pending.active && g_pending.count < 8)
			g_pending.bytes[g_pending.count++] = value;
		return value;
	}

	unsigned replacement = value;
	if (FireWatch(1, addr, value, &replacement))
		return (byte)replacement;
	return value;
}

bool TvgMemory::Z80_MemWrite(word addr, byte *value, int t)
{
	(void)t;
	unsigned replacement = *value;
	if (FireWatch(2, addr, *value, &replacement))
		*value = (byte)replacement;
	return true;
}

// ---- the port device ---------------------------------------------------

void PortDevice::IoRead(word port, byte *v, int tact)
{
	(void)tact;
	Machine &m = *mch;
	switch (port & 3)
	{
	case 0:
		m.Poll();
		if (m.variant == Machine::VAR_8255)
			*v = (byte)((m.ppiLatch[0] & ~m.ppiDir[0]) | (m.joy1 & m.ppiDir[0]));
		else if (m.variant == Machine::VAR_PIO)
		{
			uint8_t dir = (m.pioMode[0] == 0x40 || m.pioMode[0] == 0x80) ? 0xff : 0x00;
			*v = (byte)((m.joy1 & dir) | (m.pioLatch[0] & (uint8_t)~dir));
		}
		else
			*v = m.joy1;
		break;
	case 1:
		if (m.variant == Machine::VAR_2)
		{
			m.Poll();
			*v = m.joy2;
		}
		else if (m.variant == Machine::VAR_8255)
			*v = (byte)((m.ppiLatch[1] & ~m.ppiDir[1]) | (m.ppiDir[1] ? 0xff : 0));
		else
			*v = (byte)(m.pioMode[0] | (m.pioMode[1] >> 4));   // control/status
		break;
	case 2:
		if (m.variant == Machine::VAR_8255)
			*v = m.ppiLatch[2];
		else if (m.variant == Machine::VAR_PIO)
			*v = m.pioLatch[1];
		else
			*v = 0xff;   // TVG2: nothing drives the bus (see scope)
		break;
	default:   // 3: control port
		if (m.variant == Machine::VAR_PIO)
			*v = (byte)(m.pioMode[0] | (m.pioMode[1] >> 4));
		else if (m.variant == Machine::VAR_8255)
			*v = 0xff;
		else
			*v = 0xff;
		break;
	}
}

void PortDevice::IoWrite(word port, byte v, int tact)
{
	Machine &m = *mch;
	switch (port & 3)
	{
	case 0:
		if (m.variant == Machine::VAR_8255)
			m.ppiLatch[0] = v;
		else if (m.variant == Machine::VAR_PIO)
			m.pioLatch[0] = v;
		break;
	case 1:
		if (m.variant == Machine::VAR_8255)
			m.ppiLatch[1] = v;
		else if (m.variant == Machine::VAR_PIO)
		{
			if (v & 0x01)
			{
				if ((v & 0x0f) == 0x0f)
					m.pioMode[0] = (byte)(v & 0xc0);
				// $x3/$x7 interrupt-control words: the INT line is
				// unwired, so they change nothing observable here
			}
			// even bytes are interrupt vectors: stored nowhere needed
		}
		break;
	case 2:
		if (m.variant == Machine::VAR_8255)
		{
			m.ppiLatch[2] = v;
			m.spkLatch = v;
			if (!(m.ppiDir[2] & 0x01))   // PC0 an output
				m.SpeakerTo((v & 1) != 0, tact);
		}
		else if (m.variant == Machine::VAR_PIO)
		{
			m.pioLatch[1] = v;
			m.spkLatch = v;
			if (m.pioMode[1] != 0x40 && m.pioMode[1] != 0x80)   // B not input
				m.SpeakerTo((v & 1) != 0, tact);
		}
		else
		{
			m.spkLatch = v;
			m.SpeakerTo((v & 1) != 0, tact);
		}
		break;
	default:   // 3: control port
		if (m.variant == Machine::VAR_8255)
		{
			if (v & 0x80)
			{
				// mode set, mode 0 both groups: PA in bit4, PB in bit1,
				// PC upper in bit3, PC lower in bit0
				m.ppiDir[0] = (v & 0x10) ? 0xff : 0x00;
				m.ppiDir[1] = (v & 0x02) ? 0xff : 0x00;
				m.ppiDir[2] = (byte)(((v & 0x08) ? 0xf0 : 0) | ((v & 0x01) ? 0x0f : 0));
			}
		}
		else if (m.variant == Machine::VAR_PIO)
		{
			if (v & 0x01)
			{
				if ((v & 0x0f) == 0x0f)
					m.pioMode[1] = (byte)(v & 0xc0);
			}
		}
		break;
	}
}

static Machine g_machine;
static char g_loadError[512];

// ---- files ----------------------------------------------------------------------
static void *read_file(const char *name, long *size)
{
	FILE *f = fopen(name, "rb");
	if (!f)
		return nullptr;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *data = n > 0 ? malloc((size_t)n) : nullptr;
	if (data && fread(data, 1, (size_t)n, f) != (size_t)n)
	{
		free(data);
		data = nullptr;
	}
	fclose(f);
	*size = n;
	return data;
}

// ---- Intel HEX loading ---------------------------------------------------
// Isizu distributes his games as Intel HEX as well as binary, and both
// eZ80TVGAME (CSP's hex2bin) and vdmgr load them: accept .hex/.ihx
// (or a sniffed ':' record start) and flatten to the ROM image at
// $0000, $FF-padded like a short binary. Records are checksum-checked;
// types 00/01/02/04 are understood, the rest are refused by name.
static int HexVal(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

static bool HasHexExtension(const char *name)
{
	const size_t n = strlen(name);
	if (n < 4)
		return false;
	const char *e = name + n - 4;
	return (e[0] == '.' && (e[1] == 'h' || e[1] == 'H') && (e[2] == 'e' || e[2] == 'E') && (e[3] == 'x' || e[3] == 'X')) ||
		(e[0] == '.' && (e[1] == 'i' || e[1] == 'I') && (e[2] == 'h' || e[2] == 'H') && (e[3] == 'x' || e[3] == 'X'));
}

static bool SniffsAsHex(const uint8_t *data, long size)
{
	long i = 0;
	while (i < size && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n'))
		++i;
	return i + 2 < size && data[i] == ':' && HexVal(data[i + 1]) >= 0 && HexVal(data[i + 2]) >= 0;
}

enum HexResult { HEX_OK, HEX_BAD, HEX_TOO_LONG, HEX_EMPTY };

// Parses data into rom (already $FF-filled). *tooLongSize is the
// effective image size when HEX_TOO_LONG is returned.
static HexResult ParseHex(const uint8_t *data, long size, uint8_t *rom, long *tooLongSize)
{
	uint32_t base = 0;
	bool sawData = false, sawEof = false;
	long i = 0;
	while (i < size)
	{
		while (i < size && (data[i] == '\r' || data[i] == '\n' || data[i] == ' ' || data[i] == '\t'))
			++i;
		if (i >= size)
			break;
		if (data[i] != ':')
			return HEX_BAD;
		++i;
		// one record: ll aaaa tt [data] cc, hex pairs to end of line
		uint8_t rec[300];
		int n = 0;
		while (i < size && data[i] != '\n' && data[i] != '\r')
		{
			if (data[i] == ' ' || data[i] == '\t')
			{
				++i;
				continue;
			}
			if (i + 1 >= size)
				return HEX_BAD;
			int hi = HexVal(data[i]), lo = HexVal(data[i + 1]);
			if (hi < 0 || lo < 0 || n >= (int)sizeof rec)
				return HEX_BAD;
			rec[n++] = (uint8_t)((hi << 4) | lo);
			i += 2;
		}
		if (n < 5)
			return HEX_BAD;
		const int count = rec[0];
		if (n != count + 5)
			return HEX_BAD;
		unsigned sum = 0;
		for (int k = 0; k < n; ++k)
			sum += rec[k];
		if ((sum & 0xff) != 0)
			return HEX_BAD;
		const uint32_t addr = ((uint32_t)rec[1] << 8) | rec[2];
		const uint8_t type = rec[3];
		const uint8_t *payload = rec + 4;
		switch (type)
		{
		case 0x00:
		{
			uint32_t at = base + addr;
			if (count > 0 && at + (uint32_t)count - 1 > 0x7fff)
			{
				*tooLongSize = (long)(at + (uint32_t)count);
				return HEX_TOO_LONG;
			}
			for (int k = 0; k < count; ++k)
				rom[at + k] = payload[k];
			if (count > 0)
				sawData = true;
			break;
		}
		case 0x01:
			sawEof = true;
			break;
		case 0x02:
			if (count != 2)
				return HEX_BAD;
			base = (((uint32_t)payload[0] << 8) | payload[1]) << 4;
			break;
		case 0x04:
			if (count != 2)
				return HEX_BAD;
			base = (((uint32_t)payload[0] << 8) | payload[1]) << 16;
			break;
		default:
			return HEX_BAD;
		}
		if (sawEof)
			break;
	}
	if (!sawEof)
		return HEX_BAD;
	if (!sawData)
		return HEX_EMPTY;
	return HEX_OK;
}

// ---- flat bus access for the debugger domains --------------------------

static uint8_t BusRead32(int64_t addr)
{
	if (addr < 0x8000)
		return g_machine.rom[addr];
	if (addr < 0xc000)
		return g_machine.sysram[addr - 0x8000];
	if (addr < 0xe000)
		return g_machine.cv[addr - 0xc000];
	return 0xff;
}

static void BusWrite32(int64_t addr, uint8_t v)
{
	if (addr >= 0x8000 && addr < 0xc000)
		g_machine.sysram[addr - 0x8000] = v;
	else if (addr >= 0xc000 && addr < 0xe000)
		g_machine.cv[addr - 0xc000] = v;
	// ROM and the unused range take no writes
}

// ---- the exports -------------------------------------------------------

extern "C" {

ECL_EXPORT const char *GetLoadError(void) { return g_loadError; }
ECL_EXPORT const char *DescribeDips(void) { return ""; }

// the machines need no setting suggested: the package declares
// Z80TVG as the default for .rom/.bin
static char g_suggestion[128];
ECL_EXPORT const char *SuggestSettings(void)
{
	snprintf(g_suggestion, sizeof g_suggestion, "{\"values\":{},\"note\":\"\"}");
	return g_suggestion;
}

ECL_EXPORT int Init(void)
{
	g_loadError[0] = '\0';
	g_machine.EnsureBuilt();

	char setting[32] = "";
	g_machine.variant = Machine::VAR_8255;
	if (wbx_setting_str("machine", setting, sizeof setting) && strcmp(setting, "Z80TVG2") == 0)
		g_machine.variant = Machine::VAR_2;
	else if (wbx_setting_str("ioChip", setting, sizeof setting) && strcmp(setting, "Z80PIO") == 0)
		g_machine.variant = Machine::VAR_PIO;

	char gameName[256] = "";
	if (wbx_slot_count("game") > 0)
		wbx_slot_name("game", 0, gameName, sizeof gameName);
	else
	{
		// a game opened with no project is mounted under its own name
		FILE *f = fopen("rom.name", "rb");
		if (f)
		{
			size_t got = fread(gameName, 1, sizeof gameName - 1, f);
			gameName[got] = '\0';
			fclose(f);
		}
	}
	if (!gameName[0])
	{
		snprintf(g_loadError, sizeof g_loadError, "error.no_file");
		return 0;
	}
	long size = 0;
	uint8_t *bin = (uint8_t *)read_file(gameName, &size);
	if (!bin)
	{
		// read_file answers null for an empty file as for a missing
		// one; tell them apart so an empty ROM is refused as too
		// short, not as unreadable
		FILE *f = fopen(gameName, "rb");
		if (f)
		{
			fclose(f);
			snprintf(g_loadError, sizeof g_loadError, "error.too_short" TEXT_ARG "%s" TEXT_ARG "0", gameName);
		}
		else
			snprintf(g_loadError, sizeof g_loadError, "error.not_read" TEXT_ARG "%s", gameName);
		return 0;
	}
	if (size <= 0)
	{
		snprintf(g_loadError, sizeof g_loadError, "error.too_short" TEXT_ARG "%s" TEXT_ARG "%ld", gameName, size);
		free(bin);
		return 0;
	}
	memset(g_machine.rom, 0xff, sizeof g_machine.rom);
	if (HasHexExtension(gameName) || SniffsAsHex(bin, size))
	{
		long tooLong = 0;
		HexResult hr = ParseHex(bin, size, g_machine.rom, &tooLong);
		free(bin);
		if (hr == HEX_BAD)
		{
			snprintf(g_loadError, sizeof g_loadError, "error.bad_hex" TEXT_ARG "%s", gameName);
			return 0;
		}
		if (hr == HEX_TOO_LONG)
		{
			snprintf(g_loadError, sizeof g_loadError, "error.too_long" TEXT_ARG "%s" TEXT_ARG "%ld" TEXT_ARG "%d", gameName, tooLong, kRomSize);
			return 0;
		}
		if (hr == HEX_EMPTY)
		{
			snprintf(g_loadError, sizeof g_loadError, "error.too_short" TEXT_ARG "%s" TEXT_ARG "0", gameName);
			return 0;
		}
	}
	else
	{
		if (size > kRomSize)
		{
			snprintf(g_loadError, sizeof g_loadError, "error.too_long" TEXT_ARG "%s" TEXT_ARG "%ld" TEXT_ARG "%d", gameName, size, kRomSize);
			free(bin);
			return 0;
		}
		memcpy(g_machine.rom, bin, (size_t)size);
		free(bin);
	}
	// read at Init only (a movie records it like every setting);
	// ResetMachine does not clear it, and Init re-reads it here
	g_machine.lowPass = wbx_setting_bool("lowPass", 1) != 0;
	g_machine.lpState = 0;
	g_machine.ResetMachine();
	memset(g_picture, 0, sizeof g_picture);
	memset(g_held, 0, sizeof g_held);
	g_inputRead = false;
	return 1;
}

ECL_EXPORT int GetButtonCount(void) { return kButtons; }
ECL_EXPORT const char *GetButtonName(int32_t i) { return i >= 0 && i < kButtons ? kButtonNames[i] : ""; }
ECL_EXPORT int IsButtonActive(int32_t i) { return i >= 0 && i < kButtons; }
ECL_EXPORT void SetButton(int32_t i, int32_t state)
{
	if (i >= 0 && i < kButtons)
		g_held[i] = state != 0;
}

ECL_EXPORT int GetAxisCount(void) { return 0; }
ECL_EXPORT const char *GetAxisName(int32_t) { return ""; }
ECL_EXPORT int IsAxisActive(int32_t) { return 0; }
ECL_EXPORT void SetAxis(int32_t, int32_t) {}

ECL_EXPORT void FrameAdvance(uint64_t packed)
{
	(void)packed;
	g_machine.Frame();
}

ECL_EXPORT int InputWasRead(void) { return g_inputRead; }
ECL_EXPORT void SetRenderingEnabled(int on) { g_rendering = on != 0; }

ECL_EXPORT uint32_t *GetVideoBgra(void) { return g_picture; }
ECL_EXPORT int GetVideoWidth(void) { return kWidth; }
ECL_EXPORT int GetVideoHeight(void) { return kHeight; }
// CSP's pixel aspect (window aspect 280 over its 176x210) over this
// core's 176x226 union window: 140:113. The picture itself stays
// 176x226; the frontend stretches it to the aspect reported here.
ECL_EXPORT int GetDisplayAspectX(void) { return 140; }
ECL_EXPORT int GetDisplayAspectY(void) { return 113; }
ECL_EXPORT int GetVsyncNumerator(void) { return 60; }
ECL_EXPORT int GetVsyncDenominator(void) { return 1; }

ECL_EXPORT int16_t *GetAudio(void) { return g_machine.audio; }
ECL_EXPORT int GetAudioSampleCount(void) { return g_machine.audioSamples; }

// the memory domains: what the processor sees, by region. Read and
// written as bytes, with no side effects: a Video RAM read here does
// not toggle the speaker or count as the pads being polled.
ECL_EXPORT int GetMemoryDomainCount(void) { return 3; }
ECL_EXPORT const char *GetMemoryDomainName(int i)
{
	return i == 0 ? "ROM" : i == 1 ? "RAM" : i == 2 ? "VRAM" : "";
}
ECL_EXPORT uint8_t *GetMemoryDomainPtr(int i)
{
	return i == 0 ? g_machine.rom : i == 1 ? g_machine.sysram : i == 2 ? g_machine.cv : nullptr;
}
ECL_EXPORT int64_t GetMemoryDomainSize(int i)
{
	return i == 0 ? kRomSize : i == 1 ? kSysSize : i == 2 ? 0x2000 : 0;
}
ECL_EXPORT int GetMemoryDomainWritable(int i) { return i == 1 || i == 2; }

// the system bus: the whole 64 KB the CPU addresses
ECL_INVISIBLE static uint8_t g_busBuf[0x10000];
ECL_EXPORT int32_t GetBusCount(void) { return 1; }
ECL_EXPORT const char *GetBusName(int32_t bus) { return bus == 0 ? "System Bus" : ""; }
ECL_EXPORT int64_t GetBusSize(int32_t bus) { return bus == 0 ? 0x10000 : 0; }
ECL_EXPORT int32_t GetBusWritable(int32_t bus) { return bus == 0; }
ECL_EXPORT int32_t PeekBus(int32_t bus, int32_t addr)
{
	return bus == 0 && addr >= 0 && addr < 0x10000 ? BusRead32(addr) : 0;
}
static const int64_t kBusRanges[] = {0, 0x10000, -1};
ECL_EXPORT const int64_t *GetBusRanges(int32_t bus) { return bus == 0 ? kBusRanges : nullptr; }
ECL_EXPORT const uint8_t *ReadBus(int32_t bus, int64_t addr, int32_t len)
{
	if (bus != 0 || addr < 0 || len < 0)
		return g_busBuf;
	for (int32_t i = 0; i < len && addr + i < 0x10000; ++i)
		g_busBuf[i] = BusRead32(addr + i);
	return g_busBuf;
}
ECL_EXPORT void PokeBus(int32_t bus, int32_t addr, int32_t value)
{
	if (bus == 0 && addr >= 0 && addr < 0x10000)
		BusWrite32(addr, (uint8_t)value);
}

// ---- the trace sink, for the engine's Trace Logger ---------------------
ECL_EXPORT void TraceSetEnabled(int32_t on)
{
	g_traceEnabled = on != 0;
	if (!on)
	{
		trace_clear_buffer();
		g_pending.active = false;
	}
}
ECL_EXPORT int32_t TraceGetLineCount(void) { return g_traceLines; }
ECL_EXPORT int32_t TraceGetUsedBytes(void) { return g_traceUsed; }
ECL_EXPORT const char *TraceGetBuffer(void) { return g_trace; }
ECL_EXPORT void TraceClear(void) { trace_clear_buffer(); }
ECL_EXPORT int32_t TraceGetOverflow(void) { return g_traceOverflow; }
ECL_EXPORT const char *TraceGetHeader(void) { return "Z80 TV Game: PC and opcode bytes | AF, BC, DE, HL, IX, IY, SP"; }

// ---- registers ----------------------------------------------------------
static const char *const kRegisterNames[] = {
	"A", "F", "B", "C", "D", "E", "H", "L",
	"A'", "F'", "B'", "C'", "D'", "E'", "H'", "L'",
	"IX", "IY", "SP", "PC", "I", "R",
};
static const uint8_t kRegisterBits[] = {
	8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8,
	16, 16, 16, 16, 8, 8,
};
enum { kRegisters = 22 };

ECL_EXPORT int32_t GetRegisterCount(void) { return g_machine.cpu ? kRegisters : 0; }
ECL_EXPORT const char *GetRegisterName(int32_t i)
{
	return g_machine.cpu && i >= 0 && i < kRegisters ? kRegisterNames[i] : "";
}
ECL_EXPORT int32_t GetRegisterBits(int32_t i)
{
	return g_machine.cpu && i >= 0 && i < kRegisters ? kRegisterBits[i] : 0;
}
ECL_EXPORT int64_t GetRegisterValue(int32_t i)
{
	if (!g_machine.cpu || i < 0 || i >= kRegisters)
		return 0;
	TvgCpu &c = *g_machine.cpu;
	switch (i)
	{
	case 0: return c.AF() >> 8;
	case 1: return c.AF() & 0xff;
	case 2: return c.BC() >> 8;
	case 3: return c.BC() & 0xff;
	case 4: return c.DE() >> 8;
	case 5: return c.DE() & 0xff;
	case 6: return c.HL() >> 8;
	case 7: return c.HL() & 0xff;
	case 8: return c.AFShadow() >> 8;
	case 9: return c.AFShadow() & 0xff;
	case 10: return c.BCShadow() >> 8;
	case 11: return c.BCShadow() & 0xff;
	case 12: return c.DEShadow() >> 8;
	case 13: return c.DEShadow() & 0xff;
	case 14: return c.HLShadow() >> 8;
	case 15: return c.HLShadow() & 0xff;
	case 16: return c.IX();
	case 17: return c.IY();
	case 18: return c.SP();
	case 19: return c.PC();
	case 20: return c.I();
	case 21: return c.R();
	default: return 0;
	}
}
// SetRegisterValue's presence is what tells the engine registers can
// be written; it returns nothing, as the engine's kit registers call it.
ECL_EXPORT void SetRegisterValue(int32_t i, int64_t value)
{
	if (!g_machine.cpu || i < 0 || i >= kRegisters)
		return;
	TvgCpu &c = *g_machine.cpu;
	const uint8_t b = (uint8_t)value;
	const uint16_t w = (uint16_t)value;
	switch (i)
	{
	case 0: c.SetAF((uint16_t)((c.AF() & 0x00ff) | (b << 8))); break;
	case 1: c.SetAF((uint16_t)((c.AF() & 0xff00) | b)); break;
	case 2: c.SetBC((uint16_t)((c.BC() & 0x00ff) | (b << 8))); break;
	case 3: c.SetBC((uint16_t)((c.BC() & 0xff00) | b)); break;
	case 4: c.SetDE((uint16_t)((c.DE() & 0x00ff) | (b << 8))); break;
	case 5: c.SetDE((uint16_t)((c.DE() & 0xff00) | b)); break;
	case 6: c.SetHL((uint16_t)((c.HL() & 0x00ff) | (b << 8))); break;
	case 7: c.SetHL((uint16_t)((c.HL() & 0xff00) | b)); break;
	case 8: c.SetAFShadow((uint16_t)((c.AFShadow() & 0x00ff) | (b << 8))); break;
	case 9: c.SetAFShadow((uint16_t)((c.AFShadow() & 0xff00) | b)); break;
	case 10: c.SetBCShadow((uint16_t)((c.BCShadow() & 0x00ff) | (b << 8))); break;
	case 11: c.SetBCShadow((uint16_t)((c.BCShadow() & 0xff00) | b)); break;
	case 12: c.SetDEShadow((uint16_t)((c.DEShadow() & 0x00ff) | (b << 8))); break;
	case 13: c.SetDEShadow((uint16_t)((c.DEShadow() & 0xff00) | b)); break;
	case 14: c.SetHLShadow((uint16_t)((c.HLShadow() & 0x00ff) | (b << 8))); break;
	case 15: c.SetHLShadow((uint16_t)((c.HLShadow() & 0xff00) | b)); break;
	case 16: c.SetIX(w); break;
	case 17: c.SetIY(w); break;
	case 18: c.SetSP(w); break;
	case 19: c.SetPC(w); break;
	case 20: c.SetI(b); break;
	case 21: c.SetR(b); break;
	default: break;
	}
}
ECL_EXPORT int64_t GetExecutedCycles(void)
{
	return (int64_t)g_machine.absCycles;
}

// ---- memory watches -----------------------------------------------------
ECL_EXPORT const char *GetMemoryCallbackScopes(void) { return "System Bus"; }
ECL_EXPORT void SetMemoryCallback(uint64_t fn)
{
	g_memCallback = fn;
}
ECL_EXPORT int32_t AddMemoryWatch(int32_t kind, int32_t scope, uint64_t address)
{
	if (kind < 0 || kind >= kWatchKinds || scope != 0)
		return 0;
	if (address == UINT64_MAX)
	{
		if (!g_watchAny[kind])
		{
			g_watchAny[kind] = true;
			++g_watchTotal;
		}
		return 1;
	}
	if (address > 0xffff || g_watchAny[kind])
		return g_watchAny[kind] ? 1 : 0;
	for (int i = 0; i < g_watchCount[kind]; ++i)
		if (g_watchAddr[kind][i] == address)
			return 1;
	if (g_watchCount[kind] >= kWatchMax)
		return 0;
	g_watchAddr[kind][g_watchCount[kind]++] = (uint16_t)address;
	++g_watchTotal;
	return 1;
}
ECL_EXPORT void RemoveMemoryWatch(int32_t kind, int32_t scope, uint64_t address)
{
	if (kind < 0 || kind >= kWatchKinds || scope != 0)
		return;
	if (address == UINT64_MAX)
	{
		if (g_watchAny[kind])
		{
			g_watchAny[kind] = false;
			--g_watchTotal;
		}
		return;
	}
	for (int i = 0; i < g_watchCount[kind]; ++i)
	{
		if (g_watchAddr[kind][i] == address)
		{
			g_watchAddr[kind][i] = g_watchAddr[kind][--g_watchCount[kind]];
			--g_watchTotal;
			return;
		}
	}
}
// a read's byte and a write's byte may be replaced; an instruction's
// address is information, not a value
ECL_EXPORT int32_t GetMemoryCallbackReplaceable(void) { return (1 << 1) | (1 << 2); }
ECL_EXPORT const uint64_t *GetMemoryCallbackPc(void) { return &g_memPc; }

ECL_EXPORT int32_t GetSaveDataFileCount(void) { return 0; }
ECL_EXPORT const char *GetSaveDataFileName(int32_t) { return ""; }
ECL_EXPORT int64_t GetSaveDataFileSize(int32_t) { return 0; }
ECL_EXPORT const uint8_t *GetSaveDataFileBuffer(int32_t) { return nullptr; }

} // extern "C"
