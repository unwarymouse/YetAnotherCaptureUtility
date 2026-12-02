// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/filter_rules.h"
#include <algorithm>
#include <cctype>

namespace yavcu {

namespace {

constexpr uint32_t kVideoFlag = 1u << 0;        // OBS_SOURCE_VIDEO
constexpr uint32_t kAudioFlag = 1u << 1;        // OBS_SOURCE_AUDIO
constexpr uint32_t kDeprecatedFlag = 1u << 8;   // OBS_SOURCE_DEPRECATED
constexpr uint32_t kCapDisabledFlag = 1u << 10; // OBS_SOURCE_CAP_DISABLED (and OBS_SOURCE_CAP_OBSOLETE)

std::string Lower(const std::string &text)
{
	std::string out = text;
	std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return out;
}

std::string Trim(const std::string &text)
{
	const char *space = " \t\r\n";
	const size_t first = text.find_first_not_of(space);
	if (first == std::string::npos)
		return std::string();
	const size_t last = text.find_last_not_of(space);
	return text.substr(first, last - first + 1);
}

int HexValue(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

} // namespace

const char *FilterKindName(FilterKind kind)
{
	return kind == FilterKind::Audio ? "audio" : "video";
}

bool ParseFilterKind(const std::string &text, FilterKind *kind)
{
	const std::string key = Lower(Trim(text));
	if (key == "video") {
		*kind = FilterKind::Video;
		return true;
	}
	if (key == "audio") {
		*kind = FilterKind::Audio;
		return true;
	}
	return false;
}

const char *FilterStepName(FilterStep step)
{
	switch (step) {
	case FilterStep::SetUp:
		return "set up";
	case FilterStep::Add:
		return "add";
	case FilterStep::Change:
		return "change";
	}
	return "set up";
}

bool ParseFilterStep(const std::string &text, FilterStep *step)
{
	const std::string key = Lower(Trim(text));
	for (const FilterStep candidate : {FilterStep::SetUp, FilterStep::Add, FilterStep::Change}) {
		if (key == FilterStepName(candidate)) {
			*step = candidate;
			return true;
		}
	}
	return false;
}

std::string TrimmedFilterName(const std::string &text)
{
	return Trim(text);
}

bool FilterNameTaken(const std::vector<std::string> &names, const std::string &name)
{
	return std::find(names.begin(), names.end(), name) != names.end();
}

std::string UniqueFilterName(const std::string &base, const std::vector<std::string> &names)
{
	const std::string trimmed = Trim(base).empty() ? std::string("Filter") : Trim(base);
	if (!FilterNameTaken(names, trimmed))
		return trimmed;
	for (int n = 2;; ++n) {
		const std::string candidate = trimmed + " " + std::to_string(n);
		if (!FilterNameTaken(names, candidate))
			return candidate;
	}
}

void SortFilterTypes(std::vector<FilterType> *types)
{
	std::sort(types->begin(), types->end(), [](const FilterType &a, const FilterType &b) {
		const std::string la = Lower(a.name);
		const std::string lb = Lower(b.name);
		return la != lb ? la < lb : a.id < b.id;
	});
}

bool ListedFilterType(FilterKind kind, const std::string &id, uint32_t output_flags)
{
	if (id == "yavcu_frame_tap" || id == "yavcu_sync_beep" || id == "yavcu_filter_timer")
		return false;
	if (output_flags & (kDeprecatedFlag | kCapDisabledFlag))
		return false;
	return (output_flags & (kind == FilterKind::Video ? kVideoFlag : kAudioFlag)) != 0;
}

bool MovedPosition(size_t count, size_t position, int delta, size_t *to)
{
	if (position >= count || (delta != -1 && delta != 1))
		return false;
	if (delta < 0 && position == 0)
		return false;
	if (delta > 0 && position + 1 >= count)
		return false;
	*to = delta < 0 ? position - 1 : position + 1;
	return true;
}

int ChainIndex(const ChainLayout &layout, FilterKind kind, size_t position)
{
	const std::vector<bool> &own = kind == FilterKind::Video ? layout.video : layout.audio;
	if (position >= own.size() || !own[position])
		return -1;
	const size_t video_attached = (size_t)std::count(layout.video.begin(), layout.video.end(), true);
	const size_t audio_attached = (size_t)std::count(layout.audio.begin(), layout.audio.end(), true);
	const size_t before = (size_t)std::count(own.begin(), own.begin() + (std::ptrdiff_t)position, true);
	// The filter's place in the order of additions: the attached video rows first, then the attached audio rows. The last one
	// added is at index 0, after the outer filters.
	const size_t added = (kind == FilterKind::Video ? 0 : video_attached) + before;
	return (int)(layout.outer + (video_attached + audio_attached - 1 - added));
}

std::string EncodeFilterName(const std::string &name)
{
	// The first and the last character are encoded whole when they are a space, a tab or not ASCII: the settings file trims
	// every kind of space at both ends of a value (QString::trimmed, as a no-break or ideographic space), and an encoded one
	// is not trimmed.
	size_t first_end = 0; // the first character: bytes [0, first_end)
	while (first_end < name.size() && (first_end == 0 || ((unsigned char)name[first_end] & 0xC0) == 0x80))
		++first_end;
	size_t last_begin = name.size(); // the last character: bytes [last_begin, size)
	while (last_begin > 0 && (last_begin == name.size() || ((unsigned char)name[last_begin] & 0xC0) == 0x80))
		--last_begin;
	const auto at_end_to_encode = [&](size_t begin, size_t end) {
		if (begin >= end)
			return false;
		const unsigned char c = (unsigned char)name[begin];
		return c == ' ' || c == '\t' || c >= 0x80;
	};
	const bool encode_first = at_end_to_encode(0, first_end);
	const bool encode_last = at_end_to_encode(last_begin, name.size());
	static const char kHex[] = "0123456789ABCDEF";
	std::string out;
	for (size_t i = 0; i < name.size(); ++i) {
		const char c = name[i];
		if ((encode_first && i < first_end) || (encode_last && i >= last_begin)) {
			out += '%';
			out += kHex[(unsigned char)c >> 4];
			out += kHex[(unsigned char)c & 0xF];
			continue;
		}
		switch (c) {
		case '%':
			out += "%25";
			break;
		case ',':
			out += "%2C";
			break;
		case '\r':
			out += "%0D";
			break;
		case '\n':
			out += "%0A";
			break;
		default:
			out += c;
		}
	}
	return out;
}

std::string DecodeFilterName(const std::string &text)
{
	std::string out;
	for (size_t i = 0; i < text.size(); ++i) {
		if (text[i] == '%' && i + 2 < text.size() && HexValue(text[i + 1]) >= 0 && HexValue(text[i + 2]) >= 0) {
			out += (char)(HexValue(text[i + 1]) * 16 + HexValue(text[i + 2]));
			i += 2;
		} else {
			out += text[i];
		}
	}
	return out;
}

std::string CrashedFilterItem(FilterKind kind, const std::string &name)
{
	return std::string(FilterKindName(kind)) + ":" + EncodeFilterName(name);
}

bool ParseCrashedFilterItem(const std::string &item, FilterKind *kind, std::string *name)
{
	const size_t colon = item.find(':');
	if (colon == std::string::npos)
		return false;
	FilterKind parsed = FilterKind::Video;
	if (!ParseFilterKind(item.substr(0, colon), &parsed))
		return false;
	const std::string decoded = DecodeFilterName(Trim(item.substr(colon + 1)));
	if (decoded.empty())
		return false;
	*kind = parsed;
	*name = decoded;
	return true;
}

bool IsFilterHeldBack(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name)
{
	for (const std::string &item : crashed) {
		FilterKind k = FilterKind::Video;
		std::string n;
		if (ParseCrashedFilterItem(item, &k, &n) && k == kind && n == name)
			return true;
	}
	return false;
}

std::vector<std::string> WithoutCrashedFilter(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name)
{
	std::vector<std::string> out;
	for (const std::string &item : crashed) {
		FilterKind k = FilterKind::Video;
		std::string n;
		if (ParseCrashedFilterItem(item, &k, &n) && k == kind && n == name)
			continue;
		out.push_back(item);
	}
	return out;
}

std::string FilterMarkerText(const FilterMarker &marker)
{
	return std::string(FilterStepName(marker.step)) + "\n" + FilterKindName(marker.kind) + "\n" + EncodeFilterName(marker.name) +
	       "\n" + marker.type_id + "\n";
}

bool ParseFilterMarker(const std::string &text, FilterMarker *marker)
{
	std::vector<std::string> lines;
	size_t start = 0;
	while (start <= text.size() && lines.size() < 4) {
		const size_t end = text.find('\n', start);
		lines.push_back(Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start)));
		if (end == std::string::npos)
			break;
		start = end + 1;
	}
	if (lines.size() < 4)
		return false;
	FilterMarker parsed;
	if (!ParseFilterStep(lines[0], &parsed.step) || !ParseFilterKind(lines[1], &parsed.kind))
		return false;
	parsed.name = DecodeFilterName(lines[2]);
	parsed.type_id = lines[3];
	if (parsed.name.empty() || parsed.type_id.empty())
		return false;
	*marker = parsed;
	return true;
}

