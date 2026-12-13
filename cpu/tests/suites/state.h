// Expected CPU state and assertions shared by the instruction-level suites.
// Mirrors MrKWatkins.EmulatorTestSuites.Z80.Instruction.Z80State / Z80ExpectedState / TestAssertions.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../harness/z80_harness.h"

namespace uspt {

// Which aspects of the state to check. Mirrors TestAssertions in the C# library.
enum Check : uint32_t
{
	kCheckA = 1u << 0,
	kCheckF = 1u << 1,
	kCheckBC = 1u << 2,
	kCheckDE = 1u << 3,
	kCheckHL = 1u << 4,
	kCheckIX = 1u << 5,
	kCheckIY = 1u << 6,
	kCheckPC = 1u << 7,
	kCheckSP = 1u << 8,
	kCheckWZ = 1u << 9,
	kCheckI = 1u << 10,
	kCheckR = 1u << 11,
	kCheckQ = 1u << 12,
	kCheckShadowAF = 1u << 13,
	kCheckShadowBC = 1u << 14,
	kCheckShadowDE = 1u << 15,
	kCheckShadowHL = 1u << 16,
	kCheckIM = 1u << 17,
	kCheckIFF1 = 1u << 18,
	kCheckIFF2 = 1u << 19,
	kCheckHalted = 1u << 20,
	kCheckMemory = 1u << 21,
	kCheckIOWrites = 1u << 22,
	kCheckTStates = 1u << 23,
	kCheckCycles = 1u << 24,
};

// Everything except bus cycles. Cycle-level checks need a bus model the core does not have.
const uint32_t kCheckAllExceptCycles = (1u << 24) - 1;

using PortEvent = std::pair<uint16_t, uint8_t>;

// Expected memory or IO access at T-state t. data is -1 when the test data does not state it.
struct BusExpect
{
	int t;
	uint8_t kind;  // xZ80::eZ80::BUS_* value
	uint16_t addr;
	int data;
};

// Compares the accesses the core made with the expected accesses. Returns "" when they match.
// Data is compared only where the expectation has it.
std::string CompareBus(const std::vector<BusExpect>& expected, const std::vector<BusEvent>& actual);

struct CpuState
{
	uint16_t af = 0, bc = 0, de = 0, hl = 0, ix = 0, iy = 0, sp = 0, pc = 0, wz = 0;
	uint16_t shadow_af = 0, shadow_bc = 0, shadow_de = 0, shadow_hl = 0;
	uint8_t i = 0, r = 0, q = 0;
	uint8_t im = 0;
	bool iff1 = false, iff2 = false, halted = false;
	// Memory contents: inputs are written before the run, expected values are checked after it.
	std::vector<std::pair<uint16_t, uint8_t>> memory;
	// Port reads are supplied to the instruction in order. Expected port writes are checked after the run.
	std::vector<PortEvent> io_reads;
	std::vector<PortEvent> io_writes;
	// Expected memory and IO accesses by T-state, from the cycle list.
	std::vector<BusExpect> bus;
	uint64_t tstates = 0;
};

// IO hook that returns scripted read values in order (0xFF once exhausted) and records writes.
class ScriptedIo : public IoHooks
{
public:
	explicit ScriptedIo(const std::vector<PortEvent>& reads) : reads_(reads) {}
	uint8_t OnRead(uint16_t port, int tact) override;
	void OnWrite(uint16_t port, uint8_t v, int tact) override;
	const std::vector<PortEvent>& writes() const { return writes_; }

private:
	std::vector<PortEvent> reads_;
	size_t next_ = 0;
	std::vector<PortEvent> writes_;
};

// Writes the input registers and memory to the harness. Port reads are handled by the IO hook.
void ApplyInput(const CpuState& input, Z80Harness& z80);

// Compares the harness state against the expected state for the enabled checks.
// Returns an empty string when everything enabled matches.
std::string CompareState(const CpuState& expected, Z80Harness& z80, uint32_t checks,
	const std::vector<PortEvent>& io_writes_seen);

}  // namespace uspt
