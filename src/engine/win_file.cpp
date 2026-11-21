// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/win_file.h"
#include <windows.h>

namespace yavcu {

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring out((size_t)size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), size);
	return out;
}

std::string Utf8(const std::wstring &wide)
{
	if (wide.empty())
		return std::string();
	const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
	std::string out((size_t)size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), out.data(), size, nullptr, nullptr);
	return out;
}

bool WriteMarker(const std::string &path, const std::string &text, bool flush)
{
	HANDLE file = CreateFileW(Wide(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	bool ok = WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr) && written == text.size();
	if (ok && flush)
		ok = FlushFileBuffers(file) != 0;
	CloseHandle(file);
	return ok;
}

} // namespace yavcu
