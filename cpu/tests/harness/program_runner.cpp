#include "program_runner.h"

#include <cstdio>
#include <cstring>

namespace uspt {

namespace {

// Watches the output for the pass and fail strings, as ResultWatchingOutput does.
class ResultWatcher
{
public:
	enum class Result { None, Passed, Failed, Skipped };

	explicit ResultWatcher(const ProgramTest& test)
		: passed_(test.passed_string), error_(test.error_string), skipped_(test.skipped_string) {}

	void WriteLine()
	{
		error_index_ = 0;
		passed_index_ = 0;
		skipped_index_ = 0;
	}

	void Write(uint8_t byte)
	{
		char c = static_cast<char>(byte);
		if (result_ != Result::None)
		{
			return;
		}
		if (CheckForString(c, error_, error_index_))
		{
			result_ = Result::Failed;
		}
		else if (CheckForString(c, passed_, passed_index_))
		{
			result_ = Result::Passed;
		}
		else if (!skipped_.empty() && CheckForString(c, skipped_, skipped_index_))
		{
			result_ = Result::Skipped;
		}
	}

	Result result() const { return result_; }

private:
	static bool CheckForString(char c, const std::string& to_check, int& index)
	{
		if (to_check.empty())
		{
			return false;
		}
		if (c != to_check[index])
		{
			index = 0;
			return false;
		}
		if (index == static_cast<int>(to_check.size()) - 1)
		{
			index = 0;
			return true;
		}
		index++;
		return false;
	}

	std::string passed_;
	std::string error_;
	std::string skipped_;
	int error_index_ = 0;
	int passed_index_ = 0;
	int skipped_index_ = 0;
	Result result_ = Result::None;
};

// Records the program's output and feeds it to the result watcher.
class ProgramIo
{
public:
	ProgramIo(ResultWatcher& watcher, std::string& out) : watcher_(watcher), out_(out) {}

	void Write(uint8_t byte)
	{
		out_.push_back(static_cast<char>(byte));
		watcher_.Write(byte);
	}

	void WriteLine()
	{
		out_.push_back('\n');
		watcher_.WriteLine();
	}

private:
	ResultWatcher& watcher_;
	std::string& out_;
};

// ZX Spectrum RST 0x10 print handler, used by the Mark Woodmass and Raxoft tests.
class ZxPrinter
{
public:
	explicit ZxPrinter(ProgramIo& io) : io_(io) {}

	void Handle(uint8_t c)
	{
		switch (state_)
		{
		case State::Normal:
			WriteNormal(c);
			break;
		case State::TabRead:
			WriteTabRead(c);
			break;
		case State::TabLengthRead:
			state_ = State::Normal;
			break;
		}
	}

private:
	enum class State { Normal, TabRead, TabLengthRead };

	void WriteNormal(uint8_t c)
	{
		switch (c)
		{
		case 0x7F:  // copyright symbol
			io_.Write(0xA9);
			line_length_++;
			break;
		case 0x17:  // tab
			state_ = State::TabRead;
			break;
		case 0x0D:  // carriage return
			io_.WriteLine();
			line_length_ = 0;
			break;
		default:
			if (c >= 0x20 && c < 0x7F)
			{
				io_.Write(c);
				line_length_++;
			}
			break;
		}
	}

	void WriteTabRead(uint8_t c)
	{
		int pad_to_16 = 16 - line_length_;
		int full_padding = c + pad_to_16;
		for (int f = 0; f < full_padding; ++f)
		{
			io_.Write(' ');
		}
		line_length_ += full_padding;
		state_ = State::TabLengthRead;
	}

