// SPDX-License-Identifier: GPL-2.0-or-later
// Live check, --record <encoder> (plan 27): the measuring period recorded with OBS's encoder. Decision 10: the file is judged for
// its frames (the capture's rate times the seconds, within 5 %); the live view's own figures are judged as usual by the sections
// around it. The file's flash and beep (the sync test's) are compared by the owner, by ear and eye, not by the check.
#include <windows.h>
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/clock.h"
#include "engine/engine.h"
#include "engine/ffprobe.h"
#include "ui/main_window.h"

using check::Check;
using check::Line;
using namespace yavcu;

namespace {

// The folder of yavcu.exe (the program's), without a trailing backslash.
std::wstring ProgramFolder()
{
	wchar_t exe[MAX_PATH];
	const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe, length);
	const size_t slash = dir.find_last_of(L'\\');
	return slash == std::wstring::npos ? std::wstring() : dir.substr(0, slash);
}

QString FileName(const std::string &path)
{
	return QFileInfo(QString::fromStdString(path)).fileName();
}

} // namespace

namespace uicheck {

LiveRecording::~LiveRecording()
{
	if (engine_.recording())
		engine_.stopRecording();
	if (!folder_.empty())
		QDir(QString::fromStdString(folder_)).removeRecursively();
}

void LiveRecording::start(MainWindow &window, RecordEncoder encoder)
{
	encoder_ = encoder;
	// The live window shows boxes: its recording boxes (a refusal, a failed end) go to noticesForCheck() instead, so none opens and
	// takes the focus; finish() prints them and fails the judged line.
	window_ = &window;
	window.divertRecordBoxesForCheck(true);
	// The check's own folder in %TEMP%; what an earlier run left in it is removed first.
	const QString folder = QDir::toNativeSeparators(QDir(QDir::tempPath()).filePath(QStringLiteral("yavcu-live-record")));
	QDir(folder).removeRecursively();
	QDir().mkpath(folder);
	folder_ = folder.toStdString();

	RecordJob job;
	job.path = QDir::toNativeSeparators(QDir(folder).filePath(QStringLiteral("live-record.mkv"))).toStdString();
	job.format = RecordFormat::Mkv;
	job.encoder = encoder;
	job.quality = RecordQuality::High;
	rate_ = window.recordSourceRateForCheck();
	job.source_rate = rate_;
	path_ = job.path;
	const uint64_t before_ns = NowNs();
	refused_ = engine_.startRecording(job);
	start_ms_ = (double)(NowNs() - before_ns) / 1e6;
	start_ns_ = NowNs();
	started_ = refused_.empty();
	if (started_) {
		uint32_t num = 0, den = 0;
		int format = 0;
		if (engine_.canvasInfoForCheck(&num, &den, &format)) {
			canvas_num_ = num;
			canvas_den_ = den;
		}
		Line(QStringLiteral("record: started %1 with %2 (%3), the capture's rate %4/%5, in %6 ms")
			     .arg(FileName(path_), QString::fromLatin1(RecordEncoderText(encoder)), QString::fromLatin1(RecordEncoderId(encoder)))
			     .arg(rate_.num)
			     .arg(rate_.den)
			     .arg(start_ms_, 0, 'f', 0));
	} else {
		Line(QStringLiteral("record: %1 refused to start: %2").arg(QString::fromLatin1(RecordEncoderId(encoder)), QString::fromStdString(refused_)));
	}
}

void LiveRecording::finish(bool sync_test)
{
	if (finished_)
		return;
	finished_ = true;
	const char *judged = "the recording has the capture's rate \xC3\x97 the period's seconds frames (within 5 %)";
	if (!started_) {
		Check(false, QString::fromUtf8(judged));
		return;
	}
	const bool still_running = engine_.recording();
	const double ran_s = (double)(NowNs() - start_ns_) / 1e9;
	const uint64_t stop_before_ns = NowNs();
	engine_.stopRecording(); // nothing when libobs or the engine ended it already
	const double stop_ms = (double)(NowNs() - stop_before_ns) / 1e6;

	const QString name = FileName(path_);
	const qint64 bytes = QFileInfo(QString::fromStdString(path_)).size();
	const std::wstring ffprobe = FindFfprobe(ProgramFolder());
	std::vector<ProbeStream> rows;
	if (!ffprobe.empty())
		rows = ProbeFile(ffprobe, path_, [](const std::string &text) { Line(QStringLiteral("record: %1").arg(QString::fromStdString(text))); });
	const ProbeStream *video = nullptr;
	int audio_streams = 0;
	for (const ProbeStream &r : rows) {
		if (r.type == "video" && !video)
			video = &r;
		if (r.type == "audio")
			++audio_streams;
	}
	const double rate = rate_.num ? (double)rate_.num / (double)std::max<uint32_t>(rate_.den, 1) : 60.0;
	// The frames are judged against the time the recording really ran, with and without the sync tests.
	const double seconds = ran_s;
	const double expected = rate * seconds;

	if (ffprobe.empty()) {
		Line(QStringLiteral("record: %1 %2 bytes, encoder %3: not probed, ffprobe was not found (obs-studio\\.deps\\obs-deps-*-x64\\bin\\"
				    "ffprobe.exe, looked for in the program's folder and above it)")
			     .arg(name)
			     .arg(bytes)
			     .arg(QString::fromLatin1(RecordEncoderId(encoder_))));
	} else if (!video) {
		Line(QStringLiteral("record: %1 %2 bytes, encoder %3: ffprobe found no video stream in the file")
			     .arg(name)
			     .arg(bytes)
			     .arg(QString::fromLatin1(RecordEncoderId(encoder_))));
	} else {
		const RecordCanvas canvas = RecordCanvasFor(rate_, false);
		Line(QStringLiteral("record: %1 %2 frames %3 bytes, encoder %4, canvas %5/%6 fps divisor %7")
			     .arg(name)
			     .arg(video->frames)
			     .arg(bytes)
			     .arg(QString::fromLatin1(RecordEncoderId(encoder_)))
			     .arg(canvas_num_)
			     .arg(canvas_den_)
			     .arg(canvas.divisor));
		Line(QStringLiteral("record: %1x%2 %3, %4 audio stream(s), the recording ran %5 s and stopped in %6 ms%7")
			     .arg(video->width)
			     .arg(video->height)
			     .arg(QString::fromStdString(video->codec))
			     .arg(audio_streams)
			     .arg(ran_s, 0, 'f', 1)
			     .arg(stop_ms, 0, 'f', 0)
			     .arg(still_running ? QString() : QStringLiteral(" (it had ended before the check stopped it)")));
	}
	if (video)
		Line(QStringLiteral("record: expected %1 frames (%2 fps x %3 s%4), the file has %5")
			     .arg(expected, 0, 'f', 1)
			     .arg(rate, 0, 'f', 3)
			     .arg(seconds, 0, 'f', 1)
			     .arg(sync_test ? QStringLiteral(", the time the recording ran: it went through the sync tests")
					    : QStringLiteral(", the time the recording ran"))
			     .arg(video->frames));
	if (sync_test)
		Line(QStringLiteral("record: with --sync-test the recording ran through the sync tests; the check does not compare the file's flash "
				    "and beep (that is the owner's step, by ear and eye); only its frame count is judged"));
	// A box the window would have shown for the recording (a failed end) was kept: it is printed, and the judged line fails.
	const QStringList boxes = window_ ? window_->noticesForCheck() : QStringList();
	for (const QString &box : boxes)
		Line(QStringLiteral("record: a box was not shown: %1").arg(box));
	Check(video && boxes.isEmpty() && std::abs((double)video->frames - expected) <= expected * 0.05, QString::fromUtf8(judged));

	// The file is deleted after ffprobe has read it.
	QFile::remove(QString::fromStdString(path_));
	QDir(QString::fromStdString(folder_)).removeRecursively();
	folder_.clear();
}

} // namespace uicheck
