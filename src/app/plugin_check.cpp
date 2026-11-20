// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/plugin_check.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <string>
#include "app/check_harness.h"
#include "app/plugin_start.h"
#include "core/plugin_list.h"
#include "core/settings.h"
#include "engine/engine.h"

using check::Check;
using check::Line;

int RunPluginChild(const QString &settings_folder, const QString &plugin_folder, const QString &rows_path)
{
	const QString ini = QDir(settings_folder).filePath(QStringLiteral("yavcu.ini"));
	yavcu::Settings settings;
	yavcu::LoadSettings(ini, &settings);
	QString marker_log;
	const QString taken = TakePluginCrashMarker(settings_folder, &settings, ini, &marker_log);
	const yavcu::PluginLoadOptions options = PluginOptions(settings_folder, settings, false, plugin_folder);

	QFile out(rows_path);
	if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return 4;
	yavcu::Engine engine;
	std::string error;
	if (!engine.start(QDir(settings_folder).filePath(QStringLiteral("yavcu.log")).toStdString(),
			  QDir(settings_folder).filePath(QStringLiteral("plugin_config")).toStdString(), &error, &options)) {
		out.write(QStringLiteral("engine error: %1\n").arg(QString::fromStdString(error)).toUtf8());
		return 5;
	}
	if (!marker_log.isEmpty())
		engine.log(marker_log.toStdString());
	QString text = QStringLiteral("marker taken: %1\n").arg(taken.isEmpty() ? QStringLiteral("(none)") : taken);
	for (const yavcu::PluginRow &row : engine.plugins()) {
		if (row.third_party())
			text += QStringLiteral("%1\t%2\n")
					.arg(QString::fromStdString(row.plugin.name), QString::fromStdString(yavcu::PluginStateText(row)));
	}
	text += QStringLiteral("filter yavcu_test_filter: %1\n")
			.arg(engine.hasSourceType("yavcu_test_filter") ? QStringLiteral("yes") : QStringLiteral("no"));
	out.write(text.toUtf8());
	out.close();
	engine.stop();
	return 0;
}

namespace {

struct ChildRun {
	bool started = false; // the child process started at all
	bool finished = false;
	int code = -1;
	QStringList lines; // the rows file's lines
};

ChildRun RunChild(const QString &settings_folder, const QString &plugin_folder)
{
	const QString rows = QDir(settings_folder).filePath(QStringLiteral("rows.txt"));
	QFile::remove(rows);
	QProcess child;
	child.start(QCoreApplication::applicationFilePath(),
		    {QStringLiteral("--plugin-child"), settings_folder, plugin_folder, rows});
	ChildRun run;
	run.started = child.waitForStarted(30000);
	run.finished = run.started && child.waitForFinished(60000);
	if (run.started && !run.finished) {
		child.kill();
		child.waitForFinished(5000);
	}
	run.code = child.exitCode();
	QFile file(rows);
	if (file.open(QIODevice::ReadOnly))
		run.lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	return run;
}

// The state the child listed for a plugin; "(not listed)" when it did not.
QString StateIn(const ChildRun &run, const QString &name)
{
	for (const QString &line : run.lines) {
		if (line.startsWith(name + QLatin1Char('\t')))
			return line.mid(name.size() + 1);
	}
	return QStringLiteral("(not listed)");
}

QString MarkerName(const QString &settings_folder)
{
	QFile file(PluginMarkerPath(settings_folder));
	if (!file.open(QIODevice::ReadOnly))
		return QString();
	return QString::fromStdString(yavcu::PluginMarkerName(file.readAll().toStdString()));
}

void Print(const ChildRun &run, const QString &label)
{
	const QString how = !run.started ? QStringLiteral("did not start")
					 : run.finished ? QStringLiteral("ended") : QStringLiteral("timed out");
	Line(QStringLiteral("%1: %2, exit code %3").arg(label, how).arg(run.code));
	for (const QString &line : run.lines)
		Line(QStringLiteral("  %1").arg(line));
}

} // namespace

