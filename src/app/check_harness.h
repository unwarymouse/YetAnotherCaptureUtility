// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QRect>
#include <QString>
#include <QStringList>
#include "core/frame_message.h"

class MainWindow;
class ForegroundWatch;

// The report harness the window checks share (the UI check, the live check, the first-run check):
// one report file, one line per step, PASS/FAIL checks, the RESULT line, and the recorder that keeps
// the window's screen reader announcements from the platform.
namespace check {

bool Open(const QString &report_path); // false: the file could not be opened (said on stderr)
void Line(const QString &text);        // to stdout and the report
void Check(bool ok, const QString &what);
int Finish(); // writes RESULT, closes the report, stops recording; returns the exit code

void RunFor(int ms); // runs the event loop for ms

QString RectText(const QRect &r); // "WxH at (x,y)"
QString YesNo(bool value);

// Records announcements instead of passing them to the platform, so a check does not talk over the
// owner's screen reader. Started by Open, stopped by Finish.
QStringList &Announcements();

// "loss<label>: N handed off, N presented, N dropped by the output, N skipped, N late, N upstream gaps"
QString LossLine(const QString &label, quint64 handed_off, quint64 presented, quint64 output_dropped,
		 const yavcu::IFrameSource::SourceLoss &loss);

// The line about the watch's activations and the check that there were none.
void CheckForeground(const ForegroundWatch &watch);

// Captures the next presented frame of the window, saves it as png_path, prints its size and the
// mean brightness of the picture area, and checks that the capture worked and the picture area is
// not one colour. `label` starts the line ("run 1: " or empty).
void CheckPresentedPicture(MainWindow &window, const QString &png_path, const QString &label);

} // namespace check
