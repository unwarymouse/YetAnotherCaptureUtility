// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/shader_cache.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace yavcu {
namespace {

std::mutex g_mutex; // the folder and the logged-once flags
std::wstring g_folder;
bool g_logged_save = false;
bool g_logged_bad = false;

std::mutex g_log_mutex; // the log function, and the messages that came before it was set
std::function<void(const std::string &)> g_log;
std::vector<std::string> g_pending;

std::atomic<uint64_t> g_hits{0}, g_misses{0}, g_bad{0}, g_saved{0}, g_save_failed{0};
std::atomic<uint64_t> g_temp_counter{0};

// Called under g_mutex or not; the log function must not call back into the cache.
void Log(const std::string &text)
{
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (g_log)
		g_log(text);
	else if (g_pending.size() < 16)
		g_pending.push_back(text);
}

std::string Narrow(const std::wstring &text)
{
	if (text.empty())
		return std::string();
	const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
	std::string out((size_t)size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), size, nullptr, nullptr);
	return out;
}

int64_t FileTimeToUnixSeconds(const FILETIME &ft)
{
	ULARGE_INTEGER t;
	t.LowPart = ft.dwLowDateTime;
	t.HighPart = ft.dwHighDateTime;
	return (int64_t)(t.QuadPart / 10'000'000ull) - 11'644'473'600ll;
}

// Writes a probe file into the folder and deletes it again; false (with the error) when the folder cannot be written.
bool FolderWritable(const std::wstring &folder, DWORD *error)
{
	// Named per process, so two programs starting on the same folder do not take each other's probe for a failure.
	const std::wstring probe = folder + L"\\write-test-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
	HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		*error = GetLastError();
		return false;
	}
	const char byte = 'x';
	DWORD written = 0;
	const bool wrote = WriteFile(file, &byte, 1, &written, nullptr) && written == 1;
	*error = wrote ? 0 : GetLastError();
	CloseHandle(file);
	if (!DeleteFileW(probe.c_str()) && wrote) {
		*error = GetLastError();
		return false;
	}
	return wrote;
}

// Deletes the entries whose last-write time is older than 90 days; returns how many.
size_t Prune(const std::wstring &folder)
{
	std::vector<std::wstring> names;
	std::vector<int64_t> times;
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW((folder + L"\\*.cso").c_str(), &data);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				continue;
			names.push_back(data.cFileName);
			times.push_back(FileTimeToUnixSeconds(data.ftLastWriteTime));
		} while (FindNextFileW(find, &data));
		FindClose(find);
	}
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	size_t deleted = 0;
	for (const size_t i : FilesToPrune(times, FileTimeToUnixSeconds(now)))
		if (DeleteFileW((folder + L"\\" + names[i]).c_str()))
			++deleted;
	return deleted;
}

std::wstring EntryPath(const std::wstring &folder, const ShaderKey &key)
{
	const std::string hex = key.hex();
	return folder + L"\\" + std::wstring(hex.begin(), hex.end()) + L".cso";
}

} // namespace

void SetShaderCacheLog(std::function<void(const std::string &)> log)
{
	std::lock_guard<std::mutex> lock(g_log_mutex);
	g_log = std::move(log);
	if (!g_log)
		return;
	for (const std::string &text : g_pending)
		g_log(text);
	g_pending.clear();
}

void SetShaderCacheFolder(const std::wstring &folder)
{
	std::lock_guard<std::mutex> lock(g_mutex);
	g_folder.clear();
	if (folder.empty())
		return;
	DWORD error = 0;
	if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
		error = GetLastError();
	if (!error && !FolderWritable(folder, &error) && !error)
		error = ERROR_WRITE_FAULT; // not writable, with no error told
	if (error) {
		Log("The shader cache folder " + Narrow(folder) + " cannot be written (error " + std::to_string(error) +
		    "); shaders are compiled each time.");
		return;
	}
	g_folder = folder;
	const size_t removed = Prune(folder);
	if (removed)
		Log("The shader cache removed " + std::to_string(removed) + " entries unused for 90 days.");
}

std::wstring ShaderCacheFolder()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	return g_folder;
}

std::string ShaderCompilerVersion()
{
	static const std::string version = [] {
		HMODULE module = GetModuleHandleW(L"d3dcompiler_47.dll");
		if (!module)
			module = LoadLibraryW(L"d3dcompiler_47.dll");
		if (!module)
			return std::string();
		wchar_t path[MAX_PATH];
		const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
		if (length == 0 || length >= MAX_PATH)
			return std::string();
		DWORD ignored = 0;
		const DWORD size = GetFileVersionInfoSizeW(path, &ignored);
		if (!size)
			return std::string();
		std::vector<char> block(size);
		if (!GetFileVersionInfoW(path, 0, size, block.data()))
			return std::string();
		VS_FIXEDFILEINFO *info = nullptr;
		UINT info_size = 0;
		if (!VerQueryValueW(block.data(), L"\\", reinterpret_cast<LPVOID *>(&info), &info_size) || !info ||
		    info_size < sizeof(VS_FIXEDFILEINFO))
			return std::string();
		char text[64];
		std::snprintf(text, sizeof(text), "%u.%u.%u.%u", (unsigned)HIWORD(info->dwFileVersionMS),
			      (unsigned)LOWORD(info->dwFileVersionMS), (unsigned)HIWORD(info->dwFileVersionLS),
			      (unsigned)LOWORD(info->dwFileVersionLS));
		return std::string(text);
	}();
	return version;
}

