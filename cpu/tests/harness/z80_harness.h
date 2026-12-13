// Headless Z80 test harness wrapping the real USP z80 core.
#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

#include "../../std.h"
#include "../../devices/device.h"
#include "../../devices/memory.h"
#include "../../devices/ula.h"
#include "../../z80/z80.h"

namespace uspt {

// Flat 64K machine. Banks can be marked read-only (ROM) by clearing their write pointer.
class TestMemory : public eMemory
{
public:
	TestMemory();
	uint8_t Peek(uint16_t addr) const { return ram_[addr]; }
	void Poke(uint16_t addr, uint8_t v) { ram_[addr] = v; }
	void Copy(uint16_t addr, const uint8_t* src, size_t size);
	// Makes whole 16K banks read-only. start/end are inclusive, must be bank aligned.
	void SetRomArea(uint16_t start, uint16_t end);
	void ClearRomArea();
	void Clear();

private:
	uint8_t ram_[0x10000];
};

// Callbacks for port IO. Default reads return 0xFF and writes are ignored.
class IoHooks
{
public:
	virtual ~IoHooks() {}
	virtual uint8_t OnRead(uint16_t port, int tact) { (void)port; (void)tact; return 0xFF; }
	virtual void OnWrite(uint16_t port, uint8_t v, int tact) { (void)port; (void)v; (void)tact; }
};

// Routes all port reads and writes to an IoHooks instance.
class TestIoDevice : public eDevice
{
public:
	explicit TestIoDevice(IoHooks* hooks) : hooks_(hooks ? hooks : &default_hooks_) {}
	static eDeviceId Id() { return D_KEYBOARD; }
	virtual dword IoNeed() const { return ION_READ | ION_WRITE; }
	virtual bool IoRead(word) const { return true; }
	virtual bool IoWrite(word) const { return true; }
	virtual void IoRead(word port, byte* v, int tact) { *v = hooks_->OnRead(port, tact); }
	virtual void IoWrite(word port, byte v, int tact) { hooks_->OnWrite(port, v, tact); }
	void SetHooks(IoHooks* hooks) { hooks_ = hooks ? hooks : &default_hooks_; }

private:
	IoHooks default_hooks_;
	IoHooks* hooks_;
};

// Owns the machine state the core points at. Constructed before eZ80 so that the
// devices are registered when the core looks them up.
class MachineDeps
{
public:
	explicit MachineDeps(IoHooks* hooks);
	~MachineDeps();

	TestMemory machine_memory;
	eDevices machine_devices;
	TestIoDevice* machine_io;
};

// ULA contention for a 48K Spectrum. The ULA holds the bus for contended addresses (0x4000-0x7FFF)
// while it reads the screen, from T-state 14335 of each 69888 T-state frame, for 128 T-states of
// every 224 T-state line over 192 lines. Delays per T-state repeat 6,5,4,3,2,1,0,0.
// Frame time is taken from the harness clock, which the caller resets at the start of each frame.
class SpectrumContention : public xZ80::eZ80::eHandlerContention
{
public:
	explicit SpectrumContention(const uint64_t* clock) : clock_(clock) {}
	int Z80_MemContention(uint16_t addr, int t, int ticks) override;
	int Z80_IoContention(uint16_t port, int t) override;

private:
	int Delay(uint64_t abs_t, int ticks) const;
	const uint64_t* clock_;
};

// One memory or IO access observed during an instruction. t is the T-state within the instruction.
struct BusEvent
{
	int t;
	uint8_t kind;  // xZ80::eZ80::BUS_* value
	uint16_t addr;
	uint8_t data;
	bool operator==(const BusEvent& o) const { return t == o.t && kind == o.kind && addr == o.addr && data == o.data; }
	bool operator!=(const BusEvent& o) const { return !(*this == o); }
};

class Z80Harness : private MachineDeps, public xZ80::eZ80
{
public:
	// With spectrum_contention set, memory and IO accesses are delayed as on a 48K Spectrum.
	explicit Z80Harness(IoHooks* hooks = NULL, bool spectrum_contention = false);

