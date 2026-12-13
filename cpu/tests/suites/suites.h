// Common suite interface for the headless Z80 test runner.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace uspt {

struct CaseResult
{
	bool passed = false;
	bool skipped = false;
	std::string failure;
	std::string output;
	uint64_t tstates = 0;
};

struct Case
{
	std::string name;
	std::function<CaseResult()> run;
};

class Suite
{
public:
	explicit Suite(std::string name) : name_(std::move(name)) {}
	virtual ~Suite() {}

	const std::string& name() const { return name_; }
	// Non-empty when the suite could not be loaded. Its case list is then empty.
	const std::string& error() const { return error_; }
	void SetError(const std::string& error) { error_ = error; }
	std::vector<Case> cases;

protected:
	std::string name_;
	std::string error_;
};

// Reads a whole file. Returns false if it cannot be opened.
bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out);

// Program suites: ZEXALL, ZEXDOC, Raxoft (1.0 and 1.2A) and Mark Woodmass.
void AddProgramSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out);

// Instruction suites: DAA and Fuse. Defined in instruction_suites.cpp.
void AddInstructionSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out);

// Interrupt suite. Defined in interrupt_suite.cpp.
void AddInterruptSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out);

// SingleStep suite. Defined in singlestep_suite.cpp.
void AddSingleStepSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out);

// ZX Spectrum 48K timing suite. Defined in zx_timing_suite.cpp.
void AddZxTimingSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out);

}  // namespace uspt
