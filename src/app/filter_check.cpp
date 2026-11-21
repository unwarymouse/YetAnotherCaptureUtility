// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/filter_check.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>
#include <string>
#include <vector>
#include "app/check_harness.h"
#include "app/filter_start.h"
#include "app/plugin_start.h"
#include "core/filter_rules.h"
#include "core/settings.h"
#include "engine/engine.h"

using check::Check;
using check::ChildRun;
using check::Line;
using check::PrintChild;

namespace {

const char *const kCrashName = "Crash Test";

void Put(QFile &out, const QString &line)
{
	out.write((line + QLatin1Char('\n')).toUtf8());
	out.flush();
}

QString MarkerLine(bool taken, const yavcu::FilterMarker &m)
{
	if (!taken)
		return QStringLiteral("marker taken: (none)");
	return QStringLiteral("marker taken: %1|%2|%3|%4")
		.arg(QString::fromLatin1(yavcu::FilterStepName(m.step)), QString::fromLatin1(yavcu::FilterKindName(m.kind)),
		     QString::fromStdString(m.name), QString::fromStdString(m.type_id));
}

void PutRows(QFile &out, yavcu::Engine &engine, const QString &prefix)
{
	for (const yavcu::FilterKind kind : {yavcu::FilterKind::Video, yavcu::FilterKind::Audio}) {
		for (const yavcu::FilterRow &row : engine.filters(kind))
			Put(out, QStringLiteral("%1\t%2\t%3\t%4")
					 .arg(prefix, QString::fromLatin1(yavcu::FilterKindName(kind)), QString::fromStdString(row.name),
					      QString::fromStdString(yavcu::FilterStateName(row.state))));
	}
}

uint64_t IdOf(yavcu::Engine &engine, const char *name)
{
	for (const yavcu::FilterRow &row : engine.filters(yavcu::FilterKind::Video))
		if (row.name == name)
			return row.id;
	return 0;
}

} // namespace

int RunFilterChild(const QString &settings_folder, const QString &plugin_folder, const QString &out_path, const QString &action)
{
	const QString ini = QDir(settings_folder).filePath(QStringLiteral("yavcu.ini"));
	yavcu::Settings settings;
	yavcu::LoadSettings(ini, &settings);
	yavcu::FilterMarker marker;
	QString marker_log;
	const bool taken = TakeFilterCrashMarker(settings_folder, &settings, ini, &marker, &marker_log);
	yavcu::PluginLoadOptions plugin_options = PluginOptions(settings_folder, settings, false, plugin_folder);
	// The test plugin that ends the process while it loads would end every run: it is held back as a normal start holds it.
	plugin_options.crashed.push_back("yavcu-test-crash");

	QFile out(out_path);
	if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return 4;
	yavcu::Engine engine;
	std::string error;
	if (!engine.start(QDir(settings_folder).filePath(QStringLiteral("yavcu.log")).toStdString(),
			  QDir(settings_folder).filePath(QStringLiteral("plugin_config")).toStdString(), &error, &plugin_options)) {
		Put(out, QStringLiteral("engine error: %1").arg(QString::fromStdString(error)));
		return 5;
	}
	if (!marker_log.isEmpty())
		engine.log(marker_log.toStdString());
	Put(out, MarkerLine(taken, marker));
	bool kept = false;
	const yavcu::FilterFileStatus status = engine.loadFilters(FilterSetupFor(settings_folder, settings), &kept);
	Put(out, QStringLiteral("file: %1")
			 .arg(status == yavcu::FilterFileStatus::Missing  ? QStringLiteral("missing")
			      : status == yavcu::FilterFileStatus::Loaded ? QStringLiteral("loaded")
									  : QStringLiteral("unreadable")));
	// The notices a normal start shows once (MainWindow::noteFilterCrash and noteFilterFileUnreadable post these texts).
	if (taken)
		Put(out, QStringLiteral("notice: %1")
				 .arg(QString::fromStdString(yavcu::FilterCrashNoticeText(marker, engine.filterTypeName(marker.type_id)))));
	if (status == yavcu::FilterFileStatus::Unreadable)
		Put(out, QStringLiteral("notice: %1").arg(QString::fromStdString(yavcu::FilterFileNoticeText(kept))));
	// The first capture: each filter is attached (its filter_add) under the guard, as at the viewer's first capture.
	engine.setTestPattern(320, 180, 30);
	PutRows(out, engine, QStringLiteral("row"));
	Put(out, QStringLiteral("crashed: %1").arg(settings.filters.crashed.join(QLatin1Char(','))));
	// filters.json is saved as the window's save timer and the main window's close save it: an entry held back or not
	// available is written back as it was read.
	const std::string file_path = FilterFilePath(settings_folder).toStdString();
	Put(out, QStringLiteral("saved filters.json: %1").arg(engine.saveFilters(file_path) ? QStringLiteral("yes") : QStringLiteral("no")));
	if (action == QLatin1String("retry")) {
		const uint64_t id = IdOf(engine, kCrashName);
		Put(out, QStringLiteral("retrying %1").arg(QLatin1String(kCrashName)));
		const bool ok = id && engine.retryFilter(id);
		Put(out, QStringLiteral("retry: %1").arg(ok ? QStringLiteral("yes") : QStringLiteral("no")));
		if (ok) {
			// What the window does after a Try Again that worked: the item leaves [filters] crashed, both files are saved.
			std::vector<std::string> crashed;
			for (const QString &item : settings.filters.crashed)
				crashed.push_back(item.toStdString());
			settings.filters.crashed.clear();
			for (const std::string &item : yavcu::WithoutCrashedFilter(crashed, yavcu::FilterKind::Video, kCrashName))
				settings.filters.crashed.append(QString::fromStdString(item));
			yavcu::SaveSettings(ini, settings);
			engine.saveFilters(file_path);
		}
		PutRows(out, engine, QStringLiteral("after"));
	} else if (action == QLatin1String("change-crash")) {
		const uint64_t id = IdOf(engine, kCrashName);
		// First a change that returns, saved as the window saves it: after the crashing change below, filters.json must
		// still hold these settings, the last ones the filter took.
		const bool changed = id && engine.changeFilterSettings(id, "{\"crash\":false,\"x\":1}");
		const bool saved = changed && engine.saveFilters(file_path);
		Put(out, QStringLiteral("harmless change (crash false, x 1): %1")
				 .arg(saved ? QStringLiteral("applied and saved") : QStringLiteral("failed")));
		Put(out, QStringLiteral("changing %1").arg(QLatin1String(kCrashName)));
		if (id)
			engine.changeFilterSettings(id, "{\"crash\":true}");
		Put(out, QStringLiteral("change returned"));
	}
	Put(out, QStringLiteral("end"));
	out.close();
	engine.stop();
	return 0;
}

