// Program-based suites: ZEXALL/ZEXDOC, Raxoft (V1.0 and V1.2A), Mark Woodmass.
// Mirrors MrKWatkins.EmulatorTestSuites.Z80.Program.* in the C# library.

#include "suites.h"

#include <cstdio>

#include "../harness/program_runner.h"

namespace uspt {

namespace {

using Image = std::vector<uint8_t>;

bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out)
{
	FILE* f = fopen(path.c_str(), "rb");
	if (!f)
	{
		return false;
	}
	out.clear();
	uint8_t buffer[8192];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
	{
		out.insert(out.end(), buffer, buffer + n);
	}
	fclose(f);
	return true;
}

uint16_t ReadWord(const Image& m, uint32_t addr)
{
	return static_cast<uint16_t>(m[addr & 0xFFFF] | (m[(addr + 1) & 0xFFFF] << 8));
}

std::string ReadName(const Image& m, uint32_t addr, uint8_t terminator)
{
	std::string name;
	uint32_t a = addr;
	while (m[a & 0xFFFF] != terminator)
	{
		name.push_back(static_cast<char>(m[a & 0xFFFF]));
		a++;
	}
	return name;
}

CaseResult Run(const ProgramTest& test)
{
	ProgramResult r = RunProgramTest(test);
	CaseResult c;
	c.passed = r.passed;
	c.skipped = r.skipped;
	c.failure = r.failure;
	c.output = r.output;
	c.tstates = r.tstates;
	return c;
}

// Adds a case that runs a ProgramTest. The image is shared, so the case stays valid.
void AddProgramCase(Suite& suite, const std::string& name, const std::shared_ptr<Image>& image, const ProgramTest& proto)
{
	ProgramTest test = proto;
	test.name = name;
	test.image = image.get();
	suite.cases.push_back(Case{name, [image, test]() { return Run(test); }});
}

// ---------------------------------------------------------------------------
// ZEXALL / ZEXDOC
// ---------------------------------------------------------------------------
void AddZex(const std::string& data_dir, bool all_flags, std::vector<std::unique_ptr<Suite>>& out)
{
	const std::string name = all_flags ? "zexall" : "zexdoc";
	auto suite = std::make_unique<Suite>(name);

	const std::string file = data_dir + "/ZEXALL/" + (all_flags ? "zexall.bin" : "zexdoc.bin");
	Image bin;
	if (!ReadFileBytes(file, bin))
	{
		suite->SetError("cannot read " + file);
		out.push_back(std::move(suite));
		return;
	}

	const uint16_t table_start = 0x013A;
	const uint16_t start = 0x0100;
	auto image = std::make_shared<Image>(65536, 0);
	for (size_t i = 0; i < bin.size() && start + i < 65536; ++i)
	{
		(*image)[start + i] = bin[i];
	}

	ProgramTest proto;
	proto.test_table_start = table_start;
	proto.stop_address = 0x0000;
	proto.passed_string = "OK";
	proto.error_string = "ERROR";
	proto.max_tstates = 20100000000ULL;
	proto.print_style = PrintStyle::Cpm;
	proto.initialize = [start](Z80Harness& z80) {
		z80.SetPC(start);
		// SP is loaded by the first instructions.
		z80.Memory().Poke(0x0006, 0xFF);
		z80.Memory().Poke(0x0007, 0xFF);
		// RST 0x38 does nothing.
		z80.Memory().Poke(0x0038, 0xC9);
	};

	uint16_t table = table_start;
	while (true)
	{
		uint16_t test_address = ReadWord(*image, table);
		if (test_address == 0)
		{
			break;
		}
		ProgramTest t = proto;
		t.test_address = test_address;
		AddProgramCase(*suite, ReadName(*image, test_address + 65, 0x2E), image, t);
		table += 2;
	}
	out.push_back(std::move(suite));
}

// ---------------------------------------------------------------------------
// Raxoft
// ---------------------------------------------------------------------------
// 0xBF is expected on port 0xFE.
class RaxoftIo : public IoHooks
{
public:
	uint8_t OnRead(uint16_t, int) override { return 0xBF; }
};

RaxoftIo& RaxoftIoInstance()
{
	static RaxoftIo io;
	return io;
}

void AddRaxoft(const std::string& data_dir, const std::string& version, const std::string& type, std::vector<std::unique_ptr<Suite>>& out)
{
	auto suite = std::make_unique<Suite>("raxoft-" + version + "-" + type);

	const std::string file = data_dir + "/Raxoft/" + version + "/z80" + type + ".tap";
	auto image = std::make_shared<Image>(65536, 0);
	std::string error;
	if (!LoadTapInto(file, *image, error))
	{
		suite->SetError(error);
		out.push_back(std::move(suite));
		return;
	}

	const uint16_t table_start = type == "ccf" ? 0x887F : 0x887A;
	const uint8_t name_offset = type == "ccf" ? 68 : 65;

	ProgramTest proto;
	proto.test_table_start = table_start;
	proto.stop_address = 0x0000;
	proto.passed_string = "OK";
	proto.error_string = "FAILED";
	proto.skipped_string = "Skipped";
	proto.max_tstates = 1000000000ULL;
	proto.print_style = PrintStyle::ZxSpectrum;
	proto.initialize = [](Z80Harness& z80) {
		z80.SetPC(0x8000);
		// CLS and CHAN_OPEN need interrupts. Return instead.
		z80.Memory().Poke(0x0D6B, 0xC9);
		z80.Memory().Poke(0x1601, 0xC9);
		z80.SetIoHooks(&RaxoftIoInstance());
	};

	uint16_t table = table_start;
	while (true)
	{
		uint16_t test_address = ReadWord(*image, table);
		if (test_address == 0)
		{
			break;
		}
		ProgramTest t = proto;
		t.test_address = test_address;
		AddProgramCase(*suite, ReadName(*image, test_address + name_offset, 0), image, t);
		table += 2;
	}
	out.push_back(std::move(suite));
}

// ---------------------------------------------------------------------------
// Mark Woodmass
// ---------------------------------------------------------------------------
// Mirrors MarkWoodmassTestSuite.MoveToNextTestCaseInTable, including its scan from the name start.
uint16_t WoodmassNextEntry(const Image& m, uint16_t entry)
{
	uint32_t a = static_cast<uint16_t>(entry + 2);
	while (true)
	{
		a++;
		if (m[a & 0xFFFF] == 0xFF)
		{
			break;
		}
	}
	a++;
	return static_cast<uint16_t>(a);
}

void AddWoodmass(const std::string& data_dir, const std::string& type, std::vector<std::unique_ptr<Suite>>& out)
{
	auto suite = std::make_unique<Suite>("woodmass-" + type);
	const std::string base = data_dir + "/MarkWoodmass/";

	Image rom;
	auto image = std::make_shared<Image>(65536, 0);
	std::string error;
	if (!ReadFileBytes(base + "ZXSpectrum48k.rom", rom))
	{
		suite->SetError("cannot read ZXSpectrum48k.rom");
		out.push_back(std::move(suite));
		return;
	}
	for (size_t i = 0; i < rom.size() && i < 0x4000; ++i)
	{
		(*image)[i] = rom[i];
	}
	if (!LoadTapInto(base + "z80tests.tap", *image, error))
	{
		suite->SetError(error);
		out.push_back(std::move(suite));
		return;
	}

	const bool flags = type == "flags";
	const uint16_t table_start = flags ? 0x822B : 0x8407;
	const uint16_t start = flags ? 0x8057 : 0x805F;

	uint16_t entry = table_start;
	while (true)
	{
		uint16_t test_address = ReadWord(*image, entry);
		if (test_address == 0)
		{
			break;
		}
		const uint16_t case_entry = entry;
		const uint16_t end_of_test = WoodmassNextEntry(*image, entry);

		ProgramTest t;
		t.test_address = test_address;
		t.test_table_start = entry;
		t.default_table_setup = false;
		t.stop_address = 0x80E6;
		t.passed_string = "passed";
		t.error_string = "failed";
		t.max_tstates = 1000000000ULL;
		t.print_style = PrintStyle::ZxSpectrum;
		t.has_rom_area = true;
		t.rom_start = 0;
		t.rom_end = 16383;
		t.initialize = [start](Z80Harness& z80) {
			z80.SetI(0x3F);
			z80.SetAF(0x3262);
			z80.SetSP(0x7FE8);
			z80.SetIY(0x5C3A);
			z80.SetPC(start);
			// Fudge stack.
			z80.Memory().Poke(0x7FDB, 0x0B);
			// CLS and CHAN_OPEN need interrupts. The CPD/LDD flag tests call them via 0x80DA, so return there.
			z80.Memory().Poke(0x80DA, 0xC9);
		};
		t.setup = [start, case_entry, end_of_test](Z80Harness& z80, uint16_t) {
			z80.Memory().Poke(static_cast<uint16_t>(start - 2), 0);
			z80.Memory().Poke(static_cast<uint16_t>(start - 1), 0);
			// LD HL,nn is 21 nn nn: point it at this test's entry.
			z80.Memory().Poke(static_cast<uint16_t>(start + 1), static_cast<uint8_t>(case_entry & 0xFF));
			z80.Memory().Poke(static_cast<uint16_t>(start + 2), static_cast<uint8_t>(case_entry >> 8));
			// Terminate after this test.
			z80.Memory().Poke(end_of_test, 0);
			z80.Memory().Poke(static_cast<uint16_t>(end_of_test + 1), 0);
		};

		std::string name;
		for (uint32_t a = static_cast<uint16_t>(entry + 2); (*image)[a & 0xFFFF] != 0xFF; ++a)
		{
			name.push_back(static_cast<char>((*image)[a & 0xFFFF]));
		}
		AddProgramCase(*suite, name, image, t);
		entry = end_of_test;
	}
	out.push_back(std::move(suite));
}

}  // namespace

void AddProgramSuites(const std::string& data_dir, std::vector<std::unique_ptr<Suite>>& out)
{
	AddZex(data_dir, false, out);
	AddZex(data_dir, true, out);
	for (const char* version : {"V1_0", "V1_2A"})
	{
		for (const char* type : {"ccf", "doc", "docflags", "flags", "memptr", "full"})
		{
			AddRaxoft(data_dir, version, type, out);
		}
	}
	AddWoodmass(data_dir, "flags", out);
	AddWoodmass(data_dir, "memptr", out);
}

}  // namespace uspt
