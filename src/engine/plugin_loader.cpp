// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/plugin_loader.h"
#include <windows.h>
#include <obs.h>
#include <util/platform.h>
#include <algorithm>

namespace yavcu {

namespace {

std::string Utf8(const std::wstring &wide)
{
	if (wide.empty())
		return std::string();
	const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
	std::string out((size_t)size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), out.data(), size, nullptr, nullptr);
	return out;
}

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring out((size_t)size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), size);
	return out;
}

bool IsFile(const std::wstring &path)
{
	const DWORD attributes = GetFileAttributesW(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// The names of the folders (folders true) or files (false) a FindFirstFile pattern matches, sorted without case.
std::vector<std::wstring> List(const std::wstring &pattern, bool folders)
{
	std::vector<std::wstring> out;
	WIN32_FIND_DATAW entry;
	HANDLE find = FindFirstFileW(pattern.c_str(), &entry);
	if (find == INVALID_HANDLE_VALUE)
		return out;
	do {
		const std::wstring name(entry.cFileName);
		const bool is_folder = (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		if (name != L"." && name != L".." && is_folder == folders)
			out.push_back(name);
	} while (FindNextFileW(find, &entry));
	FindClose(find);
	std::sort(out.begin(), out.end(),
		  [](const std::wstring &a, const std::wstring &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
	return out;
}

std::wstring FullPath(const std::wstring &path)
{
	wchar_t full[MAX_PATH];
	const DWORD size = GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr);
	return size > 0 && size < MAX_PATH ? std::wstring(full, size) : path;
}

std::wstring ProgramFolder()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring folder(exe);
	folder.resize(folder.find_last_of(L'\\'));
	return folder;
}

bool IsObsPlugin(const std::wstring &dll)
{
	return os_is_obs_plugin(Utf8(dll).c_str());
}

// Plugins in the layout of %ProgramData%\obs-studio\plugins: <root>\<name>\bin\64bit\<name>.dll, data in <root>\<name>\data.
void AddNewLayout(const std::wstring &root, PluginOrigin origin, std::vector<PluginCandidate> *out)
{
	for (const std::wstring &name : List(root + L"\\*", true)) {
		const std::wstring dll = root + L"\\" + name + L"\\bin\\64bit\\" + name + L".dll";
		if (!IsFile(dll) || !IsObsPlugin(dll))
			continue;
		out->push_back({Utf8(name), Utf8(dll), Utf8(root + L"\\" + name + L"\\data"), origin});
	}
}

// The folder of an installed OBS (the default value of HKLM\SOFTWARE\OBS Studio); empty without one.
std::wstring ObsInstallFolder()
{
	wchar_t folder[MAX_PATH];
	DWORD size = sizeof(folder);
	if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\OBS Studio", nullptr, RRF_RT_REG_SZ, nullptr, folder, &size) !=
	    ERROR_SUCCESS)
		return std::wstring();
	return folder;
}

PluginFailure FailureOf(int code)
{
	switch (code) {
	case MODULE_FAILED_TO_OPEN:
		return PluginFailure::OpenFailed;
	case MODULE_MISSING_EXPORTS:
		return PluginFailure::NotAPlugin;
	case MODULE_INCOMPATIBLE_VER:
		return PluginFailure::NewerObs;
	default:
		return PluginFailure::Error;
	}
}

// Written with WriteFile and flushed, so the text is on disk before the plugin's code runs: a crash in it ends the process
// at once.
bool WriteMarker(const std::string &path, const std::string &text)
{
	HANDLE file = CreateFileW(Wide(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	const bool ok = WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr) && written == text.size() &&
			FlushFileBuffers(file);
	CloseHandle(file);
	return ok;
}

} // namespace

std::vector<PluginCandidate> FindObsCorePlugins()
{
	const std::wstring core = FullPath(ProgramFolder() + L"\\..\\..\\core");
	std::vector<PluginCandidate> out;
	for (const std::wstring &name : List(core + L"\\*", true))
		out.push_back({Utf8(name), Utf8(core + L"\\" + name + L"\\" + name + L".dll"),
			       Utf8(core + L"\\" + name + L"\\data"), PluginOrigin::Obs});
	return out;
}

std::vector<PluginRow> ObsPluginRows(const std::vector<PluginCandidate> &core)
{
	const std::vector<std::string> &used = UsedObsPlugins();
	std::vector<PluginRow> rows;
	for (const PluginCandidate &candidate : core) {
		PluginRow row;
		row.plugin = candidate;
		if (obs_get_module(candidate.name.c_str()))
			row.state = PluginState::Loaded;
		else if (std::find(used.begin(), used.end(), candidate.name) != used.end())
			row.state = PluginState::FailedToLoad;
		else
			row.state = PluginState::ObsNotUsed;
		rows.push_back(std::move(row));
	}
	return rows;
}

std::vector<PluginCandidate> FindThirdPartyPlugins(const PluginLoadOptions &options)
{
	std::vector<PluginCandidate> out;
	if (!options.check_folder.empty()) {
		AddNewLayout(Wide(options.check_folder), PluginOrigin::CheckFolder, &out);
		return out;
	}
	if (!options.system_folders)
		return out;
	wchar_t program_data[MAX_PATH];
	const DWORD size = GetEnvironmentVariableW(L"ProgramData", program_data, MAX_PATH);
	if (size > 0 && size < MAX_PATH)
		AddNewLayout(std::wstring(program_data, size) + L"\\obs-studio\\plugins", PluginOrigin::ProgramData, &out);
	const std::wstring install = ObsInstallFolder();
	if (!install.empty()) {
		const std::wstring bin = install + L"\\obs-plugins\\64bit";
		for (const std::wstring &file : List(bin + L"\\*.dll", false)) {
			const std::wstring dll = bin + L"\\" + file;
			if (!IsObsPlugin(dll))
				continue;
			const std::wstring name = file.substr(0, file.size() - 4);
			out.push_back({Utf8(name), Utf8(dll), Utf8(install + L"\\data\\obs-plugins\\" + name),
				       PluginOrigin::ObsInstall});
		}
	}
	return out;
}

void LoadThirdPartyPlugins(std::vector<PluginRow> *rows, const std::string &marker_path)
{
	for (PluginRow &row : *rows) {
		if (row.state != PluginState::Load)
			continue;
		const bool guarded = !marker_path.empty() && WriteMarker(marker_path, PluginMarkerText(row.plugin));
		if (!marker_path.empty() && !guarded)
			blog(LOG_WARNING, "plugins: the crash guard's file %s could not be written; %s is loaded without it",
			     marker_path.c_str(), row.plugin.name.c_str());
		// libobs takes the module's name from what follows the last '/' of the path (obs_open_module in
		// obs-module.c). With backslashes the name would be the whole path, which breaks
		// obs_module_config_path and obs_get_module, so the paths are converted here as libobs's own core
		// loader does. The rows keep their backslash paths for the marker and the dialog.
		std::string bin_path = row.plugin.bin_path;
		std::string data_path = row.plugin.data_path;
		std::replace(bin_path.begin(), bin_path.end(), '\\', '/');
		std::replace(data_path.begin(), data_path.end(), '\\', '/');
		obs_module_t *module = nullptr;
		const int code = obs_open_module(&module, bin_path.c_str(), data_path.c_str());
		if (code != MODULE_SUCCESS) {
			row.state = PluginState::FailedToLoad;
			row.failure = FailureOf(code);
		} else if (!obs_init_module(module)) {
			row.state = PluginState::FailedToLoad;
			row.failure = PluginFailure::StartFailed;
		} else {
			row.state = PluginState::Loaded;
		}
		// A marker that stays would mark this plugin as crashed at the next start, so a failure is logged.
		if (guarded && !DeleteFileW(Wide(marker_path).c_str()))
			blog(LOG_WARNING, "plugins: the crash guard's file %s could not be deleted (error %lu)",
			     marker_path.c_str(), GetLastError());
	}
}

} // namespace yavcu