int RunPluginCheck(const QString &report_path, const QString &plugin_folder)
{
	if (!check::Open(report_path))
		return 1;
	Line(QStringLiteral("test plugins: %1").arg(QDir::toNativeSeparators(plugin_folder)));
	const QStringList names = {QStringLiteral("yavcu-test-crash"), QStringLiteral("yavcu-test-fail"), QStringLiteral("yavcu-test-ok")};
	bool built = true;
	for (const QString &name : names)
		built = built && QFileInfo::exists(QDir(plugin_folder).filePath(name + QStringLiteral("/bin/64bit/") + name + QStringLiteral(".dll")));
	Check(built, "the three test plugins are built");
	QTemporaryDir temp;
	Check(temp.isValid(), "a temporary settings folder");
	if (!built || !temp.isValid())
		return check::Finish();
	const QString folder = temp.path();
	const QString ini = QDir(folder).filePath(QStringLiteral("yavcu.ini"));
	const QString marker = PluginMarkerPath(folder);
	const QString closed = QStringLiteral("closed the program while loading");

	// Run 1: yavcu-test-crash is loaded first (the names are sorted) and ends the process.
	const ChildRun first = RunChild(folder, plugin_folder);
	Print(first, QStringLiteral("run 1"));
	Check(first.finished && first.code == 3, "run 1 ended inside yavcu-test-crash (exit code 3)");
	Check(MarkerName(folder) == QStringLiteral("yavcu-test-crash"), "run 1 left plugin_loading.txt naming yavcu-test-crash");

	// Run 2: the marker is taken, the plugin is held back, the others load.
	const ChildRun second = RunChild(folder, plugin_folder);
	Print(second, QStringLiteral("run 2"));
	Check(second.finished && second.code == 0, "run 2 started and ended normally");
	Check(second.lines.contains(QStringLiteral("marker taken: yavcu-test-crash")), "run 2 took the marker of yavcu-test-crash");
	Check(StateIn(second, QStringLiteral("yavcu-test-crash")) == closed, "run 2 lists yavcu-test-crash as closed the program while loading");
	Check(StateIn(second, QStringLiteral("yavcu-test-fail")) == QStringLiteral("failed to load: its start-up failed"),
	      "run 2 lists yavcu-test-fail as failed to load: its start-up failed");
	Check(StateIn(second, QStringLiteral("yavcu-test-ok")) == QStringLiteral("loaded"), "run 2 lists yavcu-test-ok as loaded");
	Check(second.lines.contains(QStringLiteral("filter yavcu_test_filter: yes")), "run 2 has yavcu-test-ok's filter type");
	Check(!QFileInfo::exists(marker), "run 2 left no plugin_loading.txt");
	yavcu::Settings saved;
	yavcu::LoadSettings(ini, &saved);
	Check(saved.plugins.crashed == QStringList({QStringLiteral("yavcu-test-crash")}), "yavcu.ini holds [plugins] crashed=yavcu-test-crash");

	// Run 3: turned off.
	saved.plugins.off = QStringList({QStringLiteral("yavcu-test-ok")});
	Check(yavcu::SaveSettings(ini, saved), "[plugins] off=yavcu-test-ok written");
	const ChildRun third = RunChild(folder, plugin_folder);
	Print(third, QStringLiteral("run 3"));
	Check(third.finished && third.code == 0, "run 3 started and ended normally");
	Check(third.lines.contains(QStringLiteral("marker taken: (none)")), "run 3 found no marker");
	Check(StateIn(third, QStringLiteral("yavcu-test-ok")) == QStringLiteral("turned off"), "run 3 lists yavcu-test-ok as turned off");
	Check(third.lines.contains(QStringLiteral("filter yavcu_test_filter: no")), "run 3 does not have yavcu-test-ok's filter type");
	Check(StateIn(third, QStringLiteral("yavcu-test-crash")) == closed, "run 3 still holds yavcu-test-crash back");

	// Run 4: ticking both plugins in the dialog (its rule, applied to the lists as saved) tries the crashed one again and
	// turns the other on again, and the guard catches the crash again.
	std::vector<std::string> off;
	std::vector<std::string> crashed;
	for (const QString &name : saved.plugins.off)
		off.push_back(name.toStdString());
	for (const QString &name : saved.plugins.crashed)
		crashed.push_back(name.toStdString());
	yavcu::ApplyPluginTicks({{"yavcu-test-crash", true}, {"yavcu-test-ok", true}}, &off, &crashed);
	saved.plugins.off.clear();
	saved.plugins.crashed.clear();
	for (const std::string &name : off)
		saved.plugins.off.append(QString::fromStdString(name));
	for (const std::string &name : crashed)
		saved.plugins.crashed.append(QString::fromStdString(name));
	Check(saved.plugins.off.isEmpty() && saved.plugins.crashed.isEmpty() && yavcu::SaveSettings(ini, saved),
	      "ticking yavcu-test-crash and yavcu-test-ok clears both [plugins] lists");
	const ChildRun fourth = RunChild(folder, plugin_folder);
	Print(fourth, QStringLiteral("run 4"));
	Check(fourth.finished && fourth.code == 3, "run 4 tried yavcu-test-crash again and ended inside it");
	Check(MarkerName(folder) == QStringLiteral("yavcu-test-crash"), "run 4 left plugin_loading.txt naming yavcu-test-crash");
	const ChildRun fifth = RunChild(folder, plugin_folder);
	Print(fifth, QStringLiteral("run 5"));
	Check(fifth.finished && fifth.code == 0 && StateIn(fifth, QStringLiteral("yavcu-test-crash")) == closed,
	      "run 5 holds yavcu-test-crash back again");
	Check(StateIn(fifth, QStringLiteral("yavcu-test-ok")) == QStringLiteral("loaded"),
	      "run 5 loads yavcu-test-ok again (it was turned off, then ticked)");
	return check::Finish();
}
