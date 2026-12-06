// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/ffprobe.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include "engine/win_file.h"

namespace yavcu {
namespace {

double ParseDuration(const std::string &text)
{
	// "5.033333" or the tag's "00:00:05.033000000"; "N/A" gives -1.
	int h = 0, m = 0;
	double sec = 0;
	if (sscanf_s(text.c_str(), "%d:%d:%lf", &h, &m, &sec) == 3)
		return h * 3600.0 + m * 60.0 + sec;
	char *end = nullptr;
	const double value = std::strtod(text.c_str(), &end);
	return end != text.c_str() ? value : -1.0;
}

bool FileExists(const std::wstring &path)
{
	const DWORD attributes = GetFileAttributesW(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

} // namespace

// ffprobe's default output (one key=value line each, between [STREAM] and [/STREAM]) is read by key: its csv output has ffprobe's
// own field order.
std::vector<ProbeStream> ProbeFile(const std::wstring &ffprobe_path, const std::string &file_path,
				   const std::function<void(const std::string &)> &say)
{
	std::vector<ProbeStream> rows;
	const auto tell = [&say](const std::string &text) {
		if (say)
			say(text);
	};
	SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
	HANDLE read_end = nullptr, write_end = nullptr;
	if (!CreatePipe(&read_end, &write_end, &sa, 0))
		return rows;
	SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
	std::wstring command = L"\"" + ffprobe_path +
			       L"\" -v error -count_frames -show_entries "
			       L"stream=codec_type,codec_name,width,height,nb_read_frames,duration,start_time:stream_tags=DURATION -of default \"" +
			       Wide(file_path) + L"\"";
	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdOutput = write_end;
	startup.hStdError = write_end;
	startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	PROCESS_INFORMATION process = {};
	const BOOL created = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
					    &process);
	CloseHandle(write_end);
	if (!created) {
		CloseHandle(read_end);
		tell("ffprobe could not be started (error " + std::to_string(GetLastError()) + ")");
		return rows;
	}
	std::string output;
	const ULONGLONG start = GetTickCount64();
	for (;;) {
		DWORD available = 0;
		if (!PeekNamedPipe(read_end, nullptr, 0, nullptr, &available, nullptr))
			break; // the pipe is closed: ffprobe has ended
		if (available) {
			char buffer[4096];
			DWORD got = 0;
			if (!ReadFile(read_end, buffer, std::min<DWORD>(available, sizeof(buffer)), &got, nullptr) || !got)
				break;
			output.append(buffer, got);
			continue;
		}
		if (GetTickCount64() - start > 30000) {
			tell("ffprobe did not end within 30 s");
			TerminateProcess(process.hProcess, 1);
			break;
		}
		Sleep(10);
	}
	WaitForSingleObject(process.hProcess, 5000);
	CloseHandle(process.hProcess);
	CloseHandle(process.hThread);
	CloseHandle(read_end);
	ProbeStream row;
	size_t pos = 0;
	while (pos < output.size()) {
		size_t end = output.find('\n', pos);
		if (end == std::string::npos)
			end = output.size();
		std::string line = output.substr(pos, end - pos);
		pos = end + 1;
		while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
			line.pop_back();
		if (line == "[STREAM]") {
			row = ProbeStream();
			continue;
		}
		if (line == "[/STREAM]") {
			rows.push_back(row);
			continue;
		}
		const size_t eq = line.find('=');
		if (eq == std::string::npos) {
			if (!line.empty())
				tell("ffprobe: " + line);
			continue;
		}
		const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
		if (key == "codec_type")
			row.type = value;
		else if (key == "codec_name")
			row.codec = value;
		else if (key == "width")
			row.width = std::atoi(value.c_str());
		else if (key == "height")
			row.height = std::atoi(value.c_str());
		else if (key == "nb_read_frames")
			row.frames = std::atol(value.c_str());
		else if (key == "start_time" && value != "N/A")
			row.start = std::atof(value.c_str());
		else if ((key == "duration" || key == "TAG:DURATION") && row.duration < 0)
			row.duration = ParseDuration(value);
	}
	for (ProbeStream &r : rows)
		if (r.type == "audio")
			r.width = r.height = 0, r.frames = 0;
	return rows;
}

std::wstring FindFfprobe(const std::wstring &program_folder)
{
	std::wstring folder = program_folder;
	while (!folder.empty() && folder.back() == L'\\')
		folder.pop_back();
	for (int level = 0; level < 6 && !folder.empty(); ++level) {
		const std::wstring deps = folder + L"\\obs-studio\\.deps\\";
		std::vector<std::wstring> packs;
		WIN32_FIND_DATAW found;
		HANDLE find = FindFirstFileW((deps + L"obs-deps-20*-x64").c_str(), &found);
		if (find != INVALID_HANDLE_VALUE) {
			do {
				if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
					packs.push_back(found.cFileName);
			} while (FindNextFileW(find, &found));
			FindClose(find);
		}
		std::sort(packs.begin(), packs.end());
		for (auto it = packs.rbegin(); it != packs.rend(); ++it) {
			const std::wstring candidate = deps + *it + L"\\bin\\ffprobe.exe";
			if (FileExists(candidate))
				return candidate;
		}
		const size_t slash = folder.find_last_of(L'\\');
		if (slash == std::wstring::npos)
			break;
		folder.resize(slash);
	}
	return std::wstring();
}

} // namespace yavcu
