// Instruction-level suites: "daa" and "fuse".
// Mirrors MrKWatkins.EmulatorTestSuites.Z80.Instruction.DAA and .Fuse in the C# library.
//
// Bus-cycle assertions are intentionally not checked (kCheckCycles is excluded): the C# Cycles lists and the
// FUSE MC/MR/MW/PC events describe a bus model the core does not have. Only registers, flags, memory, port
// writes and T-states are compared.

#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "state.h"
#include "suites.h"

namespace uspt {

namespace {

// ---------------------------------------------------------------------------
// File and text helpers
// ---------------------------------------------------------------------------

// The C# Instruction folder sits beside the Program folder that data_dir points at.
std::string InstructionDir(const std::string& data_dir)
{
	return data_dir + "/../Instruction";
}

bool ReadWholeFile(const std::string& path, std::string& out)
{
	FILE* f = fopen(path.c_str(), "rb");
	if (!f)
	{
		return false;
	}
	out.clear();
	char buffer[8192];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
	{
		out.append(buffer, n);
	}
	fclose(f);
	return true;
}

// Splits like StreamReader.ReadLine: a final newline does not start another line. A trailing CR is removed.
std::vector<std::string> SplitLines(const std::string& text)
{
	std::vector<std::string> lines;
	size_t start = 0;
	while (start < text.size())
	{
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
		{
			end = text.size();
		}
		std::string line = text.substr(start, end - start);
		if (!line.empty() && line.back() == '\r')
		{
			line.pop_back();
		}
		lines.push_back(line);
		start = end + 1;
	}
	return lines;
}

bool IsSpace(char c)
{
	return c == ' ' || c == '\t';
}

// Splits on whitespace, ignoring empty fields.
std::vector<std::string> Tokens(const std::string& line)
{
	std::vector<std::string> tokens;
	size_t i = 0;
	while (i < line.size())
	{
		while (i < line.size() && IsSpace(line[i]))
		{
			++i;
		}
		size_t start = i;
		while (i < line.size() && !IsSpace(line[i]))
		{
			++i;
		}
		if (i > start)
		{
			tokens.push_back(line.substr(start, i - start));
		}
	}
	return tokens;
}

bool IsBlank(const std::string& line)
{
	return Tokens(line).empty();
}

// Hex digits only, at most max_digits long (mirrors byte.Parse / ushort.Parse with AllowHexSpecifier).
bool ParseHex(const std::string& s, size_t max_digits, uint32_t& out)
{
	if (s.empty() || s.size() > max_digits)
	{
		return false;
	}
	uint32_t v = 0;
	for (char c : s)
	{
		uint32_t d;
		if (c >= '0' && c <= '9')
		{
			d = static_cast<uint32_t>(c - '0');
		}
		else if (c >= 'a' && c <= 'f')
		{
			d = static_cast<uint32_t>(c - 'a' + 10);
		}
		else if (c >= 'A' && c <= 'F')
		{
			d = static_cast<uint32_t>(c - 'A' + 10);
		}
		else
		{
			return false;
		}
		v = v * 16 + d;
	}
	out = v;
	return true;
}

bool ParseHex8(const std::string& s, uint8_t& out)
{
	uint32_t v;
	if (!ParseHex(s, 2, v))
	{
		return false;
	}
	out = static_cast<uint8_t>(v);
	return true;
}

bool ParseHex16(const std::string& s, uint16_t& out)
{
	uint32_t v;
	if (!ParseHex(s, 4, v))
	{
		return false;
	}
	out = static_cast<uint16_t>(v);
	return true;
}

bool ParseDecimal(const std::string& s, uint64_t& out)
{
	if (s.empty())
	{
		return false;
	}
	uint64_t v = 0;
	for (char c : s)
	{
		if (c < '0' || c > '9')
		{
			return false;
		}
		v = v * 10 + static_cast<uint64_t>(c - '0');
	}
	out = v;
	return true;
}

// Sequential reader over the lines of a file.
class LineCursor
{
public:
	explicit LineCursor(std::vector<std::string> lines) : lines_(std::move(lines)) {}

