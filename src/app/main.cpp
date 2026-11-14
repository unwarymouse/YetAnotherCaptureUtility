// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <cstring>
#include <string>
#include "app/selftest.h"

// libobs resolves ../../core and ../../data/libobs from the working directory.
static void SetWorkingDirectoryToExe()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());
}

int main(int argc, char **argv)
{
	// Resolve the report path before the working directory changes.
	std::string report;
	if (argc >= 3 && std::strcmp(argv[1], "--selftest") == 0) {
		char full[MAX_PATH];
		GetFullPathNameA(argv[2], MAX_PATH, full, nullptr);
		report = full;
	}
	SetWorkingDirectoryToExe();
	if (!report.empty())
		return yavcu::RunSelfTest(report);
	return 2;
}
