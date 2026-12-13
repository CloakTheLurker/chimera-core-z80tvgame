// Runs self-checking Z80 programs (ZEXALL, Raxoft, Mark Woodmass) against the core.
// Mirrors MrKWatkins.EmulatorTestSuites.Z80.Program.ProgramTestCase.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "z80_harness.h"

namespace uspt {

enum class PrintStyle { Cpm, ZxSpectrum };

struct ProgramTest
{
	std::string name;
	// Full 64K memory image loaded before the test runs. The test table lives in here.
	const std::vector<uint8_t>* image = NULL;
	// Suite-specific register and memory setup, applied after the image is loaded.
	std::function<void(Z80Harness&)> initialize;
	// Per test case setup. Receives the test entry address.
	std::function<void(Z80Harness&, uint16_t test_address)> setup;
	uint16_t test_address = 0;
	uint16_t test_table_start = 0;
	uint16_t stop_address = 0;
	std::string passed_string;
	std::string error_string;
	std::string skipped_string;
	uint64_t max_tstates = 100000000;
	PrintStyle print_style = PrintStyle::Cpm;
	bool has_rom_area = false;
	uint16_t rom_start = 0;
	uint16_t rom_end = 0;
	// When true, setup writes the test table pointer and terminator itself (the default).
	bool default_table_setup = true;
};

struct ProgramResult
{
	bool passed = false;
	bool skipped = false;
	std::string failure;
	std::string output;
	uint64_t tstates = 0;
};

ProgramResult RunProgramTest(const ProgramTest& test);

// Mirrors the ProgramTestSuite table walk: a list of 16-bit test pointers ending in 0.
// Returns the address and value pairs of each test table entry.
struct TableEntry
{
	uint16_t table_address;
	uint16_t test_address;
};

// Reads a TAP file and loads every CODE block at its start address.
bool LoadTapInto(const std::string& path, std::vector<uint8_t>& memory, std::string& error);

}  // namespace uspt