	ProgramIo& io_;
	int line_length_ = 0;
	State state_ = State::Normal;
};

// CP/M BDOS subset used by ZEXALL: function 2 (console out) and 9 (print string).
void HandleCpmPrint(Z80Harness& z80, ProgramIo& io)
{
	uint8_t function = static_cast<uint8_t>(z80.BC() & 0xFF);
	switch (function)
	{
	case 2:
		io.Write(static_cast<uint8_t>(z80.DE() & 0xFF));
		break;
	case 9:
	{
		uint16_t address = z80.DE();
		uint8_t b;
		while ((b = z80.Memory().Peek(address)) != '$')
		{
			io.Write(b);
			address++;
		}
		break;
	}
	default:
		break;
	}
}

}  // namespace

ProgramResult RunProgramTest(const ProgramTest& test)
{
	ProgramResult result;
	ResultWatcher watcher(test);
	ProgramIo io(watcher, result.output);
	ZxPrinter zx_printer(io);

	Z80Harness z80;
	z80.SetSP(0xFFFE);
	if (test.has_rom_area)
	{
		z80.Memory().SetRomArea(test.rom_start, test.rom_end);
	}

	z80.Memory().Copy(0x0000, test.image->data(), 65536);
	if (test.initialize)
	{
		test.initialize(z80);
	}
	if (test.default_table_setup)
	{
		// The test table starts with the test address, followed by the 0x0000 terminator.
		z80.Memory().Poke(test.test_table_start, static_cast<uint8_t>(test.test_address & 0xFF));
		z80.Memory().Poke(test.test_table_start + 1, static_cast<uint8_t>(test.test_address >> 8));
		z80.Memory().Poke(test.test_table_start + 2, 0);
		z80.Memory().Poke(test.test_table_start + 3, 0);
	}
	if (test.setup)
	{
		test.setup(z80, test.test_address);
	}

	// The print routine at 0x0010 is intercepted, then the RET written there runs.
	const uint16_t print_routine = 0x0010;
	z80.Memory().Poke(print_routine, 0xC9);

	z80.ResetTStates();
	while (true)
	{
		uint16_t pc = z80.PC();
		if (pc == print_routine)
		{
			if (test.print_style == PrintStyle::Cpm)
			{
				HandleCpmPrint(z80, io);
			}
			else
			{
				zx_printer.Handle(static_cast<uint8_t>(z80.AF() >> 8));
			}
		}
		else if (pc == test.stop_address)
		{
			break;
		}

		z80.ExecuteInstruction();
		result.tstates = z80.TStates();
		if (result.tstates > test.max_tstates)
		{
			result.failure = "Exceeded the T-state limit without reaching the stop address.";
			return result;
		}
	}

	switch (watcher.result())
	{
	case ResultWatcher::Result::None:
		result.failure = "Test did not return a result.";
		break;
	case ResultWatcher::Result::Failed:
		result.failure = "Test failed.";
		break;
	case ResultWatcher::Result::Skipped:
		result.skipped = true;
		result.passed = true;
		break;
	case ResultWatcher::Result::Passed:
		result.passed = true;
		break;
	}
	return result;
}

// ---------------------------------------------------------------------------
// TAP loading
// ---------------------------------------------------------------------------
bool LoadTapInto(const std::string& path, std::vector<uint8_t>& memory, std::string& error)
{
	FILE* f = fopen(path.c_str(), "rb");
	if (!f)
	{
		error = "cannot open " + path;
		return false;
	}
	std::vector<uint8_t> data;
	uint8_t buffer[4096];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
	{
		data.insert(data.end(), buffer, buffer + n);
	}
	fclose(f);

	size_t pos = 0;
	uint16_t pending_start = 0;
	uint16_t pending_length = 0;
	bool pending_code = false;
	bool loaded_any = false;
	while (pos + 2 <= data.size())
	{
		size_t block_length = data[pos] | (data[pos + 1] << 8);
		pos += 2;
		if (block_length < 2 || pos + block_length > data.size())
		{
			error = "truncated TAP block in " + path;
			return false;
		}
		const uint8_t* block = &data[pos];
		pos += block_length;

		if (block[0] == 0x00 && block_length >= 19)
		{
			// Header block: flag, type, name[10], length, param1, param2, checksum.
			pending_code = block[1] == 3;
			pending_length = static_cast<uint16_t>(block[12] | (block[13] << 8));
			pending_start = static_cast<uint16_t>(block[14] | (block[15] << 8));
		}
		else if (block[0] == 0xFF && pending_code)
		{
			// Data block: flag, data..., checksum.
			size_t length = block_length - 2;
			if (length > pending_length)
			{
				length = pending_length;
			}
			for (size_t i = 0; i < length; ++i)
			{
				memory[static_cast<uint16_t>(pending_start + i)] = block[1 + i];
			}
			loaded_any = true;
			pending_code = false;
		}
	}
	if (!loaded_any)
	{
		error = "no CODE blocks in " + path;
		return false;
	}
	return true;
}

}  // namespace uspt