std::string HeldBackItem(const FilterMarker &marker)
{
	return marker.step == FilterStep::SetUp ? CrashedFilterItem(marker.kind, marker.name) : std::string();
}

std::string FilterRowText(const FilterRow &row)
{
	switch (row.state) {
	case FilterState::Ready:
		return row.name;
	case FilterState::NotAvailable:
		return row.name + " (not available)";
	case FilterState::HeldBack:
		return row.name + " (closed the program while starting)";
	}
	return row.name;
}

std::string FilterStateName(FilterState state)
{
	switch (state) {
	case FilterState::Ready:
		return "ready";
	case FilterState::NotAvailable:
		return "not available";
	case FilterState::HeldBack:
		return "held back";
	}
	return "ready";
}

std::string FilterCrashNoticeTitle(FilterStep step)
{
	switch (step) {
	case FilterStep::SetUp:
		return "Filter not used";
	case FilterStep::Add:
		return "Filter not added";
	case FilterStep::Change:
		return "Filter settings not changed";
	}
	return "Filter not used";
}

std::string FilterCrashNoticeText(const FilterMarker &marker, const std::string &type_name)
{
	switch (marker.step) {
	case FilterStep::SetUp:
		return "The filter " + marker.name +
		       " closed the program while it was being set up, so it is not used. Its settings are kept. " +
		       (marker.kind == FilterKind::Audio ? "Audio" : "Video") + " > Filters... can try it again.";
	case FilterStep::Add:
		return "The filter type " + (type_name.empty() ? marker.type_id : type_name) + " closed the program while it was added.";
	case FilterStep::Change:
		return "The filter " + marker.name +
		       " closed the program when its settings were changed. The settings from before the change are kept.";
	}
	return std::string();
}

std::string FilterFileNoticeTitle()
{
	return "Filters not loaded";
}

std::string FilterFileNoticeText(bool kept)
{
	return kept ? "The file filters.json could not be read, so the program starts without filters. It is kept as filters.bad.json."
		    : "The file filters.json could not be read, so the program starts without filters, and filter changes are not "
		      "saved in this session.";
}

} // namespace yavcu
