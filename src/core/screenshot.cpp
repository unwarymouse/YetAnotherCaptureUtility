// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/screenshot.h"
#include <cstdio>

namespace yavcu {

std::string ScreenshotFileName(int year, int month, int day, int hour, int minute, int second, ScreenshotKind kind,
			       int serial)
{
	char name[96];
	std::snprintf(name, sizeof(name), "%04d-%02d-%02d_%02d-%02d-%02d_%s", year, month, day, hour, minute, second,
		      kind == ScreenshotKind::Raw ? "raw" : "processed");
	std::string text = name;
	if (serial > 1)
		text += "_" + std::to_string(serial);
	return text + ".jpg";
}

bool ShortcutAccepted(const KeyPress &press)
{
	switch (press.key) {
	case KeyClass::Modifier:
		return false;
	case KeyClass::Escape:
	case KeyClass::Tab:
	case KeyClass::Enter:
	case KeyClass::Space:
		return press.ctrl || press.shift || press.alt;
	case KeyClass::Other:
		break;
	}
	return true;
}

std::string KeyConflict(const std::string &key, const std::vector<KeyUse> &uses)
{
	if (key.empty())
		return std::string();
	for (const KeyUse &use : uses)
		if (use.key == key)
			return use.entry;
	return std::string();
}

std::string PlainEntryTitle(const std::string &title)
{
	std::string plain;
	for (size_t i = 0; i < title.size(); ++i) {
		if (title[i] != '&') {
			plain += title[i];
		} else if (i + 1 < title.size() && title[i + 1] == '&') {
			plain += '&';
			++i;
		}
	}
	while (!plain.empty() && plain.back() == '.')
		plain.pop_back();
	return plain;
}

} // namespace yavcu