	bool Next(std::string& line)
	{
		if (pos_ >= lines_.size())
		{
			return false;
		}
		line = lines_[pos_++];
		return true;
	}

private:
	std::vector<std::string> lines_;
	size_t pos_ = 0;
};

// ---------------------------------------------------------------------------
// DAA
// ---------------------------------------------------------------------------

struct DaaTest
{
	std::string name;
	CpuState input;
	CpuState expected;
};

// Flag bits in F.
const uint8_t kFlagC = 0x01;
const uint8_t kFlagN = 0x02;
const uint8_t kFlagPV = 0x04;
const uint8_t kFlagH = 0x10;
const uint8_t kFlagZ = 0x40;

bool ParseFlagChar(char c, bool& out)
{
	if (c == '1')
	{
		out = true;
		return true;
	}
	if (c == '0')
	{
		out = false;
		return true;
	}
	return false;
}

// Parses one daaoutput.txt line. Columns follow DAATestSuite.ParseInput.
bool ParseDaaLine(const std::string& line, DaaTest& t, std::string& err)
{
	if (line.size() < 29)
	{
		err = "short DAA line: " + line;
		return false;
	}

	bool in_n, in_c, in_h, out_n, out_c, out_h;
	if (!ParseFlagChar(line[2], in_n) || !ParseFlagChar(line[6], in_c) || !ParseFlagChar(line[10], in_h) ||
		!ParseFlagChar(line[17], out_n) || !ParseFlagChar(line[21], out_c) || !ParseFlagChar(line[25], out_h))
	{
		err = "bad flag character in DAA line: " + line;
		return false;
	}

	uint8_t in_a, out_a;
	if (!ParseHex8(line.substr(12, 2), in_a) || !ParseHex8(line.substr(27, 2), out_a))
	{
		err = "bad hex value in DAA line: " + line;
		return false;
	}

	uint8_t in_f = 0;
	if (in_n) in_f |= kFlagN;
	if (in_c) in_f |= kFlagC;
	if (in_h) in_f |= kFlagH;

	// Expected F: N, C, H from the file; Z and PV derived from A; X, Y and S copied from A.
	uint8_t out_f = 0;
	if (out_n) out_f |= kFlagN;
	if (out_c) out_f |= kFlagC;
	if (out_h) out_f |= kFlagH;
	if (out_a == 0) out_f |= kFlagZ;
	int bits = 0;
	for (int b = 0; b < 8; ++b)
	{
		bits += (out_a >> b) & 1;
	}
	if (bits % 2 == 0)
	{
		out_f |= kFlagPV;  // Even parity sets PV.
	}
	out_f |= static_cast<uint8_t>(out_a & 0xA8);

	t.name = line;

	t.input.af = static_cast<uint16_t>((in_a << 8) | in_f);
	t.input.pc = 0x0000;
	t.input.r = 0x00;
	t.input.memory = {{0x0000, 0x27}};  // DAA opcode.

	t.expected.af = static_cast<uint16_t>((out_a << 8) | out_f);
	t.expected.pc = 0x0001;
	t.expected.r = 0x01;
	t.expected.q = out_f;  // The flags were updated, so Q matches F.
	t.expected.tstates = 4;
	return true;
}

CaseResult RunDaaTest(const DaaTest& t)
{
	CaseResult r;
	auto z80 = std::make_unique<Z80Harness>();
	ApplyInput(t.input, *z80);
	z80->ExecuteInstruction();
	r.failure = CompareState(t.expected, *z80, kCheckAllExceptCycles, {});
	r.passed = r.failure.empty();
	r.tstates = z80->TStates();
	return r;
}

std::unique_ptr<Suite> BuildDaaSuite(const std::string& dir)
{
	auto suite = std::make_unique<Suite>("daa");
	const std::string path = dir + "/DAA/daaoutput.txt";
	std::string text;
	if (!ReadWholeFile(path, text))
	{
		suite->SetError("cannot read " + path);
		return suite;
	}

	for (const std::string& line : SplitLines(text))
	{
		// Same filter as DAATestSuite: skip blank lines and anything not starting with 'N'.
		if (IsBlank(line) || line[0] != 'N')
		{
			continue;
		}
		DaaTest t;
		std::string err;
		if (!ParseDaaLine(line, t, err))
		{
			suite->cases.clear();
			suite->SetError(err);
			return suite;
		}
		suite->cases.push_back(Case{t.name, [t]() { return RunDaaTest(t); }});
	}
	return suite;
}

// ---------------------------------------------------------------------------
// Fuse
// ---------------------------------------------------------------------------

struct FuseTest
{
	std::string name;
	CpuState input;             // io_reads come from the PR events of tests.expected, as in FuseTestSuite.
	uint64_t min_tstates = 0;   // Run until the T-state count reaches this (FuseZ80InputState.MinimumTStatesToRun).
	CpuState expected;          // io_writes come from the PW events.
};

// A FUSE event line: "<time> <type> <address> [<data>]".
struct FuseEventLine
{
	std::string type;
	uint16_t address = 0;
	bool has_data = false;
	uint8_t data = 0;
};

bool ParseFuseEvent(const std::string& line, FuseEventLine& ev, std::string& err)
{
	auto c = Tokens(line);
	if (c.size() != 3 && c.size() != 4)
	{
		err = "bad event line: " + line;
		return false;
	}
	uint64_t time;
	if (!ParseDecimal(c[0], time))
	{
		err = "bad event time: " + line;
		return false;
	}
	static const std::set<std::string> kTypes = {"MR", "MW", "MC", "PR", "PW", "PC", "NR"};
	if (kTypes.count(c[1]) == 0)
	{
		err = "unknown event type in line: " + line;
		return false;
	}
	ev.type = c[1];
	if (!ParseHex16(c[2], ev.address))
	{
		err = "bad event address: " + line;
		return false;
	}
	ev.has_data = c.size() == 4;
	if (ev.has_data && !ParseHex8(c[3], ev.data))
	{
		err = "bad event data: " + line;
		return false;
	}
	return true;
}

// Mirrors FuseFormat.ParseRegisters: 13 hex words in fixed order.
bool ParseFuseRegisters(const std::string& line, CpuState& s, std::string& err)
{
	auto r = Tokens(line);
	if (r.size() < 13)
	{
		err = "bad register line: " + line;
		return false;
	}
	uint16_t* fields[13] = {&s.af, &s.bc, &s.de, &s.hl, &s.shadow_af, &s.shadow_bc, &s.shadow_de,
		&s.shadow_hl, &s.ix, &s.iy, &s.sp, &s.pc, &s.wz};
	for (size_t i = 0; i < 13; ++i)
	{
		if (!ParseHex16(r[i], *fields[i]))
		{
			err = "bad register value in line: " + line;
			return false;
		}
	}
	return true;
}

// Mirrors FuseFormat.ParseInterrupts: I R IFF1 IFF2 IM Halted TStates.
// The last value is the minimum T-states for an input state and the expected T-states for an expected state.
bool ParseFuseInterrupts(const std::string& line, CpuState& s, uint64_t& tstates, std::string& err)
{
	auto f = Tokens(line);
	if (f.size() < 7)
	{
		err = "bad interrupt line: " + line;
		return false;
	}
	if (!ParseHex8(f[0], s.i) || !ParseHex8(f[1], s.r) || !ParseHex8(f[4], s.im) || !ParseDecimal(f[6], tstates))
	{
		err = "bad interrupt line: " + line;
		return false;
	}
	s.iff1 = f[2] == "1";
	s.iff2 = f[3] == "1";
	s.halted = f[5] == "1";
	return true;
}

// Mirrors FuseFormat.ParseMemory: "<address> <byte>... -1". The last token is dropped, as in the C# code.
bool ParseFuseMemory(const std::string& line, std::vector<std::pair<uint16_t, uint8_t>>& memory, std::string& err)
{
	auto m = Tokens(line);
	if (m.empty())
	{
		return true;
	}
	uint16_t address;
	if (!ParseHex16(m[0], address))
	{
		err = "bad memory address: " + line;
		return false;
	}
	for (size_t i = 1; i + 1 < m.size(); ++i)
	{
		uint8_t value;
		if (!ParseHex8(m[i], value))
		{
			err = "bad memory byte: " + line;
			return false;
		}
		memory.emplace_back(address, value);
		address = static_cast<uint16_t>(address + 1);
	}
	return true;
}

// Reads the memory block that follows the interrupt line, ending at "-1" or a blank line.
bool ReadFuseMemoryBlock(LineCursor& cursor, std::vector<std::pair<uint16_t, uint8_t>>& memory, std::string& err)
{
	std::string line;
	while (cursor.Next(line))
	{
		if (IsBlank(line) || line == "-1")
		{
			break;
		}
		if (!ParseFuseMemory(line, memory, err))
		{
			return false;
		}
	}
	return true;
}

// Parses tests.in and tests.expected into the list of FUSE tests, in file order.
bool ParseFuseFiles(const std::string& dir, std::vector<FuseTest>& tests, std::string& err)
{
	std::string in_text;
	std::string exp_text;
	if (!ReadWholeFile(dir + "/Fuse/tests.in", in_text))
	{
		err = "cannot read " + dir + "/Fuse/tests.in";
		return false;
	}
	if (!ReadWholeFile(dir + "/Fuse/tests.expected", exp_text))
	{
		err = "cannot read " + dir + "/Fuse/tests.expected";
		return false;
	}

	// Expected states: name, then event lines (indented), then register, interrupt and memory lines.
	std::map<std::string, CpuState> expected;
	LineCursor ex(SplitLines(exp_text));
	std::string line;
	while (ex.Next(line))
	{
		if (IsBlank(line))
		{
			continue;
		}
		const std::string name = line;
		CpuState state;
		std::vector<PortEvent> reads;
		std::vector<PortEvent> writes;

		std::string regs;
		bool have_regs = false;
		while (ex.Next(line))
		{
			if (line.empty() || !IsSpace(line[0]))
			{
				regs = line;
				have_regs = true;
				break;
			}
			FuseEventLine ev;
			if (!ParseFuseEvent(line, ev, err))
			{
				return false;
			}
			if (ev.type == "PR")
			{
				reads.emplace_back(ev.address, ev.data);
			}
			else if (ev.type == "PW")
			{
				writes.emplace_back(ev.address, ev.data);
			}
		}
		if (!have_regs)
		{
			err = "truncated tests.expected at " + name;
			return false;
		}

		std::string ints;
		if (!ParseFuseRegisters(regs, state, err))
		{
			return false;
		}
		if (!ex.Next(ints) || !ParseFuseInterrupts(ints, state, state.tstates, err))
		{
			if (err.empty())
			{
				err = "truncated tests.expected at " + name;
			}
			return false;
		}
		if (!ReadFuseMemoryBlock(ex, state.memory, err))
		{
			return false;
		}
		state.io_reads = reads;
		state.io_writes = writes;

		if (expected.count(name) != 0)
		{
			err = "duplicate expected test " + name;
			return false;
		}
		expected.emplace(name, std::move(state));
	}

	// Inputs, in file order.
	LineCursor in(SplitLines(in_text));
	std::set<std::string> seen;
	while (in.Next(line))
	{
		if (IsBlank(line))
		{
			continue;
		}
		FuseTest t;
		t.name = line;
		if (!seen.insert(t.name).second)
		{
			err = "duplicate input test " + t.name;
			return false;
		}

		std::string regs;
		std::string ints;
		if (!in.Next(regs) || !in.Next(ints))
		{
			err = "truncated tests.in at " + t.name;
			return false;
		}
		if (!ParseFuseRegisters(regs, t.input, err) || !ParseFuseInterrupts(ints, t.input, t.min_tstates, err) ||
			!ReadFuseMemoryBlock(in, t.input.memory, err))
		{
			if (err.empty())
			{
				err = "bad input for test " + t.name;
			}
			return false;
		}

		auto it = expected.find(t.name);
		if (it == expected.end())
		{
			err = "no expected state for test " + t.name;
			return false;
		}
		t.expected = it->second;
		// Port reads for the input come from the expected file, as FuseTestCase does.
		t.input.io_reads = t.expected.io_reads;
		tests.push_back(std::move(t));
	}
	return true;
}

// Upper bound on instruction steps per case. Stops a core that never advances T-states from hanging the run.
const uint64_t kMaxFuseSteps = 100000;

CaseResult RunFuseTest(const FuseTest& t)
{
	CaseResult r;
	auto z80 = std::make_unique<Z80Harness>();
	ScriptedIo io(t.input.io_reads);
	z80->SetIoHooks(&io);
	ApplyInput(t.input, *z80);

	// Execute at least once, then until the minimum T-states are reached (FuseTestCase.Execute).
	uint64_t steps = 0;
	do
	{
		z80->ExecuteInstruction();
		if (++steps > kMaxFuseSteps)
		{
			r.failure = "instruction did not reach the minimum T-states";
			r.tstates = z80->TStates();
			return r;
		}
	} while (z80->TStates() < t.min_tstates);

	// Q is excluded by default in the C# Fuse suite (FuseTestSuite.DefaultAssertions).
	r.failure = CompareState(t.expected, *z80, kCheckAllExceptCycles & ~kCheckQ, io.writes());
	r.passed = r.failure.empty();
	r.tstates = z80->TStates();
	return r;
}

std::unique_ptr<Suite> BuildFuseSuite(const std::string& dir)
{
	auto suite = std::make_unique<Suite>("fuse");
	std::vector<FuseTest> tests;
	std::string err;
	if (!ParseFuseFiles(dir, tests, err))
	{
		suite->SetError(err);
		return suite;
	}
	for (const FuseTest& t : tests)
	{
		suite->cases.push_back(Case{t.name, [t]() { return RunFuseTest(t); }});
	}
	return suite;
}

}  // namespace

void AddInstructionSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out)
{
	const std::string dir = InstructionDir(data_dir);
	out.push_back(BuildDaaSuite(dir));
	out.push_back(BuildFuseSuite(dir));
}

}  // namespace uspt
