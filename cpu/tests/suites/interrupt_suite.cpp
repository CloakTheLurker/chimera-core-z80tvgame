// Interrupt suite (floooh/chips-test z80-int), ported from
// MrKWatkins.EmulatorTestSuites.Z80.Interrupt.
//
// The C# suite steps the CPU one T-state at a time and also asserts the bus cycle
// type of every T-state. This core stamps every access with its T-state but still
// executes whole instructions, and the interrupt sequence is atomic. The port below
// therefore asserts the same architectural facts - interrupt modes, IFF state, stack
// contents, return address, HALT latch, EI delay and overlapped instructions - at
// instruction boundaries. Per-T-state bus assertions are not reproduced.

#include "suites.h"

#include <cstdio>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "../harness/z80_harness.h"

namespace uspt {

namespace {

class FixedIo : public IoHooks
{
public:
	explicit FixedIo(uint8_t value) : value_(value) {}
	void Set(uint8_t value) { value_ = value; }
	uint8_t OnRead(uint16_t, int) override { return value_; }

private:
	uint8_t value_;
};

// Small runner that samples the interrupt line at instruction boundaries and honours the
// EI delay (no interrupt is accepted directly after an EI; a second EI re-arms the delay).
struct Ctx
{
	explicit Ctx(uint8_t io_value = 0xFF) : io(io_value)
	{
		z80.SetIoHooks(&io);
	}

	Z80Harness z80;
	FixedIo io;
	std::vector<std::string> failures;
	bool int_line = false;
	bool defer = false;

	void SetIo(uint8_t value) { io.Set(value); }

	void Load(uint16_t address, std::initializer_list<uint8_t> bytes)
	{
		uint16_t a = address;
		for (uint8_t b : bytes)
		{
			z80.Memory().Poke(a++, b);
		}
	}

	void Check(bool condition, const std::string& message)
	{
		if (!condition)
		{
			failures.push_back(message);
		}
	}

	void CheckEq(uint32_t actual, uint32_t expected, const char* what)
	{
		if (actual != expected)
		{
			char buffer[160];
			snprintf(buffer, sizeof(buffer), "%s should be 0x%X but was 0x%X", what, expected, actual);
			failures.push_back(buffer);
		}
	}

	uint16_t PushedWord() const
	{
		uint16_t sp = z80.SP();
		return static_cast<uint16_t>(z80.Memory().Peek(sp) | (z80.Memory().Peek(static_cast<uint16_t>(sp + 1)) << 8));
	}

	// Services a pending interrupt at an instruction boundary. Returns true if one was taken.
	bool AcceptIfDue()
	{
		if (int_line && z80.IFF1() && !defer)
		{
			z80.AcceptInterrupt();
			int_line = false;
			return true;
		}
		return false;
	}

	// Executes one instruction, or services the interrupt first.
	void Step()
	{
		if (AcceptIfDue())
		{
			return;
		}
		bool is_ei = z80.Memory().Peek(z80.PC()) == 0xFB;
		z80.ExecuteInstruction();
		defer = is_ei;
	}