namespace {

ChildRun RunChild(const QString &settings_folder, const QString &plugin_folder, const QString &action)
{
	const QString out = QDir(settings_folder).filePath(QStringLiteral("child.txt"));
	return check::RunChild({QStringLiteral("--filter-child"), settings_folder, plugin_folder, out, action}, out);
}

// The state a "row" (or "after") line gives the video filter of that name; "(not listed)" without one.
QString StateIn(const ChildRun &run, const QString &name, const QString &prefix = QStringLiteral("row"))
{
	for (const QString &line : run.lines) {
		const QStringList fields = line.split(QLatin1Char('\t'));
		if (fields.size() == 4 && fields[0] == prefix && fields[1] == QStringLiteral("video") && fields[2] == name)
			return fields[3];
	}
	return QStringLiteral("(not listed)");
}

QStringList NoticesIn(const ChildRun &run)
{
	QStringList notices;
	for (const QString &line : run.lines)
		if (line.startsWith(QStringLiteral("notice: ")))
			notices << line.mid(8);
	return notices;
}

bool ReadMarker(const QString &settings_folder, yavcu::FilterMarker *marker)
{
	QFile file(FilterMarkerPath(settings_folder));
	return file.open(QIODevice::ReadOnly) && yavcu::ParseFilterMarker(file.readAll().toStdString(), marker);
}

QByteArray ReadAll(const QString &path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool WriteAll(const QString &path, const QByteArray &bytes)
{
	QFile file(path);
	return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

// The three filters, in OBS's format: the keys obs_load_source reads; the others take their defaults.
QByteArray InitialFilters()
{
	return QByteArray(R"({
    "filters": [
        {"id": "color_filter", "versioned_id": "color_filter_v2", "name": "Color Correction", "enabled": true,
         "settings": {"gamma": 0.5}, "private_settings": {"yavcu_kind": "video"}},
        {"id": "yavcu_test_crash_filter", "versioned_id": "yavcu_test_crash_filter", "name": "Crash Test", "enabled": true,
         "settings": {"crash": true}, "private_settings": {"yavcu_kind": "video"}},
        {"id": "sharpness_filter", "versioned_id": "sharpness_filter_v2", "name": "Sharpen", "enabled": true,
         "settings": {}, "private_settings": {"yavcu_kind": "video"}}
    ]
}
)");
}

// The entry of that name in a filters.json text; empty when there is none.
QJsonObject EntryIn(const QByteArray &text, const char *name)
{
	const QJsonArray filters = QJsonDocument::fromJson(text).object().value(QStringLiteral("filters")).toArray();
	for (const QJsonValue &value : filters) {
		const QJsonObject entry = value.toObject();
		if (entry.value(QStringLiteral("name")).toString() == QLatin1String(name))
			return entry;
	}
	return QJsonObject();
}

// Whether the entry is one libobs's obs_save_source wrote (the check's own text has neither key).
bool SavedByLibobs(const QJsonObject &entry)
{
	return entry.contains(QStringLiteral("prev_ver")) && entry.contains(QStringLiteral("uuid"));
}

bool SetCrashSetting(const QString &path, bool crash)
{
	QJsonObject root = QJsonDocument::fromJson(ReadAll(path)).object();
	QJsonArray filters = root.value(QStringLiteral("filters")).toArray();
	bool found = false;
	for (qsizetype i = 0; i < filters.size(); ++i) {
		QJsonObject entry = filters[i].toObject();
		if (entry.value(QStringLiteral("name")).toString() != QLatin1String(kCrashName))
			continue;
		QJsonObject settings = entry.value(QStringLiteral("settings")).toObject();
		settings.insert(QStringLiteral("crash"), crash);
		entry.insert(QStringLiteral("settings"), settings);
		filters[i] = entry;
		found = true;
	}
	root.insert(QStringLiteral("filters"), filters);
	return found && WriteAll(path, QJsonDocument(root).toJson());
}

} // namespace

int RunFilterCheck(const QString &report_path, const QString &plugin_folder)
{
	if (!check::Open(report_path))
		return 1;
	Line(QStringLiteral("test plugins: %1").arg(QDir::toNativeSeparators(plugin_folder)));
	const bool built = QFileInfo::exists(QDir(plugin_folder).filePath(QStringLiteral("yavcu-test-ok/bin/64bit/yavcu-test-ok.dll")));
	Check(built, "the test plugin yavcu-test-ok (with the crash filter) is built");
	QTemporaryDir temp;
	Check(temp.isValid(), "a temporary settings folder");
	if (!built || !temp.isValid())
		return check::Finish();
	const QString folder = temp.path();
	const QString ini = QDir(folder).filePath(QStringLiteral("yavcu.ini"));
	const QString file = FilterFilePath(folder);
	const QString held = QStringLiteral("video:Crash Test");
	const QString crash_name = QLatin1String(kCrashName);
	Check(WriteAll(file, InitialFilters()), "filters.json holds Color Correction, the crash filter (crash true) and Sharpen");
	const QJsonObject initial_crash = EntryIn(ReadAll(file), kCrashName);
	const QString set_up_notice = QString::fromStdString(yavcu::FilterCrashNoticeText(
		{yavcu::FilterStep::SetUp, yavcu::FilterKind::Video, kCrashName, "yavcu_test_crash_filter"}, std::string()));
	const QString change_notice = QString::fromStdString(yavcu::FilterCrashNoticeText(
		{yavcu::FilterStep::Change, yavcu::FilterKind::Video, kCrashName, "yavcu_test_crash_filter"}, std::string()));
	yavcu::FilterMarker marker;

	// Run 1: Color Correction is set up, then the crash filter's create ends the process.
	const ChildRun first = RunChild(folder, plugin_folder, QStringLiteral("start"));
	PrintChild(first, QStringLiteral("run 1"));
	Check(first.finished && first.code == 3, "run 1 ended inside the crash filter's set-up (exit code 3)");
	Check(ReadMarker(folder, &marker) && marker.step == yavcu::FilterStep::SetUp && marker.kind == yavcu::FilterKind::Video &&
		      marker.name == kCrashName && marker.type_id == "yavcu_test_crash_filter",
	      "run 1 left filter_loading.txt naming the crash filter and the step set up");

	// Run 2: the marker is taken, the crash filter is held back, the other two are set up.
	const ChildRun second = RunChild(folder, plugin_folder, QStringLiteral("start"));
	PrintChild(second, QStringLiteral("run 2"));
	Check(second.finished && second.code == 0, "run 2 started and ended normally");
	Check(second.lines.contains(QStringLiteral("marker taken: set up|video|Crash Test|yavcu_test_crash_filter")),
	      "run 2 took the marker");
	Check(StateIn(second, crash_name) == QStringLiteral("held back") &&
		      StateIn(second, QStringLiteral("Color Correction")) == QStringLiteral("ready") &&
		      StateIn(second, QStringLiteral("Sharpen")) == QStringLiteral("ready"),
	      "run 2 holds the crash filter back and sets up Color Correction and Sharpen");
	Check(NoticesIn(second) == QStringList({set_up_notice}), "run 2 has the set-up notice, once");
	Check(!QFileInfo::exists(FilterMarkerPath(folder)), "run 2 left no filter_loading.txt");
	const QByteArray after_second = ReadAll(file);
	Check(second.lines.contains(QStringLiteral("saved filters.json: yes")) &&
		      SavedByLibobs(EntryIn(after_second, "Color Correction")),
	      "run 2 saved filters.json (Color Correction's entry is now what libobs saves)");
	Check(!initial_crash.isEmpty() && EntryIn(after_second, kCrashName) == initial_crash,
	      "run 2 wrote the held-back crash filter's entry back unchanged");
	yavcu::Settings saved;
	yavcu::LoadSettings(ini, &saved);
	Check(saved.filters.crashed == QStringList({held}), "yavcu.ini holds [filters] crashed=video:Crash Test");

	// Run 3: Try Again with crash still true: set up again under the guard, and the process ends again.
	const ChildRun third = RunChild(folder, plugin_folder, QStringLiteral("retry"));
	PrintChild(third, QStringLiteral("run 3"));
	Check(third.finished && third.code == 3 && third.lines.contains(QStringLiteral("retrying Crash Test")) &&
		      !third.lines.contains(QStringLiteral("retry: yes")),
	      "run 3: Try Again set the crash filter up again and the program ended inside it");
	Check(ReadMarker(folder, &marker) && marker.step == yavcu::FilterStep::SetUp && marker.name == kCrashName,
	      "run 3 left the marker of the step set up");

	// Run 4: held back again.
	const ChildRun fourth = RunChild(folder, plugin_folder, QStringLiteral("start"));
	PrintChild(fourth, QStringLiteral("run 4"));
	yavcu::LoadSettings(ini, &saved);
	Check(fourth.finished && fourth.code == 0 && StateIn(fourth, crash_name) == QStringLiteral("held back") &&
		      saved.filters.crashed == QStringList({held}),
	      "run 4 holds it back again, with one crashed item");
	Check(fourth.lines.contains(QStringLiteral("saved filters.json: yes")) && !initial_crash.isEmpty() &&
		      EntryIn(ReadAll(file), kCrashName) == initial_crash,
	      "run 4 saved filters.json with the held-back crash filter's entry unchanged");

	// Run 5: with crash false in the file, Try Again sets it up and clears [filters] crashed.
	Check(SetCrashSetting(file, false), "the crash filter's setting crash is set false in filters.json");
	const ChildRun fifth = RunChild(folder, plugin_folder, QStringLiteral("retry"));
	PrintChild(fifth, QStringLiteral("run 5"));
	yavcu::LoadSettings(ini, &saved);
	Check(fifth.finished && fifth.code == 0 && fifth.lines.contains(QStringLiteral("retry: yes")) &&
		      StateIn(fifth, crash_name, QStringLiteral("after")) == QStringLiteral("ready"),
	      "run 5: Try Again sets the crash filter up");
	Check(saved.filters.crashed.isEmpty(), "and [filters] crashed is empty again");
	Check(!QFileInfo::exists(FilterMarkerPath(folder)), "run 5 left no filter_loading.txt");

	// Run 6: a change that returns (crash false, x 1) and is saved, then a change that crashes (crash true): filters.json
	// keeps the settings of the first, the last ones the filter took.
	const ChildRun sixth = RunChild(folder, plugin_folder, QStringLiteral("change-crash"));
	PrintChild(sixth, QStringLiteral("run 6"));
	Check(sixth.lines.contains(QStringLiteral("harmless change (crash false, x 1): applied and saved")),
	      "run 6 applied and saved a change that returns (crash false, x 1)");
	Check(sixth.finished && sixth.code == 3 && sixth.lines.contains(QStringLiteral("changing Crash Test")) &&
		      !sixth.lines.contains(QStringLiteral("change returned")),
	      "run 6 then ended inside the crash filter's update");
	Check(ReadMarker(folder, &marker) && marker.step == yavcu::FilterStep::Change && marker.name == kCrashName,
	      "run 6 left the marker of the step change");
	const QJsonObject crash_settings = EntryIn(ReadAll(file), kCrashName).value(QStringLiteral("settings")).toObject();
	Check(crash_settings.value(QStringLiteral("crash")) == QJsonValue(false) && crash_settings.value(QStringLiteral("x")) == QJsonValue(1),
	      "filters.json still holds crash false and x 1, the settings saved before the crashing change");

	// Run 7: nothing is held back; the filter is set up again from filters.json (crash false).
	const ChildRun seventh = RunChild(folder, plugin_folder, QStringLiteral("start"));
	PrintChild(seventh, QStringLiteral("run 7"));
	yavcu::LoadSettings(ini, &saved);
	Check(seventh.finished && seventh.code == 0 &&
		      seventh.lines.contains(QStringLiteral("marker taken: change|video|Crash Test|yavcu_test_crash_filter")) &&
		      StateIn(seventh, crash_name) == QStringLiteral("ready") && saved.filters.crashed.isEmpty(),
	      "run 7 takes the change marker, holds nothing back and sets the crash filter up");
	Check(NoticesIn(seventh) == QStringList({change_notice}), "run 7 has the change notice, once");
	return check::Finish();
}
