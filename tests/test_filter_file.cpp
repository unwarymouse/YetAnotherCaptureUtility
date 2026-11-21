// SPDX-License-Identifier: GPL-2.0-or-later
// filters.json (plan 15): read and written through libobs's obs_data, without starting the engine.
#include "check.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>
#include <string>
#include <vector>
#include "engine/filter_file.h"

using namespace yavcu;

namespace {

std::string PathIn(const QTemporaryDir &dir, const char *name)
{
	return QDir(dir.path()).filePath(QString::fromLatin1(name)).toStdString();
}

bool Write(const std::string &path, const QByteArray &bytes)
{
	QFile file(QString::fromStdString(path));
	return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

QByteArray Read(const std::string &path)
{
	QFile file(QString::fromStdString(path));
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

const char *const kColor = R"({"prev_ver":553648129,"name":"Color Correction","uuid":"6c1f0b46-0000-4000-8000-000000000001",)"
			   R"("id":"color_filter","versioned_id":"color_filter_v2","settings":{"gamma":0.5},"enabled":true,)"
			   R"("private_settings":{"yavcu_kind":"video"}})";
const char *const kNoise = R"({"name":"Noise Suppression","id":"noise_suppress_filter","versioned_id":"noise_suppress_filter_v2",)"
			   R"("settings":{"method":"speex"},"enabled":false,"private_settings":{"yavcu_kind":"audio"}})";
// A type no plugin registers, with a number beyond a double's exact range: kept exactly.
const char *const kUnknown = R"({"name":"Gone","id":"yavcu_no_such_filter","settings":{"strength":7,"big":9007199254740993},)"
			     R"("enabled":true})";

} // namespace

TEST(filter_file_missing)
{
	QTemporaryDir dir;
	std::vector<SavedFilter> saved = {SavedFilter{}};
	CHECK(ReadFilterFile(PathIn(dir, "filters.json"), &saved) == FilterFileStatus::Missing);
	CHECK(saved.empty());
}

TEST(filter_file_round_trip)
{
	QTemporaryDir dir;
	const std::string path = PathIn(dir, "filters.json");
	CHECK(WriteFilterFile(path, {kColor, kNoise, kUnknown}));
	std::vector<SavedFilter> saved;
	CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Loaded);
	CHECK(saved.size() == 3);
	if (saved.size() != 3)
		return;
	CHECK(saved[0].name == "Color Correction" && saved[0].type_id == "color_filter_v2" && saved[0].kind == FilterKind::Video &&
	      saved[0].kind_saved);
	CHECK(saved[1].name == "Noise Suppression" && saved[1].type_id == "noise_suppress_filter_v2" &&
	      saved[1].kind == FilterKind::Audio && saved[1].kind_saved);
	// An entry of a type no plugin registers is read as it is: its id is its type when it has no versioned_id; no kind saved.
	CHECK(saved[2].name == "Gone" && saved[2].type_id == "yavcu_no_such_filter" && !saved[2].kind_saved);
	CHECK(saved[2].json.find("9007199254740993") != std::string::npos);
	// Written again from what was read: the same entries.
	std::vector<std::string> entries;
	for (const SavedFilter &s : saved)
		entries.push_back(s.json);
	const std::string again = PathIn(dir, "again.json");
	CHECK(WriteFilterFile(again, entries));
	std::vector<SavedFilter> back;
	CHECK(ReadFilterFile(again, &back) == FilterFileStatus::Loaded && back.size() == 3);
	for (size_t i = 0; i < back.size() && i < saved.size(); ++i)
		CHECK(back[i].json == saved[i].json);
	// OBS's format: {"filters": [ ... ]}, in the order given.
	const QByteArray text = Read(path);
	CHECK(text.contains("\"filters\"") && text.indexOf("Color Correction") < text.indexOf("Noise Suppression") &&
	      text.indexOf("Noise Suppression") < text.indexOf("\"Gone\""));
	CHECK(FilterFileText({}).find("\"filters\"") != std::string::npos);
}

TEST(filter_file_trims_names)
{
	// A name with spaces at either end is read trimmed, also in the entry's JSON (what libobs is given and what is saved),
	// as the crash guard's marker and [filters] crashed items have it.
	QTemporaryDir dir;
	const std::string path = PathIn(dir, "filters.json");
	CHECK(Write(path, R"({"filters": [{"name": "Foo ", "id": "color_filter", "settings": {"gamma": 0.5}},)"
			  R"({"name": "\t Bar\r\n", "id": "yavcu_no_such_filter"}]})"));
	std::vector<SavedFilter> saved;
	CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Loaded && saved.size() == 2);
	if (saved.size() != 2)
		return;
	CHECK(saved[0].name == "Foo" && saved[0].json.find("\"name\":\"Foo\"") != std::string::npos &&
	      saved[0].json.find("Foo ") == std::string::npos && saved[0].json.find("\"gamma\":0.5") != std::string::npos);
	CHECK(saved[1].name == "Bar" && saved[1].json.find("\"name\":\"Bar\"") != std::string::npos);
}

TEST(filter_file_unreadable)
{
	QTemporaryDir dir;
	const std::string path = PathIn(dir, "filters.json");
	std::vector<SavedFilter> saved;
	for (const char *bad : {"not json at all", "", "[1, 2]", R"({"filters": "none"})", R"({"other": []})",
				R"({"filters": [{"id": "color_filter"}]})", R"({"filters": [{"name": "No Type"}]})",
				// libobs drops the items that are not objects: such an array is unreadable, not empty.
				R"({"filters": [1, "x"]})",
				R"({"filters": [{"name": "A", "id": "color_filter"}, 3]})"}) {
		CHECK(Write(path, bad));
		CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Unreadable && saved.empty());
	}
	// A name made only of spaces, tabs and line breaks is no name.
	CHECK(Write(path, R"({"filters": [{"name": " \t\r\n ", "id": "color_filter"}]})"));
	CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Unreadable && saved.empty());
	// Brackets, commas and quotes inside strings and other keys do not confuse the count of the items.
	CHECK(Write(path, R"({"x": [1, [2]], "filters": [{"name": "a]\",[", "id": "color_filter", "settings": {"l": [1, 2]}}]})"));
	CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Loaded && saved.size() == 1);
	CHECK(Write(path, R"({"filters": []})"));
	CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Loaded && saved.empty());
	// Kept as filters.bad.json, replacing an older one.
	CHECK(Write(path, "broken"));
	const std::string bad = BadFilterFilePath(path);
	CHECK(QFileInfo(QString::fromStdString(bad)).fileName() == QStringLiteral("filters.bad.json"));
	CHECK(Write(bad, "older"));
	CHECK(KeepBadFilterFile(path));
	CHECK(!QFileInfo::exists(QString::fromStdString(path)));
	CHECK(Read(bad) == "broken");
}
