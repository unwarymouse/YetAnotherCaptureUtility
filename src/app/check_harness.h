// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QRect>
#include <QString>
#include <QStringList>
#include <string>
#include <vector>
#include "core/check_rules.h"
#include "core/frame_message.h"
#include "core/frame_stats.h"

class MainWindow;
class ForegroundWatch;
namespace yavcu {
class ForegroundGuard;
}
class QWidget;

// The report harness the checks share (the UI check, the live check, the first-run check, the plugin and filter checks):
// one report file, one line per step, PASS/FAIL checks, the RESULT line, and the counter of
// announcement events, which keeps them from the platform.
namespace check {

bool Open(const QString &report_path); // false: the file could not be opened (said on stderr)
void Line(const QString &text);        // to stdout and the report
void Check(bool ok, const QString &what);
int Finish(); // writes RESULT, closes the report, stops recording; returns the exit code

void RunFor(int ms); // runs the event loop for ms

QString RectText(const QRect &r); // "WxH at (x,y)"
QString YesNo(bool value);

// The number of QAccessible::Announcement events seen since Open. Between Open and Finish every
// accessibility announcement event is counted and not passed on to the platform, so one that slipped
// through is counted, not spoken; other events are passed on unchanged.
int AnnouncementEvents();

// "loss<label>: N handed off, N presented, N dropped by the output, N skipped, N late, N upstream gaps"
QString LossLine(const QString &label, quint64 handed_off, quint64 presented, quint64 output_dropped,
		 const yavcu::IFrameSource::SourceLoss &loss);

// "display: N presents timed on the screen, N missed, interval M ms, jitter J ms, pickup to screen D ms, N waits timed out":
// the display figures of a snapshot (OutputStage::setDisplayTiming).
QString DisplayLine(const yavcu::StatsSnapshot &stats);

// The line about the watch's activations and the check that there were none.
void CheckForeground(const ForegroundWatch &watch);
// Ends the foreground guard of a check that build.bat runs and writes its line and its check ("no window of the check became the
// foreground window").
void CheckForegroundGuard(yavcu::ForegroundGuard &guard);
// The guard Finish() ends and reports before the RESULT line (the ui, plugin and filter checks); null for none (the live and
// first-run checks). Finish() forgets it.
void UseForegroundGuard(yavcu::ForegroundGuard *guard);

// Captures the next presented frame of the window, saves it as png_path, prints its size and the
// mean brightness of the picture area, and checks that the capture worked and the picture area is
// not one colour. `label` starts the line ("run 1: " or empty).
void CheckPresentedPicture(MainWindow &window, const QString &png_path, const QString &label);
// Captures the next presented frame and checks only that it has the picture widget's size in pixels.
void CheckPictureSize(MainWindow &window, const QString &label);

// A child run of this program (the plugin and filter checks): whether it started and ended, its exit code and the lines
// of the file it wrote.
struct ChildRun {
	bool started = false; // the child process started at all
	bool finished = false;
	int code = -1;
	QStringList lines; // the out file's lines
};
// Runs this program with `arguments` (the child mode and its arguments, out_path among them), waits up to 30 s for it to
// start and 60 s for it to end (killed after that), and reads the lines of out_path, which is removed first.
ChildRun RunChild(const QStringList &arguments, const QString &out_path);
// "<label>: ended, exit code N" (or "did not start", "timed out"), then the child's lines, indented.
void PrintChild(const ChildRun &run, const QString &label);

// Writes a rule's lines (core/check_rules.h): plain lines as lines, verdicts as checks.
void Report(const std::vector<yavcu::RuleLine> &lines);
// The name of the monitor the window is on (" (primary)" appended for the primary one) and its
// refresh rate in Hz.
void MonitorOf(const QWidget &window, std::string *name, double *refresh_hz);

} // namespace check
