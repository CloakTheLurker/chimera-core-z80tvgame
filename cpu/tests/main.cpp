// usp_z80_tests: runs Z80 test suites against the Unreal Speccy Portable Z80 core.
//
//   usp_z80_tests [--data DIR] [--suite SUBSTR] [--case SUBSTR] [--list] [--verbose] [--report DIR]
//
// --report DIR writes DIR/<suite>.txt for each suite, listing every passing case.
//
// DIR defaults to $USP_TEST_DATA, then to the bundled EmulatorTestSuites data.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "suites/suites.h"

namespace {

const char* kDefaultData =
	"C:/Users/admin/Documents/AIOpenChamber/QuickerSpeccyP/EmulatorTestSuites-0.9.4/src/MrKWatkins.EmulatorTestSuites.Z80/Program";

struct Options
{
	std::string data_dir;
	std::string suite_filter;
	std::string case_filter;
	bool list = false;
	bool verbose = false;
	std::string report_dir;
};

bool Contains(const std::string& haystack, const std::string& needle)
{
	return needle.empty() || haystack.find(needle) != std::string::npos;
}

void Usage()
{
	fprintf(stderr, "usage: usp_z80_tests [--data DIR] [--suite SUBSTR] [--case SUBSTR] [--list] [--verbose]\n");
}

bool ParseArgs(int argc, char** argv, Options& o)
{
	const char* env = getenv("USP_TEST_DATA");
	o.data_dir = env ? env : kDefaultData;
	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];
		if (arg == "--data" && i + 1 < argc)
		{
			o.data_dir = argv[++i];
		}
		else if (arg == "--suite" && i + 1 < argc)
		{
			o.suite_filter = argv[++i];
		}
		else if (arg == "--case" && i + 1 < argc)
		{
			o.case_filter = argv[++i];
		}
		else if (arg == "--list")
		{
			o.list = true;
		}
		else if (arg == "--verbose" || arg == "-v")
		{
			o.verbose = true;
		}
		else if (arg == "--report" && i + 1 < argc)
		{
			o.report_dir = argv[++i];
		}
		else
		{
			Usage();
			return false;
		}
	}
	return true;
}

// Writes DIR/<suite>.txt: every passing case, then the skipped cases (which are not counted as passes).
struct FailedCase
{
	std::string name;
	std::string message;
};

void WriteReport(const std::string& dir, const std::string& suite, const std::vector<std::string>& passed,
	const std::vector<std::string>& skipped, const std::vector<FailedCase>& failed, size_t total)
{
	std::ofstream out(dir + "/" + suite + ".txt", std::ios::binary);
	out << "Suite: " << suite << "\n";
	out << "Total cases: " << total << ", passed: " << passed.size() << ", failed: " << failed.size()
		<< ", skipped: " << skipped.size() << "\n";
	out << "\nPassing tests (" << passed.size() << "):\n";
	for (const auto& name : passed)
	{
		out << "PASS " << name << "\n";
	}
	out << "\nFailed tests (" << failed.size() << "):\n";
	for (const auto& f : failed)
	{
		out << "FAIL " << f.name << ": " << f.message << "\n";
	}
	if (!skipped.empty())
	{
		out << "\nSkipped tests (" << skipped.size() << ", not counted as passes):\n";
		for (const auto& name : skipped)
		{
			out << "SKIP " << name << "\n";
		}
	}
}

}  // namespace

int main(int argc, char** argv)
{
	Options options;
	if (!ParseArgs(argc, argv, options))
	{
		return 2;
	}

	std::vector<std::unique_ptr<uspt::Suite>> suites;
	uspt::AddProgramSuites(options.data_dir, suites);
	uspt::AddInstructionSuites(options.data_dir, suites);
	uspt::AddInterruptSuites(options.data_dir, suites);
	uspt::AddSingleStepSuites(options.data_dir, suites);
	uspt::AddZxTimingSuites(options.data_dir, suites);

	int total_passed = 0;
	int total_failed = 0;
	int total_skipped = 0;

	for (auto& suite : suites)
	{
		if (!Contains(suite->name(), options.suite_filter))
		{
			continue;
		}
		if (!suite->error().empty())
		{
			printf("[%s] ERROR: %s\n", suite->name().c_str(), suite->error().c_str());
			total_failed++;
			continue;
		}

		int passed = 0;
		int failed = 0;
		int skipped = 0;
		int shown = 0;
		std::vector<FailedCase> failed_cases;
		std::vector<std::string> passed_names;
		std::vector<std::string> skipped_names;
		for (auto& c : suite->cases)
		{
			if (!Contains(c.name, options.case_filter))
			{
				continue;
			}
			if (options.list)
			{
				printf("%s %s\n", suite->name().c_str(), c.name.c_str());
				continue;
			}
			uspt::CaseResult r = c.run();
			if (r.skipped)
			{
				skipped++;
				skipped_names.push_back(c.name);
			}
			else if (r.passed)
			{
				passed++;
				passed_names.push_back(c.name);
			}
			else
			{
				failed++;
				failed_cases.push_back(FailedCase{c.name, r.failure});
				if (options.verbose || shown < 20)
				{
					printf("  FAIL %s: %s\n", c.name.c_str(), r.failure.c_str());
					shown++;
				}
			}
		}
		if (!options.list)
		{
			printf("[%s] passed %d, failed %d, skipped %d\n", suite->name().c_str(), passed, failed, skipped);
		}
		if (!options.report_dir.empty())
		{
			WriteReport(options.report_dir, suite->name(), passed_names, skipped_names, failed_cases, suite->cases.size());
		}
		total_passed += passed;
		total_failed += failed;
		total_skipped += skipped;
	}

	if (!options.list)
	{
		printf("TOTAL passed %d, failed %d, skipped %d\n", total_passed, total_failed, total_skipped);
	}
	return total_failed == 0 ? 0 : 1;
}
