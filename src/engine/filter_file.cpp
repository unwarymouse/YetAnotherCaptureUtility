// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/filter_file.h"
#include <windows.h>
#include <obs-data.h>

namespace yavcu {

namespace {

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring out((size_t)size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), size);
	return out;
}

bool IsFile(const std::string &path)
{
	const DWORD attributes = GetFileAttributesW(Wide(path).c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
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
		for (size_t i = 0; i < count && status == FilterFileStatus::Loaded; ++i) {
			obs_data_t *item = obs_data_array_item(filters, i);
			SavedFilter saved;
			saved.name = obs_data_get_string(item, "name");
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
