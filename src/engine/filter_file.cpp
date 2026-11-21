// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/filter_file.h"
#include <windows.h>
#include <obs-data.h>
#include <fstream>
#include <iterator>
#include "engine/win_file.h"

namespace yavcu {

namespace {

bool IsFile(const std::string &path)
{
	const DWORD attributes = GetFileAttributesW(Wide(path).c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool SkipSpace(const std::string &t, size_t &i)
{
	while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n'))
		++i;
	return i < t.size();
}

// At the opening quote; leaves i after the closing one.
bool SkipString(const std::string &t, size_t &i)
{
	++i;
	while (i < t.size()) {
		const char c = t[i++];
		if (c == '\\')
			++i;
		else if (c == '"')
			return true;
	}
	return false;
}

bool SkipValue(const std::string &t, size_t &i)
{
	if (!SkipSpace(t, i))
		return false;
	if (t[i] == '"')
		return SkipString(t, i);
	if (t[i] == '{' || t[i] == '[') {
		int depth = 0;
		while (i < t.size()) {
			const char c = t[i];
			if (c == '"') {
				if (!SkipString(t, i))
					return false;
				continue;
			}
			if (c == '{' || c == '[')
				++depth;
			else if (c == '}' || c == ']')
				--depth;
			++i;
			if (depth == 0)
				return true;
		}
		return false;
	}
	while (i < t.size() && std::string(",]} \t\r\n").find(t[i]) == std::string::npos)
		++i;
	return true;
}

// The number of items of the array at i (its '['); leaves i at its ']'. -1 when the text is not what a JSON array looks like.
long long CountItems(const std::string &t, size_t &i)
{
	++i;
	if (!SkipSpace(t, i))
		return -1;
	if (t[i] == ']')
		return 0;
	long long count = 0;
	for (;;) {
		if (!SkipValue(t, i))
			return -1;
		++count;
		if (!SkipSpace(t, i))
			return -1;
		if (t[i] == ',') {
			++i;
			continue;
		}
		if (t[i] == ']')
			return count;
		return -1;
	}
}

// The number of items of the top-level "filters" array in the raw JSON text, counted without libobs (which drops the items
// that are not objects); -1 when there is no such array or the text cannot be followed.
long long RawFilterCount(const std::string &path)
{
	std::ifstream in(Wide(path), std::ios::binary);
	const std::string t((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	size_t i = 0;
	if (!SkipSpace(t, i) || t[i] != '{')
		return -1;
	++i;
	long long found = -1;
	if (!SkipSpace(t, i) || t[i] == '}')
		return -1;
	for (;;) {
		if (!SkipSpace(t, i) || t[i] != '"')
			return -1;
		const size_t key_start = i + 1;
		if (!SkipString(t, i))
			return -1;
		const bool is_filters = t.compare(key_start, i - 1 - key_start, "filters") == 0 && i - 1 - key_start == 7;
		if (!SkipSpace(t, i) || t[i] != ':')
			return -1;
		++i;
		if (!SkipSpace(t, i))
			return -1;
		if (is_filters && t[i] == '[') {
			found = CountItems(t, i);
			if (found < 0)
				return -1;
			++i;
		} else {
			if (is_filters)
				found = -1;
			if (!SkipValue(t, i))
				return -1;
		}
		if (!SkipSpace(t, i))
			return -1;
		if (t[i] == ',') {
			++i;
			continue;
		}
		return t[i] == '}' ? found : -1;
	}
}

// {"filters": [entries]}; null when an entry is not a JSON object.
obs_data_t *Root(const std::vector<std::string> &entries)
{
	obs_data_t *root = obs_data_create();
	obs_data_array_t *array = obs_data_array_create();
	bool ok = true;
	for (const std::string &entry : entries) {
		obs_data_t *item = obs_data_create_from_json(entry.c_str());
		if (!item) {
			ok = false;
			continue;
		}
		obs_data_array_push_back(array, item);
		obs_data_release(item);
	}
	obs_data_set_array(root, "filters", array);
	obs_data_array_release(array);
	if (!ok) {
		obs_data_release(root);
		return nullptr;
	}
	return root;
}

} // namespace

FilterFileStatus ReadFilterFile(const std::string &path, std::vector<SavedFilter> *out)
{
	out->clear();
	if (!IsFile(path))
		return FilterFileStatus::Missing;
	obs_data_t *root = obs_data_create_from_json_file(path.c_str());
	if (!root)
		return FilterFileStatus::Unreadable;
	FilterFileStatus status = FilterFileStatus::Unreadable;
	obs_data_array_t *filters = obs_data_get_array(root, "filters"); // null when missing or not an array
	if (filters) {
		status = FilterFileStatus::Loaded;
		const size_t count = obs_data_array_count(filters);
		// libobs drops the items that are not objects, so a shorter array than the file's means such an item.
		const long long raw_count = RawFilterCount(path);
		if (raw_count >= 0 && (size_t)raw_count != count)
			status = FilterFileStatus::Unreadable;
		for (size_t i = 0; i < count && status == FilterFileStatus::Loaded; ++i) {
			obs_data_t *item = obs_data_array_item(filters, i);
			SavedFilter saved;
			// Names are trimmed as the crash guard's marker and [filters] crashed items are, and the trimmed name goes into
			// the entry, so libobs, the list and the saved file agree on it (a name with spaces at either end could
			// otherwise never be held back). A name that is empty after trimming makes the file unreadable.
			const char *read_name = obs_data_get_string(item, "name");
			saved.name = TrimmedFilterName(read_name);
			if (!saved.name.empty() && saved.name != read_name)
				obs_data_set_string(item, "name", saved.name.c_str());
			const char *versioned = obs_data_get_string(item, "versioned_id");
			saved.type_id = *versioned ? versioned : obs_data_get_string(item, "id");
			obs_data_t *priv = obs_data_get_obj(item, "private_settings");
			if (priv) {
				saved.kind_saved = ParseFilterKind(obs_data_get_string(priv, "yavcu_kind"), &saved.kind);
				obs_data_release(priv);
			}
			const char *json = obs_data_get_json(item);
			saved.json = json ? json : "";
			obs_data_release(item);
			if (saved.name.empty() || saved.type_id.empty() || saved.json.empty())
				status = FilterFileStatus::Unreadable;
			else
				out->push_back(std::move(saved));
		}
		obs_data_array_release(filters);
	}
	obs_data_release(root);
	if (status != FilterFileStatus::Loaded)
		out->clear();
	return status;
}

std::string FilterFileText(const std::vector<std::string> &entries)
{
	obs_data_t *root = Root(entries);
	if (!root)
		return std::string();
	const char *json = obs_data_get_json_pretty(root);
	const std::string text = json ? json : "";
	obs_data_release(root);
	return text;
}

bool WriteFilterFile(const std::string &path, const std::vector<std::string> &entries)
{
	obs_data_t *root = Root(entries);
	if (!root)
		return false;
	const bool ok = obs_data_save_json_pretty_safe(root, path.c_str(), "tmp", nullptr);
	obs_data_release(root);
	return ok;
}

std::string BadFilterFilePath(const std::string &path)
{
	const std::string ending = ".json";
	if (path.size() >= ending.size() && path.compare(path.size() - ending.size(), ending.size(), ending) == 0)
		return path.substr(0, path.size() - ending.size()) + ".bad.json";
	return path + ".bad";
}

bool KeepBadFilterFile(const std::string &path)
{
	return MoveFileExW(Wide(path).c_str(), Wide(BadFilterFilePath(path)).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

} // namespace yavcu