	void Run(int count)
	{
		for (int i = 0; i < count; ++i)
		{
			Step();
		}
	}
};

using Setup = void (*)(Ctx&);
using Verify = void (*)(Ctx&);

struct CaseDef
{
	const char* name;
	Setup setup;
	Verify verify;
};

// ---------------------------------------------------------------------------
// Cases
// ---------------------------------------------------------------------------
void SetupMode0(Ctx& c)
{
	c.z80.SetSP(0x0100);
	// EI; IM 0; LD SP,0x1122; NOP x3; JR -5
	c.Load(0x0000, {0xFB, 0xED, 0x46, 0x31, 0x22, 0x11, 0x00, 0x00, 0x00, 0x18, 0xFB});
	// LD A,0x33; RETI
	c.Load(0x0038, {0x3E, 0x33, 0xED, 0x4D});
	c.Run(4);  // EI, IM 0, LD SP,0x1122, NOP
	c.CheckEq(c.z80.IM(), 0, "IM");
	c.CheckEq(c.z80.SP(), 0x1122, "SP");
	c.int_line = true;
	c.Step();  // accepted before the NOP at 0x0007
}

void VerifyMode0(Ctx& c)
{
	c.Check(!c.z80.IFF1(), "IFF1 should be cleared while handling an interrupt");
	c.Check(!c.z80.IFF2(), "IFF2 should be cleared while handling an interrupt");
	c.CheckEq(c.z80.SP(), 0x1120, "SP (two bytes pushed)");
	c.CheckEq(c.PushedWord(), 0x0007, "pushed return address");
	c.CheckEq(c.z80.PC(), 0x0038, "PC (IM 0 dispatches via RST 0x38)");
	c.Run(2);  // LD A,0x33; RETI
	c.CheckEq(c.z80.AF() >> 8, 0x33, "A after the handler");
	c.CheckEq(c.z80.SP(), 0x1122, "SP after RETI");
	c.CheckEq(c.z80.PC(), 0x0007, "PC after RETI");
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 stay cleared after RETI");
}

void SetupMode1(Ctx& c)
{
	c.z80.SetSP(0x0100);
	// EI; IM 1; NOP x3; JR -5
	c.Load(0x0000, {0xFB, 0xED, 0x56, 0x00, 0x00, 0x00, 0x18, 0xFB});
	c.Load(0x0038, {0x3E, 0x33, 0xED, 0x4D});
	c.Run(3);  // EI, IM 1, NOP at 0x0003
	c.CheckEq(c.z80.IM(), 1, "IM");
	c.int_line = true;
	c.Step();
}

void VerifyMode1(Ctx& c)
{
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 should be cleared");
	c.CheckEq(c.z80.SP(), 0x00FE, "SP (two bytes pushed)");
	c.CheckEq(c.PushedWord(), 0x0004, "pushed return address");
	c.CheckEq(c.z80.PC(), 0x0038, "PC (IM 1 vector)");
	c.Run(2);
	c.CheckEq(c.z80.AF() >> 8, 0x33, "A after the handler");
	c.CheckEq(c.z80.SP(), 0x0100, "SP after RETI");
	c.CheckEq(c.z80.PC(), 0x0004, "PC after RETI");
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 stay cleared after RETI");
}

void SetupMode2(Ctx& c)
{
	c.z80.SetSP(0x0100);
	c.SetIo(0xE0);  // acknowledge byte supplied by the device
	// EI; IM 2; LD A,1; LD I,A; NOP x3; JR -5; NOP; LD A,0x33; RETI
	c.Load(0x0000, {0xFB, 0xED, 0x5E, 0x3E, 0x01, 0xED, 0x47, 0x00, 0x00, 0x00, 0x18, 0xFB, 0x00, 0x3E, 0x33, 0xED, 0x4D});
	c.z80.Memory().Poke(0x01E0, 0x0D);
	c.z80.Memory().Poke(0x01E1, 0x00);
	c.Run(4);  // EI, IM 2, LD A,1, LD I,A
	c.CheckEq(c.z80.I(), 0x01, "I");
	c.CheckEq(c.z80.PC(), 0x0007, "PC after setup");
	c.int_line = true;
	c.Step();
}

void VerifyMode2(Ctx& c)
{
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 should be cleared");
	c.CheckEq(c.z80.SP(), 0x00FE, "SP (two bytes pushed)");
	c.CheckEq(c.PushedWord(), 0x0007, "pushed return address");
	c.CheckEq(c.z80.PC(), 0x000D, "PC (IM 2 vector target)");
	c.CheckEq(c.z80.WZ(), 0x000D, "WZ after the IM 2 jump");
	c.Run(2);
	c.CheckEq(c.z80.AF() >> 8, 0x33, "A after the handler");
	c.CheckEq(c.z80.SP(), 0x0100, "SP after RETI");
	c.CheckEq(c.z80.PC(), 0x0007, "PC after RETI");
}

void SetupDisabled(Ctx& c)
{
	c.z80.SetSP(0x0100);
	c.Load(0x0000, {0xF3, 0x00, 0x00});  // DI; NOP; NOP
	c.Run(1);
	c.CheckEq(c.z80.PC(), 0x0001, "PC after DI");
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 should be cleared after DI");
	c.int_line = true;
	c.Run(2);
}

void VerifyDisabled(Ctx& c)
{
	// The interrupt line was asserted for two instructions but no interrupt was taken.
	c.CheckEq(c.z80.PC(), 0x0003, "PC after continuing with interrupts disabled");
	c.CheckEq(c.z80.SP(), 0x0100, "SP should be unchanged");
}

void SetupDeferredDuringEi(Ctx& c)
{
	c.z80.SetSP(0x0100);
	c.Load(0x0000, {0xFB, 0xED, 0x56, 0xFB, 0xFB, 0x00});  // EI; IM 1; EI; EI; NOP
	c.Run(2);  // EI, IM 1
	// The interrupt line rises while an EI is executing. EI delays acceptance by one
	// instruction, and a second EI re-arms that delay.
	c.Run(1);  // first EI
	c.int_line = true;
	c.Run(2);  // second EI, NOP
	c.CheckEq(c.z80.PC(), 0x0006, "PC before the interrupt is finally taken");
	c.Check(c.int_line, "interrupt should still be pending after the EI delay");
	c.Step();  // now accepted
}

void VerifyDeferredDuringEi(Ctx& c)
{
	c.Check(!c.int_line, "interrupt should have been accepted after the EI delay");
	c.CheckEq(c.z80.SP(), 0x00FE, "SP after the interrupt was taken");
	c.CheckEq(c.PushedWord(), 0x0006, "pushed return address");
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 should be cleared");
}

void SetupHalt(Ctx& c)
{
	c.Load(0x0000, {0x76, 0xE7});  // HALT; RST 0x20
	c.Run(1);
}

void VerifyHalt(Ctx& c)
{
	c.Check(c.z80.Halted(), "HALT should latch the halted state");
	c.CheckEq(c.z80.PC(), 0x0001, "PC advances past HALT and stays on the next opcode");
	uint8_t r_before = c.z80.R();
	c.Run(3);  // halted cycles
	c.CheckEq(c.z80.PC(), 0x0001, "PC stays on the repeated opcode read while halted");
	c.CheckEq(c.z80.R(), static_cast<uint8_t>(r_before + 3), "R increments during halted cycles");
	c.Check(c.z80.Halted(), "still halted");
}

void SetupInterruptResetsHalt(Ctx& c)
{
	c.z80.SetSP(0x0100);
	c.Load(0x0000, {0xFB, 0xED, 0x56, 0x76, 0xE7});  // EI; IM 1; HALT; RST 0x20
	c.Load(0x0038, {0xED, 0x4D});                    // RETI
	c.Run(3);  // EI, IM 1, HALT
	c.Check(c.z80.Halted(), "HALT should latch before the interrupt");
	c.int_line = true;
	c.Step();
}

void VerifyInterruptResetsHalt(Ctx& c)
{
	c.Check(!c.z80.Halted(), "interrupt should clear the halted state");
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 should be cleared");
	c.CheckEq(c.z80.SP(), 0x00FE, "SP after the interrupt was taken");
	c.CheckEq(c.PushedWord(), 0x0004, "pushed return address is the opcode after HALT");
	c.CheckEq(c.z80.PC(), 0x0038, "PC (IM 1 vector)");
	c.Run(1);  // RETI
	c.CheckEq(c.z80.SP(), 0x0100, "SP after RETI");
	c.CheckEq(c.z80.PC(), 0x0004, "PC after RETI");
	c.Check(!c.z80.Halted(), "RETI does not re-enter HALT");
}

void SetupOverlap(Ctx& c, uint8_t im_opcode)
{
	c.z80.SetSP(0x0100);
	c.Load(0x0000, {0xFB, 0xED, im_opcode, 0x3C, 0xE7});  // EI; IM x; INC A; RST 0x20
	c.Load(0x0038, {0xED, 0x4D});                         // RETI
	c.Run(2);  // EI, IM x
	c.Run(1);  // INC A completes; the interrupt line rises during it
	c.int_line = true;
	c.Step();
}

void SetupOverlapMode0(Ctx& c) { SetupOverlap(c, 0x46); }
void SetupOverlapMode1(Ctx& c) { SetupOverlap(c, 0x56); }
void SetupOverlapMode2(Ctx& c) { SetupOverlap(c, 0x5E); }

void VerifyOverlap(Ctx& c)
{
	c.CheckEq(c.z80.AF() >> 8, 1, "INC A should complete before the interrupt is handled");
	c.Check(!c.z80.IFF1() && !c.z80.IFF2(), "IFF1/IFF2 should be cleared");
	c.CheckEq(c.z80.SP(), 0x00FE, "SP after the interrupt was taken");
	c.CheckEq(c.PushedWord(), 0x0004, "pushed return address is after INC A");
	c.CheckEq(c.z80.PC(), 0x0038, "PC (IM 0/1 vector)");  // checked for modes 0 and 1 below
}

const CaseDef kCases[] = {
	{"Mode 0", SetupMode0, VerifyMode0},
	{"Mode 1", SetupMode1, VerifyMode1},
	{"Mode 2", SetupMode2, VerifyMode2},
	{"Interrupts do not trigger if disabled", SetupDisabled, VerifyDisabled},
	{"Interrupts do not trigger during EI", SetupDeferredDuringEi, VerifyDeferredDuringEi},
	{"HALT stays on the next opcode", SetupHalt, VerifyHalt},
	{"Interrupt resets Halted", SetupInterruptResetsHalt, VerifyInterruptResetsHalt},
	{"Interrupt fully executes overlapped instruction {Mode 0}", SetupOverlapMode0, VerifyOverlap},
	{"Interrupt fully executes overlapped instruction {Mode 1}", SetupOverlapMode1, VerifyOverlap},
	{"Interrupt fully executes overlapped instruction {Mode 2}", SetupOverlapMode2, nullptr},
};

}  // namespace

void AddInterruptSuites(const std::string&, std::vector<std::unique_ptr<Suite>>& out)
{
	auto suite = std::make_unique<Suite>("interrupt");
	for (const CaseDef& definition : kCases)
	{
		suite->cases.push_back(uspt::Case{definition.name, [definition]() {
			CaseResult result;
			Ctx ctx;
			definition.setup(ctx);
			if (definition.verify != nullptr)
			{
				definition.verify(ctx);
			}
			else
			{
				// Mode 2 overlap: the C# case only checks up to the acknowledge, because the
				// vector table is not initialised in that test. Check the same facts here.
				ctx.CheckEq(ctx.z80.AF() >> 8, 1, "INC A should complete before the interrupt is handled");
				ctx.Check(!ctx.z80.IFF1() && !ctx.z80.IFF2(), "IFF1/IFF2 should be cleared");
				ctx.CheckEq(ctx.z80.SP(), 0x00FE, "SP after the interrupt was taken");
				ctx.CheckEq(ctx.PushedWord(), 0x0004, "pushed return address is after INC A");
			}
			result.tstates = ctx.z80.TStates();
			if (!ctx.failures.empty())
			{
				result.failure = ctx.failures.front();
				for (size_t i = 1; i < ctx.failures.size() && i < 4; ++i)
				{
					result.failure += "; " + ctx.failures[i];
				}
			}
			else
			{
				result.passed = true;
			}
			return result;
		}});
	}
	out.push_back(std::move(suite));
}

}  // namespace uspt
