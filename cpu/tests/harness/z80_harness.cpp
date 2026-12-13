#include "z80_harness.h"

#include <cstring>

namespace uspt {

// ---------------------------------------------------------------------------
// TestMemory
// ---------------------------------------------------------------------------
TestMemory::TestMemory()
{
	memset(ram_, 0, sizeof(ram_));
	for (int bank = 0; bank < BANKS_AMOUNT; ++bank)
	{
		bank_read[bank] = ram_ + bank * PAGE_SIZE;
		bank_write[bank] = ram_ + bank * PAGE_SIZE;
	}
	memory = ram_;
}

void TestMemory::Copy(uint16_t addr, const uint8_t* src, size_t size)
{
	// Loads bypass write protection, as a program loader would.
	for (size_t f = 0; f < size; ++f)
	{
		ram_[static_cast<uint16_t>(addr + f)] = src[f];
	}
}

void TestMemory::SetRomArea(uint16_t start, uint16_t end)
{
	ClearRomArea();
	for (int bank = 0; bank < BANKS_AMOUNT; ++bank)
	{
		uint32_t bank_start = bank * PAGE_SIZE;
		uint32_t bank_end = bank_start + PAGE_SIZE - 1;
		if (bank_start >= start && bank_end <= end)
		{
			bank_write[bank] = NULL;
		}
	}
}

void TestMemory::ClearRomArea()
{
	for (int bank = 0; bank < BANKS_AMOUNT; ++bank)
	{
		bank_write[bank] = ram_ + bank * PAGE_SIZE;
	}
}

void TestMemory::Clear()
{
	memset(ram_, 0, sizeof(ram_));
}

// ---------------------------------------------------------------------------
// MachineDeps
// ---------------------------------------------------------------------------
MachineDeps::MachineDeps(IoHooks* hooks)
	: machine_io(new TestIoDevice(hooks))
{
	// Registration order matters only for the IO dispatch table.
	machine_devices.Add(new eRom(&machine_memory));
	machine_devices.Add(new eUla(&machine_memory));
	machine_devices.Add(machine_io);
	machine_devices.Init();
}

MachineDeps::~MachineDeps()
{
	// eDevices owns the device objects it was given.
}

// ---------------------------------------------------------------------------
// SpectrumContention
// ---------------------------------------------------------------------------
int SpectrumContention::Delay(uint64_t abs_t, int ticks) const
{
	// Delay pattern for the eight T-states of a ULA fetch group.
	static const int kPattern[8] = {6, 5, 4, 3, 2, 1, 0, 0};
	const uint64_t kFirst = 14335;   // first contended T-state of the frame
	const uint64_t kFrame = 69888;
	const uint64_t kLines = 192;     // screen lines 64-255
	const uint64_t kLine = 224;
	const uint64_t kWindow = 128;    // contended T-states at the start of each line

	// The ULA can only take the bus once the CPU has asserted its address, so contention
	// applies to the T-states after the first of each memory cycle, not the first one.
	int total = 0;
	uint64_t cur = abs_t;
	for (int k = 0; k < ticks; ++k)
	{
		uint64_t in_frame = cur % kFrame;
		if (k > 0 && in_frame >= kFirst && in_frame < kFirst + kLines * kLine)
		{
			uint64_t offset = (in_frame - kFirst) % kLine;
			if (offset < kWindow)
			{
				int d = kPattern[offset & 7];
				total += d;
				cur += d;
			}
		}
		total += 1;
		cur += 1;
	}
	return total;
}

int SpectrumContention::Z80_MemContention(uint16_t addr, int t, int ticks)
{
	if (addr < 0x4000 || addr > 0x7FFF)
	{
		return 0;
	}
	return Delay(*clock_ + static_cast<uint64_t>(t), ticks) - ticks;
}

int SpectrumContention::Z80_IoContention(uint16_t port, int t)
{
	// Ports whose high byte is in 0x40-0x7F are contended for the first T-state of their IO cycle.
	if ((port & 0xC000) != 0x4000)
	{
		return 0;
	}
	return Delay(*clock_ + static_cast<uint64_t>(t), 1) - 1;
}

// ---------------------------------------------------------------------------
// Z80Harness
// ---------------------------------------------------------------------------
void Z80Harness::EnableBusRecording(bool on)
{
	HandlerBus(on ? &bus_log_ : NULL);
}

Z80Harness::Z80Harness(IoHooks* hooks, bool spectrum_contention)
	: MachineDeps(hooks)
	, eZ80(&machine_memory, &machine_devices, 0)
	, contention_(&total_tstates_)
	, spectrum_contention_(spectrum_contention)
{
	if (spectrum_contention_)
	{
		HandlerContention(&contention_);
	}
	ResetCpu();
}

void Z80Harness::ResetCpu()
{
	pc = sp = ir = memptr = ix = iy = 0;
	bc = de = hl = af = 0;
	alt.bc = alt.de = alt.hl = alt.af = 0;
	int_flags = 0;
	im = 0;
	t = 0;
	total_tstates_ = 0;
}

void Z80Harness::ExecuteInstruction()
{
	if (halted)
	{
		// A halted CPU repeats a 4 T-state NOP cycle at PC (no fetch of the next opcode) until an interrupt.
		if (spectrum_contention_)
		{
			t += contention_.Z80_MemContention(pc, t, 3);
		}
		t += 4;
		r_low = ((r_low + 1) & 0x7F) | (r_low & 0x80);
	}
	else
	{
		Step();
	}
	total_tstates_ += static_cast<uint64_t>(t);
	t = 0;
}

bool Z80Harness::AcceptInterrupt()
{
	if (!iff1)
	{
		return false;
	}
	Int();
	total_tstates_ += static_cast<uint64_t>(t);
	t = 0;
	return true;
}

}  // namespace uspt
