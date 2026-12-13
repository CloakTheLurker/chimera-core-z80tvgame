// SingleStep test suite (github.com/SingleStepTests/z80), ported from
// MrKWatkins.EmulatorTestSuites.Z80.Instruction.SingleStep.
//
// Each TestCases file is a Brotli stream (C# BrotliStream) holding:
//   7-bit encoded step count, then per step:
//     input state    : Z80State (see ReadState)
//     expected state : Z80State
//     cycles         : 7-bit count, then per cycle u16 address, u8 data, u8 (bit7 = has data, bits0-6 = pins)
//     ports          : 7-bit count, then per entry u16 port, u8 value, u8 bool (non-zero = write)
// Multi-byte values are little-endian. 7-bit encoded ints are LEB128 style (low groups first).

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include <brotli/decode.h>

#include "state.h"
#include "suites.h"

namespace uspt {

namespace {

// Everything the C# DefaultAssertions check (All & ~Halted). Bus cycles are excluded: this core does not
// model bus cycles, so the cycle list is read (to skip it and to count T-states) but its contents are not asserted.
const uint32_t kChecks = kCheckAllExceptCycles & ~kCheckHalted;

struct ParseError : std::runtime_error
{
	using std::runtime_error::runtime_error;
};

// Sequential little-endian reader over the decompressed stream. Throws ParseError on overrun.
class Reader
{
public:
	explicit Reader(const std::vector<uint8_t>& data) : data_(data) {}

	uint8_t U8()
	{
		Need(1);
		return data_[pos_++];
	}

	uint16_t U16()
	{
		Need(2);
		uint16_t v = static_cast<uint16_t>(data_[pos_] | (data_[pos_ + 1] << 8));
		pos_ += 2;
		return v;
	}

	// Equivalent of BinaryReader.Read7BitEncodedInt.
	int Int7()
	{
		uint32_t result = 0;
		for (int shift = 0; shift < 35; shift += 7)
		{
			uint8_t b = U8();
			result |= static_cast<uint32_t>(b & 0x7F) << shift;
			if ((b & 0x80) == 0)
			{
				return static_cast<int>(result);
			}
		}
		throw ParseError("malformed 7-bit encoded integer");
	}

	// Equivalent of BinaryReader.ReadBoolean: any non-zero byte is true.
	bool Bool() { return U8() != 0; }

	void Skip(size_t n)
	{
		Need(n);
		pos_ += n;
	}

private:
	void Need(size_t n) const
	{
		if (pos_ + n > data_.size())
		{
			throw ParseError("unexpected end of decompressed data");
		}
	}

	const std::vector<uint8_t>& data_;
	size_t pos_ = 0;
};

// Reads a Z80State (the common part of Z80InputState and Z80ExpectedState), including memory.
void ReadState(Reader& r, CpuState& s)
{
	s.af = r.U16();
	s.bc = r.U16();
	s.de = r.U16();
	s.hl = r.U16();
	s.ix = r.U16();
	s.iy = r.U16();
	s.sp = r.U16();
	s.pc = r.U16();
	s.wz = r.U16();
	s.i = r.U8();
	s.r = r.U8();
	s.q = r.U8();
	s.shadow_af = r.U16();
	s.shadow_bc = r.U16();
	s.shadow_de = r.U16();
	s.shadow_hl = r.U16();

	uint8_t interrupts = r.U8();
	s.iff1 = (interrupts & 0x01) != 0;
	s.iff2 = (interrupts & 0x02) != 0;
	s.im = static_cast<uint8_t>((interrupts & 0x0C) >> 2);

	int memory_count = r.Int7();
	s.memory.clear();
	s.memory.reserve(static_cast<size_t>(memory_count));
	for (int f = 0; f < memory_count; ++f)
	{
		uint16_t address = r.U16();
		uint8_t value = r.U8();
		s.memory.emplace_back(address, value);
	}
}

std::string Hex4(uint16_t v)
{
	char buffer[8];
	snprintf(buffer, sizeof(buffer), "%04X", v);
	return buffer;
}

// Port hook for one step. Feeds the scripted port reads and records port writes. Mirrors the C# InstructionIO:
// a read with no scripted value left, or from a different port than scripted, is a failure.
class StepIo : public IoHooks
{
public:
	// Prepares the hook for a new step. Clears all state from the previous step.
	void Begin(const std::vector<PortEvent>& reads)
	{
		reads_ = reads;
		next_ = 0;
		writes_.clear();
		error_.clear();
	}

	uint8_t OnRead(uint16_t port, int tact) override
	{
		(void)tact;
		if (next_ >= reads_.size())
		{
			Fail("Unexpected IO read from " + Hex4(port) + ".");
			return 0xFF;
		}
		const PortEvent& expected = reads_[next_++];
		if (port != expected.first)
		{
			Fail("Unexpected IO read from " + Hex4(port) + "; expected " + Hex4(expected.first) + ".");
		}
		return expected.second;
	}