bool LoadCachedShader(const ShaderKey &key, Microsoft::WRL::ComPtr<ID3DBlob> *blob)
{
	const std::wstring folder = ShaderCacheFolder();
	if (folder.empty())
		return false;
	const std::wstring path = EntryPath(folder, key);
	// Opened for reading and for setting the last-write time in one go; a file that cannot be opened for the second is
	// read all the same.
	bool can_touch = true;
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE,
				  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) {
		can_touch = false;
		file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
				   FILE_ATTRIBUTE_NORMAL, nullptr);
	}
	if (file == INVALID_HANDLE_VALUE) {
		++g_misses;
		return false;
	}
	std::vector<uint8_t> bytes;
	LARGE_INTEGER size;
	bool read = GetFileSizeEx(file, &size) && size.QuadPart >= 0 && size.QuadPart < (1ll << 30);
	if (read) {
		bytes.resize((size_t)size.QuadPart);
		size_t done = 0;
		while (read && done < bytes.size()) {
			DWORD got = 0;
			read = ReadFile(file, bytes.data() + done, (DWORD)std::min<size_t>(bytes.size() - done, 1u << 24), &got, nullptr) &&
			       got > 0;
			done += got;
		}
	}
	std::vector<uint8_t> code;
	if (!read || !UnpackShaderEntry(bytes, key, &code)) {
		CloseHandle(file);
		++g_bad;
		bool first = false;
		{
			std::lock_guard<std::mutex> lock(g_mutex);
			first = !g_logged_bad;
			g_logged_bad = true;
		}
		if (first)
			Log("The shader cache entry " + key.hex() + ".cso is damaged; it is compiled again.");
		++g_misses;
		return false;
	}
	Microsoft::WRL::ComPtr<ID3DBlob> made;
	if (FAILED(D3DCreateBlob(code.size(), made.GetAddressOf()))) {
		CloseHandle(file);
		++g_misses;
		return false;
	}
	std::memcpy(made->GetBufferPointer(), code.data(), code.size());
	if (can_touch) {
		FILETIME now;
		GetSystemTimeAsFileTime(&now);
		SetFileTime(file, nullptr, nullptr, &now);
	}
	CloseHandle(file);
	*blob = made;
	++g_hits;
	return true;
}

void SaveCachedShader(const ShaderKey &key, ID3DBlob *blob)
{
	const std::wstring folder = ShaderCacheFolder();
	if (folder.empty() || !blob)
		return;
	const std::vector<uint8_t> entry = PackShaderEntry(key, blob->GetBufferPointer(), blob->GetBufferSize());
	const std::wstring final_path = EntryPath(folder, key);
	const std::wstring temp_path = final_path.substr(0, final_path.size() - 4) + L"." + std::to_wstring(GetCurrentProcessId()) +
				       L"." + std::to_wstring(g_temp_counter++) + L".tmp";
	DWORD error = 0;
	HANDLE file = CreateFileW(temp_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		error = GetLastError();
	} else {
		size_t done = 0;
		bool wrote = true;
		while (wrote && done < entry.size()) {
			DWORD put = 0;
			wrote = WriteFile(file, entry.data() + done, (DWORD)std::min<size_t>(entry.size() - done, 1u << 24), &put,
					  nullptr) && put > 0;
			done += put;
		}
		if (!wrote)
			error = GetLastError();
		CloseHandle(file);
		if (!error && !MoveFileExW(temp_path.c_str(), final_path.c_str(), MOVEFILE_REPLACE_EXISTING))
			error = GetLastError();
		if (error)
			DeleteFileW(temp_path.c_str());
	}
	if (!error) {
		++g_saved;
		return;
	}
	++g_save_failed;
	bool first = false;
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		first = !g_logged_save;
		g_logged_save = true;
	}
	if (first)
		Log("The shader cache could not save an entry (error " + std::to_string(error) + ").");
}

ShaderCacheCounts ShaderCacheCountsForCheck()
{
	ShaderCacheCounts c;
	c.hits = g_hits;
	c.misses = g_misses;
	c.bad = g_bad;
	c.saved = g_saved;
	c.save_failed = g_save_failed;
	return c;
}

size_t ShaderCacheEntriesForCheck()
{
	const std::wstring folder = ShaderCacheFolder();
	if (folder.empty())
		return 0;
	size_t count = 0;
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW((folder + L"\\*.cso").c_str(), &data);
	if (find == INVALID_HANDLE_VALUE)
		return 0;
	do {
		if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
			++count;
	} while (FindNextFileW(find, &data));
	FindClose(find);
	return count;
}

} // namespace yavcu
