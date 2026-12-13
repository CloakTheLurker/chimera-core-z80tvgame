#include "state.h"

#include <cstdio>

namespace uspt {

uint8_t ScriptedIo::OnRead(uint16_t port, int tact)
{
	(void)port;
	(void)tact;
	if (next_ < reads_.size())
	{
		return reads_[next_++].second;
	}
	return 0xFF;
}

void ScriptedIo::OnWrite(uint16_t port, uint8_t v, int tact)
{
	(void)tact;
	writes_.emplace_back(port, v);
}

void ApplyInput(const CpuState& input, Z80Harness& z80)
{
	z80.SetAF(input.af);
	z80.SetBC(input.bc);
	z80.SetDE(input.de);
	z80.SetHL(input.hl);
	z80.SetIX(input.ix);
	z80.SetIY(input.iy);
	z80.SetSP(input.sp);
	z80.SetPC(input.pc);
	z80.SetWZ(input.wz);
	z80.SetI(input.i);
	z80.SetR(input.r);
	z80.SetQ(input.q);
	z80.SetShadowAF(input.shadow_af);
	z80.SetShadowBC(input.shadow_bc);
	z80.SetShadowDE(input.shadow_de);
	z80.SetShadowHL(input.shadow_hl);
	z80.SetIM(input.im);
	z80.SetIFF1(input.iff1);
	z80.SetIFF2(input.iff2);
	z80.SetHalted(input.halted);
	for (const auto& m : input.memory)
	{
		z80.Memory().Poke(m.first, m.second);
	}
}

namespace {

std::string Mismatch16(const char* name, uint16_t expected, uint16_t actual)
{
	char buffer[160];
	snprintf(buffer, sizeof(buffer), "%s should be 0x%04X but was 0x%04X", name, expected, actual);
	return buffer;
}

std::string Mismatch8(const char* name, uint8_t expected, uint8_t actual)
{
	char buffer[160];
	snprintf(buffer, sizeof(buffer), "%s should be 0x%02X but was 0x%02X", name, expected, actual);
	return buffer;
}

}  // namespace

std::string CompareBus(const std::vector<BusExpect>& expected, const std::vector<BusEvent>& actual)
{
	char buffer[200];
	if (expected.size() != actual.size())
	{
		snprintf(buffer, sizeof(buffer), "expected %zu memory/IO accesses but the core made %zu", expected.size(), actual.size());
		return buffer;
	}
	for (size_t f = 0; f < expected.size(); ++f)
	{
		const BusExpect& e = expected[f];
		const BusEvent& a = actual[f];
		if (e.t != a.t || e.kind != a.kind || e.addr != a.addr || (e.data >= 0 && e.data != a.data))
		{
			snprintf(buffer, sizeof(buffer), "access %zu: expected kind %u at T%d addr %04X data %d, core: kind %u at T%d addr %04X data %02X",
				f, e.kind, e.t, e.addr, e.data, a.kind, a.t, a.addr, a.data);
			return buffer;
		}
	}
	return "";
}

std::string CompareState(const CpuState& expected, Z80Harness& z80, uint32_t checks,
	const std::vector<PortEvent>& io_writes_seen)
{
	if ((checks & kCheckTStates) && expected.tstates != z80.TStates())
	{
		char buffer[160];
		snprintf(buffer, sizeof(buffer), "T-States should be %llu but was %llu",
			static_cast<unsigned long long>(expected.tstates), static_cast<unsigned long long>(z80.TStates()));
		return buffer;
	}
	if ((checks & kCheckA) && (expected.af >> 8) != (z80.AF() >> 8))
	{
		return Mismatch8("Register A", static_cast<uint8_t>(expected.af >> 8), static_cast<uint8_t>(z80.AF() >> 8));
	}
	if ((checks & kCheckF) && (expected.af & 0xFF) != (z80.AF() & 0xFF))
	{
		return Mismatch8("Register F", static_cast<uint8_t>(expected.af & 0xFF), static_cast<uint8_t>(z80.AF() & 0xFF));
	}
	if ((checks & kCheckBC) && expected.bc != z80.BC()) return Mismatch16("Register BC", expected.bc, z80.BC());
	if ((checks & kCheckDE) && expected.de != z80.DE()) return Mismatch16("Register DE", expected.de, z80.DE());
	if ((checks & kCheckHL) && expected.hl != z80.HL()) return Mismatch16("Register HL", expected.hl, z80.HL());
	if ((checks & kCheckIX) && expected.ix != z80.IX()) return Mismatch16("Register IX", expected.ix, z80.IX());
	if ((checks & kCheckIY) && expected.iy != z80.IY()) return Mismatch16("Register IY", expected.iy, z80.IY());
	if ((checks & kCheckPC) && expected.pc != z80.PC()) return Mismatch16("Register PC", expected.pc, z80.PC());
	if ((checks & kCheckSP) && expected.sp != z80.SP()) return Mismatch16("Register SP", expected.sp, z80.SP());
	if ((checks & kCheckWZ) && expected.wz != z80.WZ()) return Mismatch16("Register WZ", expected.wz, z80.WZ());
	if ((checks & kCheckI) && expected.i != z80.I()) return Mismatch8("Register I", expected.i, z80.I());
	if ((checks & kCheckR) && expected.r != z80.R()) return Mismatch8("Register R", expected.r, z80.R());
	if ((checks & kCheckQ) && expected.q != z80.Q()) return Mismatch8("Register Q", expected.q, z80.Q());
	if ((checks & kCheckShadowAF) && expected.shadow_af != z80.AFShadow()) return Mismatch16("Register AF'", expected.shadow_af, z80.AFShadow());
	if ((checks & kCheckShadowBC) && expected.shadow_bc != z80.BCShadow()) return Mismatch16("Register BC'", expected.shadow_bc, z80.BCShadow());
	if ((checks & kCheckShadowDE) && expected.shadow_de != z80.DEShadow()) return Mismatch16("Register DE'", expected.shadow_de, z80.DEShadow());
	if ((checks & kCheckShadowHL) && expected.shadow_hl != z80.HLShadow()) return Mismatch16("Register HL'", expected.shadow_hl, z80.HLShadow());
	if ((checks & kCheckIM) && expected.im != z80.IM()) return Mismatch8("IM", expected.im, z80.IM());
	if ((checks & kCheckIFF1) && expected.iff1 != z80.IFF1())
	{
		return std::string("IFF1 should be ") + (expected.iff1 ? "1" : "0") + " but was " + (z80.IFF1() ? "1" : "0");
	}
	if ((checks & kCheckIFF2) && expected.iff2 != z80.IFF2())
	{
		return std::string("IFF2 should be ") + (expected.iff2 ? "1" : "0") + " but was " + (z80.IFF2() ? "1" : "0");
	}
	if ((checks & kCheckHalted) && expected.halted != z80.Halted())
	{
		return std::string("Halted should be ") + (expected.halted ? "true" : "false") + " but was " + (z80.Halted() ? "true" : "false");
	}
	if (checks & kCheckMemory)
	{
		for (const auto& m : expected.memory)
		{
			uint8_t actual = z80.Memory().Peek(m.first);
			if (actual != m.second)
			{
				char buffer[160];
				snprintf(buffer, sizeof(buffer), "memory at 0x%04X should be 0x%02X but was 0x%02X", m.first, m.second, actual);
				return buffer;
			}
		}
	}
	if (checks & kCheckIOWrites)
	{
		if (io_writes_seen.size() != expected.io_writes.size())
		{
			char buffer[160];
			snprintf(buffer, sizeof(buffer), "Expected %zu IO writes but was %zu", expected.io_writes.size(), io_writes_seen.size());
			return buffer;
		}
		for (size_t f = 0; f < expected.io_writes.size(); ++f)
		{
			if (io_writes_seen[f] != expected.io_writes[f])
			{
				char buffer[200];
				snprintf(buffer, sizeof(buffer), "IO write %zu should be port 0x%04X value 0x%02X but was port 0x%04X value 0x%02X", f,
					expected.io_writes[f].first, expected.io_writes[f].second, io_writes_seen[f].first, io_writes_seen[f].second);
				return buffer;
			}
		}
	}
	return "";
}

}  // namespace uspt