	void OnWrite(uint16_t port, uint8_t v, int tact) override
	{
		(void)tact;
		writes_.emplace_back(port, v);
	}

	const std::string& error() const { return error_; }
	const std::vector<PortEvent>& writes() const { return writes_; }

private:
	void Fail(const std::string& message)
	{
		if (error_.empty())
		{
			error_ = message;
		}
	}

	std::vector<PortEvent> reads_;
	size_t next_ = 0;
	std::vector<PortEvent> writes_;
	std::string error_;
};

// Puts the harness into the state the C# SingleStepTestCase creates (z80.Reset() then Initialize(input)),
// executes one instruction and compares the result. Returns an empty string on success.
//
// Everything Step() depends on is either reset here or written by ApplyInput: registers, shadow registers,
// I, R, Q, IFF1/2, IM, halted, memory and the T-state counter. Core fields that are not reset (eipos, fetches,
// reg_unused) are used only by Update()/Replay() and by the unused register slot, which Step() does not depend on.
// In bus mode only the memory and IO access schedule is compared; the state checks belong to the state suite.
std::string ExecuteStep(Z80Harness& z80, StepIo& io, const CpuState& input, const CpuState& expected, bool bus_mode)
{
	io.Begin(input.io_reads);
	z80.Reset();
	z80.ResetCpu();
	z80.Memory().Clear();
	ApplyInput(input, z80);
	z80.ClearBusEvents();
	z80.ExecuteInstruction();

	if (!io.error().empty())
	{
		return io.error();
	}
	if (bus_mode)
	{
		return CompareBus(expected.bus, z80.BusEvents());
	}
	return CompareState(expected, z80, kChecks, io.writes());
}

// Builds the expected memory and IO accesses from the raw cycle list. Raw data for a read is on the cycle after
// the read (the C# CycleAdjustor 'Start' method moves it); writes carry their own data.
struct RawCycle
{
	uint16_t addr;
	uint8_t data;
	bool has_data;
	uint8_t pins;
};

std::vector<BusExpect> BuildBus(const std::vector<RawCycle>& cycles)
{
	// Pins: Read = 1, Write = 2, Memory = 4, IO = 8. MemRead 5, MemWrite 6, IORead 9, IOWrite 10.
	std::vector<BusExpect> bus;
	for (size_t i = 0; i < cycles.size(); ++i)
	{
		const RawCycle& c = cycles[i];
		const RawCycle* next = i + 1 < cycles.size() ? &cycles[i + 1] : nullptr;
		uint8_t kind = 0;
		int data = -1;
		switch (c.pins)
		{
		case 5:
			kind = 1;  // BUS_MEM_READ
			data = next && next->has_data ? next->data : -1;
			break;
		case 6:
			kind = 2;  // BUS_MEM_WRITE
			data = c.has_data ? c.data : -1;
			break;
		case 9:
			kind = 3;  // BUS_IO_READ
			data = next && next->has_data ? next->data : -1;
			break;
		case 10:
			kind = 4;  // BUS_IO_WRITE
			data = c.has_data ? c.data : -1;
			break;
		default:
			continue;
		}
		bus.push_back(BusExpect{static_cast<int>(i), kind, c.addr, data});
	}
	return bus;
}

// Decompresses a complete Brotli stream. Returns an empty string on success, otherwise an error message.
std::string DecompressBrotli(const std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
	std::unique_ptr<BrotliDecoderState, void (*)(BrotliDecoderState*)> state(
		BrotliDecoderCreateInstance(nullptr, nullptr, nullptr), BrotliDecoderDestroyInstance);
	if (!state)
	{
		return "could not create Brotli decoder";
	}

	out.clear();
	std::vector<uint8_t> chunk(64 * 1024);
	size_t available_in = in.size();
	const uint8_t* next_in = in.data();
	for (;;)
	{
		size_t available_out = chunk.size();
		uint8_t* next_out = chunk.data();
		BrotliDecoderResult result = BrotliDecoderDecompressStream(state.get(), &available_in, &next_in,
			&available_out, &next_out, nullptr);
		size_t produced = chunk.size() - available_out;
		out.insert(out.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(produced));

		switch (result)
		{
		case BROTLI_DECODER_RESULT_SUCCESS:
			return "";
		case BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT:
			continue;
		case BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT:
			return "Brotli stream is truncated";
		default:
			return std::string("Brotli error: ") + BrotliDecoderErrorString(BrotliDecoderGetErrorCode(state.get()));
		}
	}
}

// Reads a whole file in binary mode. ReadFileBytes in program_suites.cpp is file-local, so it is not used here.
bool ReadWholeFile(const std::string& path, std::vector<uint8_t>& out)
{
	FILE* f = fopen(path.c_str(), "rb");
	if (!f)
	{
		return false;
	}
	out.clear();
	uint8_t buffer[16 * 1024];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
	{
		out.insert(out.end(), buffer, buffer + n);
	}
	fclose(f);
	return true;
}

// Runs one test case (one TestCases file). Steps are parsed and executed one at a time.
CaseResult RunCase(const std::string& path, bool bus_mode)
{
	CaseResult result;

	std::vector<uint8_t> compressed;
	if (!ReadWholeFile(path, compressed))
	{
		result.failure = "could not read " + path;
		return result;
	}

	std::vector<uint8_t> data;
	std::string error = DecompressBrotli(compressed, data);
	compressed.clear();
	compressed.shrink_to_fit();
	if (!error.empty())
	{
		result.failure = error;
		return result;
	}

	Reader reader(data);
	int step_count = 0;
	try
	{
		step_count = reader.Int7();
	}
	catch (const ParseError& e)
	{
		result.failure = std::string("parse error: ") + e.what();
		return result;
	}

	// Constructing a harness is expensive (opcode tables, 64K port dispatch table), so one harness is reused for
	// the whole case. ExecuteStep resets it before every step. Failing steps are re-run on a fresh harness below.
	StepIo io;
	std::unique_ptr<Z80Harness> z80 = std::make_unique<Z80Harness>(&io);
	if (bus_mode)
	{
		z80->EnableBusRecording(true);
	}

	for (int index = 0; index < step_count; ++index)
	{
		CpuState input;
		CpuState expected;
		uint64_t cycle_count = 0;
		try
		{
			ReadState(reader, input);
			ReadState(reader, expected);

			// Cycles: C# CycleAdjustor.AdjustTo(Start) keeps one entry per raw cycle, so the count is the T-state count.
			int cycles = reader.Int7();
			std::vector<RawCycle> raw;
			raw.reserve(static_cast<size_t>(cycles));
			for (int f = 0; f < cycles; ++f)
			{
				RawCycle c;
				c.addr = reader.U16();
				c.data = reader.U8();
				uint8_t flags = reader.U8();
				c.has_data = (flags & 0x80) != 0;
				c.pins = flags & 0x7F;
				raw.push_back(c);
			}
			expected.bus = BuildBus(raw);
			cycle_count = static_cast<uint64_t>(cycles);

			int ports = reader.Int7();
			for (int f = 0; f < ports; ++f)
			{
				uint16_t port = reader.U16();
				uint8_t value = reader.U8();
				bool is_write = reader.Bool();
				if (is_write)
				{
					expected.io_writes.emplace_back(port, value);
				}
				else
				{
					input.io_reads.emplace_back(port, value);
				}
			}
		}
		catch (const ParseError& e)
		{
			result.failure = "step " + std::to_string(index) + ": parse error: " + e.what();
			return result;
		}

		expected.tstates = cycle_count;

		std::string failure = ExecuteStep(*z80, io, input, expected, bus_mode);
		if (!failure.empty())
		{
			// Confirm on a fresh harness. If the fresh run passes, state leaked from an earlier step.
			StepIo fresh_io;
			std::unique_ptr<Z80Harness> fresh = std::make_unique<Z80Harness>(&fresh_io);
			if (bus_mode)
			{
				fresh->EnableBusRecording(true);
			}
			std::string fresh_failure = ExecuteStep(*fresh, fresh_io, input, expected, bus_mode);
			if (fresh_failure.empty())
			{
				failure += " (passes on a fresh harness: state leaked between steps)";
			}
			else
			{
				failure = fresh_failure;
			}
			char in[160];
			snprintf(in, sizeof(in), " [in: AF=%04X BC=%04X DE=%04X HL=%04X PC=%04X SP=%04X R=%02X]", input.af, input.bc, input.de, input.hl, input.pc, input.sp, input.r);
			result.failure = "step " + std::to_string(index) + ": " + failure + in;
			return result;
		}
	}

	result.passed = true;
	result.output = std::to_string(step_count) + " steps";
	return result;
}

}  // namespace

void AddSingleStepSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out)
{
	// The test cases live with the C# suite, next to Program/ (data_dir defaults to .../Z80/Program).
	const std::string dir = data_dir + "/../Instruction/SingleStep/TestCases";
	std::error_code ec;
	const bool have_dir = std::filesystem::is_directory(dir, ec);

	std::vector<std::string> names;
	if (have_dir)
	{
		for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
		{
			if (entry.is_regular_file(ec))
			{
				names.push_back(entry.path().filename().string());
			}
		}
		std::sort(names.begin(), names.end());
	}

	// "singlestep" checks registers, flags, memory, IO writes and T-states. "singlestep-bus" checks only the
	// memory and IO access schedule against the cycle list.
	for (bool bus_mode : {false, true})
	{
		auto suite = std::make_unique<Suite>(bus_mode ? "singlestep-bus" : "singlestep");
		if (!have_dir)
		{
			suite->SetError("SingleStep TestCases directory not found: " + dir);
		}
		for (const std::string& name : names)
		{
			const std::string path = dir + "/" + name;
			suite->cases.push_back(Case{name, [path, bus_mode]() { return RunCase(path, bus_mode); }});
		}
		out.push_back(std::move(suite));
	}
}

}  // namespace uspt
