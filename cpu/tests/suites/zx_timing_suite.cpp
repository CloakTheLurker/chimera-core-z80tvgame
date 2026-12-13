// ZX Spectrum 48K timing suite (https://www.zxspectrum4.net/op_timing.php).
// Port of MrKWatkins.EmulatorTestSuites.ZXSpectrum.Timing (TimingTestSuite.cs, TimingTestCase.cs).
//
// The test program runs on the real 48K ROM from a snapshot. Its expected results are stored in
// the snapshot memory, so the only external inputs are the ROM and the four screen dumps.
//
// Status: frame interrupts are modelled, but there is no ULA memory/IO contention yet. The Z80 core is
// instruction-granular, so contention needs per-access T-state hooks in the core first.
// Contended cases are therefore expected to fail until that exists.

#include "suites.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>

#include "../harness/z80_harness.h"

namespace uspt {

namespace {

// Descriptions copied from TimingTestSuite.cs (RegularTestDescriptions), in order.
static const char* const kRegularDescriptions[] = {
	"JR; INC BC; LD BC,(nn);LD (nn),BC",
	"INC dd; DEC dd",
	"NOP; LD r,r; INC r; DEC r",
	"(ADD/ADC/SUB/SBC/AND/XOR/OR/CP) A,r & A,(HL)",
	"EXX; EX AF,AF'; EX DE,HL",
	"; DAA; CPL; CCF; SCF",
	"PUSH dd; POP dd;EX (SP),HL",
	"RLA; RAA; RLCA; RRCA; RLD; RRD",
	"LD HL,nn; LD HL,(nn); LD (nn),HL; LD (HL),n",
	"PUSH; POP; CALL; JP cc; [ALL FLAGS RESET]",
	"PUSH; POP; CALL; JP cc; [ALL FLAGS SET]",
	"RLC/RRC/RL/RR/SLA/SRA/SRL r & (HL)",
	"BIT b,r",
	"SET b,r; RES b,r",
	"IM 0 1 2; LD A,I; LD I,A; LD R,A; LD A,R",
	"LD SP,HL; ADD HL,dd; ADC HL,dd; SBC HL,dd",
	"(ADD/ADC/SUB/SBC/AND/XOR/OR/CP) A,0-3",
	"(ADD/ADC/SUB/SBC/AND/XOR/OR/CP) A,4-7",
	"LD r,n; LD rr,nn;LD A,(nn);LD (nn),A;LD dd,(nn);LD (nn),dd",
	"LD r,(ss); LD (ss),r",
	"PUSH ii;POP ii; LD (ii+n),r; LD (ii+n),n",
	"LD A,(ii+n); LD r,(ii+n)",
	"LD A,(IX+n); LD r,(IX+n); BIT (IX+n);RES (iX+n);SET (IX+n)",
	"LD A,(IY+n); LD r,(IY+n);BIT (IY+n);RES (IY+n);SET (IY+n)",
	"(ADD/ADC/SUB/SBC/AND/XOR/OR/CP) A,(IX+n)",
	"(ADD/ADC/SUB/SBC/AND/XOR/OR/CP) A,(IX+n)",
	"BIT (HL);RES (HL);SET (HL);INC (HL);DEC (HL)",
	"RET; RET cc; RETI; RETN",
	"CALL CC,n; JR cc,n; DJNZ",
	"LDI; LDIR; LDD; LDDR",
	"CPI; CPIR; CPD; CPDR",
	"INI; INIR; IND; INDR",
	"OUTI; OTIR; OUTD; OTDR",
	"RST 18",
};

const char* const kPortIoDescription = "IN A,(n); OUT (n),A; IN r,(C); OUT (C),r";

constexpr uint64_t kMaximumTStates = 10000000;
constexpr uint16_t kRandomizeUsrRoutine = 0x34B6;
constexpr uint16_t kTestMachineCode = 0xC000;
constexpr uint16_t kStopAddress = 0xBC28;
constexpr uint16_t kTestNumberAddress = 40000;
constexpr uint16_t kContendedFlagAddress = 40002;
constexpr uint16_t kActualResultAddress = 0xEF00;
constexpr uint16_t kExpectedResultAddress = 0xE200;
constexpr uint16_t kLateTimingOffset = 512;
constexpr size_t kScreenSize = 6912;

// ULA frame interrupt. The 48K ULA asserts INT at the start of every 69888 T-state frame for 32 T-states.
// It is accepted at an instruction boundary inside that window when IFF1 is set, but not directly after EI.
// Frame zero is the TStates value at StartFrame(), which resets the clock.
constexpr uint64_t kFrameTStates = 69888;
constexpr uint64_t kIntWindow = 32;

struct FrameInt
{
	bool enabled = false;
	bool after_ei = false;
	uint64_t served_frame = UINT64_MAX;
};

using Image = std::vector<uint8_t>;

class NullIoValue : public IoHooks
{
public:
	explicit NullIoValue(uint8_t value) : value_(value) {}
	uint8_t OnRead(uint16_t, int) override { return value_; }

private:
	uint8_t value_;
};

struct Resources
{
	Image base;  // 64K: ROM in 0x0000-0x3FFF, snapshot RAM above
	Image screens[4];  // 35-uncontended, 35-contended, 36-contended, 37-contended
	bool has_screen[4] = {false, false, false, false};
};

struct Result
{
	uint8_t r;
	uint16_t loop;
	uint16_t sp;
};

bool ReadBytes(const std::string& path, Image& out)
{
	FILE* f = fopen(path.c_str(), "rb");
	if (!f) return false;
	out.clear();
	uint8_t buffer[8192];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0) out.insert(out.end(), buffer, buffer + n);
	fclose(f);
	return true;
}

// Loads the RAM of a .z80 version 2 or 3 snapshot into a 64K image. Registers are not loaded: the C# suite uses memory only.
bool LoadZ80Memory(const Image& file, Image& out, std::string& error)
{
	if (file.size() < 32)
	{
		error = "snapshot too short";
		return false;
	}
	if (file[6] != 0 || file[7] != 0)
	{
		error = "only .z80 version 2 and 3 snapshots are supported";
		return false;
	}
	uint16_t ext_len = static_cast<uint16_t>(file[30] | (file[31] << 8));
	size_t pos = 32 + ext_len;
	while (pos + 3 <= file.size())
	{
		uint16_t len = static_cast<uint16_t>(file[pos] | (file[pos + 1] << 8));
		uint8_t page = file[pos + 2];
		pos += 3;
		uint32_t addr;
		switch (page)
		{
		case 4: addr = 0x8000; break;
		case 5: addr = 0xC000; break;
		case 8: addr = 0x4000; break;
		default: addr = 0xFFFFFFFF; break;  // ROM or unused page
		}
		if (len == 0xFFFF)
		{
			len = 16384;
			if (pos + len > file.size()) { error = "truncated snapshot block"; return false; }
			if (addr != 0xFFFFFFFF) memcpy(&out[addr], &file[pos], 16384);
			pos += len;
			continue;
		}
		if (pos + len > file.size()) { error = "truncated snapshot block"; return false; }
		size_t end = pos + len;
		size_t p = pos;
		uint32_t dst = addr;
		while (p < end)
		{
			// Compressed run: ED ED count value.
			if (p + 3 < end && file[p] == 0xED && file[p + 1] == 0xED)
			{
				uint8_t count = file[p + 2];
				uint8_t value = file[p + 3];
				for (int i = 0; i < count; ++i)
				{
					if (addr != 0xFFFFFFFF && dst < 0x10000) out[dst] = value;
					dst++;
				}
				p += 4;
			}
			else
			{
				if (addr != 0xFFFFFFFF && dst < 0x10000) out[dst] = file[p];
				dst++;
				p++;
			}
		}
		pos = end;
	}
	return true;
}

uint16_t PeekWord(const TestMemory& m, uint32_t addr)
{
	return static_cast<uint16_t>(m.Peek(static_cast<uint16_t>(addr)) | (m.Peek(static_cast<uint16_t>(addr + 1)) << 8));
}

// Executes one instruction, accepting the frame interrupt first when it is due.
void RunStep(Z80Harness& z80, FrameInt& frame)
{
	if (frame.enabled)
	{
		uint64_t t = z80.TStates();
		uint64_t frame_number = t / kFrameTStates;
		if ((t % kFrameTStates) < kIntWindow && frame_number != frame.served_frame && z80.IFF1() && !frame.after_ei)
		{
			z80.AcceptInterrupt();
			frame.served_frame = frame_number;
			frame.after_ei = false;
			return;
		}
	}
	frame.after_ei = z80.Memory().Peek(z80.PC()) == 0xFB;  // EI: the next boundary must not accept INT
	z80.ExecuteInstruction();
}

// Shared setup for every timing case: copies memory, sets the test number and contention flag, then runs the
// ROM USR routine until the test machine code starts. Returns an error string on failure, empty on success.
std::string InitMachine(Z80Harness& z80, const Resources& res, uint8_t test_number, bool contended, bool null_io, NullIoValue& null_hooks)
{
	z80.Memory().SetRomArea(0x0000, 0x3FFF);
	if (null_io)
	{
		z80.SetIoHooks(&null_hooks);
	}
	z80.Memory().Copy(0x0000, res.base.data(), 65536);
	z80.SetSP(0xFFFE);
	z80.Memory().Poke(kTestNumberAddress, test_number);
	z80.Memory().Poke(kContendedFlagAddress, contended ? 1 : 0);
	z80.SetPC(kRandomizeUsrRoutine);
	z80.SetBC(49152);
	FrameInt none;
	while (z80.PC() != kTestMachineCode)
	{
		RunStep(z80, none);
		if (z80.TStates() > kMaximumTStates)
		{
			return "Program test exceeded the T-state limit while entering the test machine code.";
		}
	}
	return "";
}

Result ReadActual(const Z80Harness& z80)
{
	return Result{z80.Memory().Peek(kActualResultAddress), PeekWord(z80.Memory(), kActualResultAddress + 1), PeekWord(z80.Memory(), kActualResultAddress + 3)};
}

Result ReadExpected(const Z80Harness& z80, bool late, uint8_t test_number, bool contended)
{
	uint32_t address = kExpectedResultAddress + test_number * 10 + (contended ? 5 : 0);
	if (late) address += kLateTimingOffset;
	return Result{z80.Memory().Peek(static_cast<uint16_t>(address)), PeekWord(z80.Memory(), address + 1), PeekWord(z80.Memory(), address + 3)};
}

// Runs the machine code to the stop address. Returns an error string on timeout.
std::string ExecuteToStop(Z80Harness& z80, FrameInt& frame)
{
	while (z80.PC() != kStopAddress)
	{
		RunStep(z80, frame);
		if (z80.TStates() > kMaximumTStates)
		{
			char buffer[200];
			snprintf(buffer, sizeof(buffer), "Program test exceeded %llu T-states without reaching stop address 0x%04X. PC=0x%04X.",
				static_cast<unsigned long long>(kMaximumTStates), kStopAddress, z80.PC());
			return buffer;
		}
	}
	return "";
}

// Early or late ULA timing, detected by running test 0 with null IO, as TimingTestCase.DetectTiming does.
struct Detection
{
	bool ok = false;
	bool late = false;
	std::string error;
};

Detection DetectTiming(const Resources& res)
{
	Detection d;
	Z80Harness z80(nullptr, true);
	NullIoValue io(0xBF);
	std::string err = InitMachine(z80, res, 0, false, true, io);
	if (err.empty())
	{
		// The emulator frame clock runs without StartFrame in the detection path, so frame interrupts are on.
		z80.ResetTStates();
		FrameInt frame;
		frame.enabled = true;
		err = ExecuteToStop(z80, frame);
	}
	if (!err.empty())
	{
		d.error = err;
		return d;
	}
	Result actual = ReadActual(z80);
	if (actual.loop == 0 && actual.sp == 49478 && (actual.r == 2 || actual.r == 122))
	{
		d.ok = true;
		d.late = actual.r == 122;
	}
	else
	{
		char buffer[200];
		snprintf(buffer, sizeof(buffer), "Could not detect timings. Actual result was R=%u loop=%u sp=%u.", actual.r, actual.loop, actual.sp);
		d.error = buffer;
	}
	return d;
}

struct TimingCase
{
	uint8_t test_number;
	std::string description;
	bool contended;
};

std::vector<TimingCase> EnumerateCases()
{
	std::vector<TimingCase> cases;
	const size_t regular = sizeof(kRegularDescriptions) / sizeof(kRegularDescriptions[0]);
	for (size_t i = 0; i < regular; ++i) cases.push_back({static_cast<uint8_t>(i + 1), kRegularDescriptions[i], false});
	cases.push_back({35, kPortIoDescription, false});
	for (size_t i = 0; i < regular; ++i) cases.push_back({static_cast<uint8_t>(i + 1), kRegularDescriptions[i], true});
	cases.push_back({35, std::string(kPortIoDescription) + " [CLS]", true});
	cases.push_back({36, std::string(kPortIoDescription) + " [13]", true});
	cases.push_back({37, std::string(kPortIoDescription) + " [21]", true});
	return cases;
}

int ScreenIndex(uint8_t test_number, bool contended)
{
	if (test_number == 35) return contended ? 1 : 0;
	if (test_number == 36 && contended) return 2;
	if (test_number == 37 && contended) return 3;
	return -1;
}

}  // namespace

void AddZxTimingSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out)
{
	auto suite = std::make_unique<Suite>("zx-timing");

	// data_dir is ".../EmulatorTestSuites/src/MrKWatkins.EmulatorTestSuites.Z80/Program".
	const std::string src = data_dir + "/../../";
	const std::string timing = src + "MrKWatkins.EmulatorTestSuites.ZXSpectrum/Timing/";

	auto res = std::make_shared<Resources>();
	Image rom, snapshot_file;
	if (!ReadBytes(data_dir + "/MarkWoodmass/ZXSpectrum48k.rom", rom) || rom.size() < 0x4000)
	{
		suite->SetError("cannot read ZXSpectrum48k.rom");
		out.push_back(std::move(suite));
		return;
	}
	if (!ReadBytes(timing + "timing_tests_48k_v1.0.z80", snapshot_file))
	{
		suite->SetError("cannot read timing_tests_48k_v1.0.z80");
		out.push_back(std::move(suite));
		return;
	}
	res->base.assign(65536, 0);
	memcpy(res->base.data(), rom.data(), 0x4000);
	std::string error;
	if (!LoadZ80Memory(snapshot_file, res->base, error))
	{
		suite->SetError(error);
		out.push_back(std::move(suite));
		return;
	}

	const char* screen_files[4] = {"35-uncontended.scr", "35-contended.scr", "36-contended.scr", "37-contended.scr"};
	for (int i = 0; i < 4; ++i)
	{
		if (ReadBytes(timing + "Screens/" + screen_files[i], res->screens[i]) && res->screens[i].size() == kScreenSize)
		{
			res->has_screen[i] = true;
		}
	}

	// Early/late detection is shared by every case. Computed on first use.
	auto detection = std::make_shared<std::optional<Detection>>();

	for (const TimingCase& c : EnumerateCases())
	{
		std::string name = "Test " + std::to_string(c.test_number) + " {" + (c.contended ? "Contended" : "Uncontended") + "} " + c.description;
		const uint8_t test_number = c.test_number;
		const bool contended = c.contended;
		const bool requires_screen = test_number >= 35 && test_number <= 37;

		suite->cases.push_back(uspt::Case{name, [res, detection, test_number, contended, requires_screen]() {
			CaseResult result;
			if (!detection->has_value())
			{
				*detection = DetectTiming(*res);
			}
			const Detection& d = detection->value();
			if (!d.ok)
			{
				result.failure = d.error;
				return result;
			}

			Z80Harness z80(nullptr, true);
			NullIoValue null_io(0xBF);
			std::string err = InitMachine(z80, *res, test_number, contended, !requires_screen, null_io);
			if (err.empty() && requires_screen)
			{
				int index = ScreenIndex(test_number, contended);
				if (index < 0 || !res->has_screen[index])
				{
					err = "screen dump not available";
				}
				else
				{
					z80.Memory().Copy(0x4000, res->screens[index].data(), kScreenSize);
				}
			}
			FrameInt frame;
			if (err.empty())
			{
				// StartFrame: the frame clock restarts at zero and frame interrupts begin.
				z80.ResetTStates();
				frame.enabled = true;
				err = ExecuteToStop(z80, frame);
			}
			result.tstates = z80.TStates();
			if (!err.empty())
			{
				result.failure = err;
				return result;
			}

			Result actual = ReadActual(z80);
			Result expected = ReadExpected(z80, d.late, test_number, contended);
			char buffer[200];
			if (actual.r != expected.r)
			{
				snprintf(buffer, sizeof(buffer), "Expected R to be %u but was %u.", expected.r, actual.r);
				result.failure = buffer;
			}
			else if (actual.loop != expected.loop)
			{
				snprintf(buffer, sizeof(buffer), "Expected loop to be %u but was %u.", expected.loop, actual.loop);
				result.failure = buffer;
			}
			else if (actual.sp != expected.sp)
			{
				snprintf(buffer, sizeof(buffer), "Expected sp to be %u but was %u.", expected.sp, actual.sp);
				result.failure = buffer;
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