	// Starts recording memory and IO accesses. Events are cleared before each instruction by ClearBusEvents().
	void EnableBusRecording(bool on);
	void ClearBusEvents() { bus_log_.events.clear(); }
	const std::vector<BusEvent>& BusEvents() const { return bus_log_.events; }

	// Executes exactly one instruction (including any prefixes).
	void ExecuteInstruction();

	// Services a maskable interrupt if IFF1 is set. Returns true if one was taken.
	bool AcceptInterrupt();

	// Total T-states executed since construction or the last ResetTStates().
	uint64_t TStates() const { return total_tstates_ + static_cast<uint64_t>(t); }
	void ResetTStates() { total_tstates_ = 0; t = 0; }

	TestMemory& Memory() { return machine_memory; }
	const TestMemory& Memory() const { return machine_memory; }
	void SetIoHooks(IoHooks* hooks) { machine_io->SetHooks(hooks); }

	// Register access. Pairs are 16-bit, halves follow the usual Z80 naming.
	uint16_t AF() const { return static_cast<uint16_t>(af); }
	uint16_t BC() const { return static_cast<uint16_t>(bc); }
	uint16_t DE() const { return static_cast<uint16_t>(de); }
	uint16_t HL() const { return static_cast<uint16_t>(hl); }
	uint16_t IX() const { return static_cast<uint16_t>(ix); }
	uint16_t IY() const { return static_cast<uint16_t>(iy); }
	uint16_t SP() const { return static_cast<uint16_t>(sp); }
	uint16_t PC() const { return static_cast<uint16_t>(pc); }
	uint16_t WZ() const { return static_cast<uint16_t>(memptr); }
	uint8_t I() const { return static_cast<uint8_t>(i); }
	uint8_t R() const { return static_cast<uint8_t>((r_low & 0x7F) | (r_low & 0x80)); }
	uint16_t AFShadow() const { return static_cast<uint16_t>(alt.af); }
	uint16_t BCShadow() const { return static_cast<uint16_t>(alt.bc); }
	uint16_t DEShadow() const { return static_cast<uint16_t>(alt.de); }
	uint16_t HLShadow() const { return static_cast<uint16_t>(alt.hl); }
	uint8_t IM() const { return static_cast<uint8_t>(im); }
	bool IFF1() const { return iff1 != 0; }
	bool IFF2() const { return iff2 != 0; }
	bool Halted() const { return halted != 0; }

	void SetAF(uint16_t v) { af = v; }
	void SetBC(uint16_t v) { bc = v; }
	void SetDE(uint16_t v) { de = v; }
	void SetHL(uint16_t v) { hl = v; }
	void SetIX(uint16_t v) { ix = v; }
	void SetIY(uint16_t v) { iy = v; }
	void SetSP(uint16_t v) { sp = v; }
	void SetPC(uint16_t v) { pc = v; }
	void SetWZ(uint16_t v) { memptr = v; }
	void SetI(uint8_t v) { i = v; }
	void SetQ(uint8_t v) { q_prev = v; }
	void SetR(uint8_t v) { r_low = v; }
	void SetShadowAF(uint16_t v) { alt.af = v; }
	void SetShadowBC(uint16_t v) { alt.bc = v; }
	void SetShadowDE(uint16_t v) { alt.de = v; }
	void SetShadowHL(uint16_t v) { alt.hl = v; }
	void SetIM(uint8_t v) { im = v; }
	void SetIFF1(bool v) { iff1 = v ? 1 : 0; }
	void SetIFF2(bool v) { iff2 = v ? 1 : 0; }
	void SetHalted(bool v) { halted = v ? 1 : 0; }

	// Resets the core state to power-on values without touching memory.
	void ResetCpu();

private:
	uint64_t total_tstates_;
	SpectrumContention contention_;
	bool spectrum_contention_;

	// Bus recording. Only attached when enabled, so normal runs pay nothing for it.
	class BusLog : public xZ80::eZ80::eHandlerBus
	{
	public:
		void Z80_Bus(int t, uint8_t kind, uint16_t addr, uint8_t data) override { events.push_back(BusEvent{t, kind, addr, data}); }
		std::vector<BusEvent> events;
	};
	BusLog bus_log_;
};

}  // namespace uspt
