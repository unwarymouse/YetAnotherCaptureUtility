// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/settings.h"
#include "core/crop.h"
#include "core/filter_rules.h"
#include "core/adaptive.h"
#include "core/frame_limit.h"
#include "core/renderer.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

namespace yavcu {

// ---- INI -------------------------------------------------------------------------------------------

// [plugins] off and crashed: a plugin's name is its folder name, so a comma or a percent sign in it is encoded as in the filter
// names (EncodeFilterName), and the list keeps its comma-separated form.
static QString PluginNamesText(const QStringList &names)
{
	QStringList encoded;
	for (const QString &name : names)
		encoded.append(QString::fromStdString(EncodeFilterName(name.toStdString())));
	return encoded.join(QLatin1Char(','));
}

static QStringList DecodedPluginNames(const QStringList &items)
{
	QStringList out;
	for (const QString &item : items)
		out.append(QString::fromStdString(DecodeFilterName(item.toStdString())));
	return out;
}

static QString OneLine(QString text)
{
	text.replace(QLatin1Char('\r'), QLatin1Char(' '));
	text.replace(QLatin1Char('\n'), QLatin1Char(' '));
	return text.trimmed();
}

QByteArray SettingsText(const Settings &s)
{
	QString out = QStringLiteral("; Yet Another Video Capture Utility settings.\n"
				     "; Edit only while the program is closed: it rewrites this file.\n"
				     "; [capture] kind: card, window, display or game (File > Capture Source...). window_title, window_class, window_exe: the window "
				     "to capture. display: 1 to 9. cursor, window_sound, window_sound_notice_shown: true or false. display_sound_window: "
				     "the program whose sound goes with a display, as title:class:exe. game_mode: any (any fullscreen game) or window (the "
				     "window above). game_anticheat: true or false. deinterlace (Video > Deinterlacing, capture devices only): off, discard, retro, "
				     "blend, blend_2x, linear, linear_2x, yadif or yadif_2x. deinterlace_field_order: top or bottom. "
				     "deinterlace_notice_shown: true or false.\n"
				     "; [view] keep_aspect, advanced_status_bar, always_on_top, show_status_bar, dark_mode, record_notice_shown, on_top_click_notice_shown: "
				     "true or false. window_geometry: the window's place.\n"
				     "; [display] preferred: 0 = automatic, 1 = display 1 (primary), 2 = display 2.\n"
				     "; [framegen] mode: off, auto, always (x2 frame generation), x3 or x4 (3 or 4 times the game's rate, at "
				     "most the monitor's refresh rate), adaptive (to the target frame rate) or driver (real frames in "
				     "fullscreen with VSync off, for AMD Fluid Motion Frames). target_fps (adaptive only): 0 "
				     "(the monitor's refresh rate) or 30 to 240. vsync_notice_shown, adaptive_notice_shown, "
				     "driver_notice_shown: true or false. flow_scale (the program's own generator: adaptive, x3 and x4): 100, 50 or 25. performance: true or false.\n"
				     "; [video] vsync: true or false. renderer: d3d10, d3d11 or d3d12 (Video > Renderer). gpu: the preferred GPU's name as Video > Preferred GPU writes it; empty: Automatic, the first GPU; used from the next start. frame_rate_limit: 0 (off) or 1 to 240 frames a second; frame generation is off while it is set. crop_top, crop_bottom, crop_left, crop_right: pixels trimmed from each edge, 0 to 8192.\n"
				     "; [video] scaling: bilinear, nearest, integer, sharp_bilinear, lanczos, bilinear_cas, fsr1, nis, sgsr, anime4k or xbr. "
				     "scale_mode: fit or custom. scale_percent: 25 to 800. limit_framegen_off_notice_shown, "
				     "framegen_limit_off_notice_shown: true or false.\n"
				     "; [scaling] sharpness_bilinear_cas, sharpness_fsr1, sharpness_nis, sharpness_sgsr: 0 to 100. fallback_notice_shown: true or false.\n"
				     "; [keys] screenshot_raw, screenshot_processed, screenshot_both, sync_test, video_filters, audio_filters, record: the key of "
				     "each screenshot action, of Audio > Sync Test, of Video > Filters Enabled and Audio > Filters Enabled and of File > Start Recording, in Qt's "
				     "text such as F11 or Ctrl+Shift+F5; empty = no key.\n"
				     "; [preview] open, initialized, fullscreen: true or false. window_geometry: the window's place. framegen_mode, target_fps, flow_scale, performance, vsync, frame_rate_limit, scaling, scale_mode, scale_percent, sharpness_bilinear_cas, sharpness_fsr1, sharpness_nis, sharpness_sgsr: the preview's own video settings, with the values of the main window's keys of the same names.\n"
				     "; [plugins] off, crashed: comma-separated plugin names that are turned off (Help > Plugins...) and that closed the program while loading; neither is loaded.\n"
				     "; [filters] video_window_geometry, audio_window_geometry: the places of Video > Filters... and Audio > Filters.... crashed: comma-separated video:<name> and audio:<name> of filters that closed the program while they were set up; they are not used until Try Again in their window.\n"
				     "; [reshade] last_folder: the Shaders folder last used in a ReShade effect filter (Video > Filters...); the default of a new one.\n"
				     "; [record] folder: where File > Start Recording writes; empty: the Videos folder. format: mkv, mp4 or hybrid_mp4. encoder: x264, x264_lowcpu, amd, amd_hevc, amd_av1, nvenc, nvenc_hevc, nvenc_av1, qsv or qsv_av1. quality: high, indistinguishable, lossless or advanced. advanced_<encoder>: that encoder's Advanced settings as JSON.\n"
				     "; [profiles] current: the profile in use (File > Profile), the name of a folder in the profiles folder beside this file; empty: none. A profile holds every key but this PC's own: the window positions, the *_notice_shown keys, [preview] initialized, [plugins] off and crashed, [filters] crashed, [reshade] last_folder and [profiles].\n");
	auto section = [&out](const char *name) { out += QStringLiteral("\n[%1]\n").arg(QLatin1String(name)); };
	auto put = [&out](const char *key, const QString &value) {
		out += QStringLiteral("%1=%2\n").arg(QLatin1String(key), OneLine(value));
	};
	auto yes = [](bool b) { return b ? QStringLiteral("true") : QStringLiteral("false"); };

	section("capture");
	put("device_id", s.device_id);
	put("device_name", s.device_name);
	put("resolution", s.resolution);
	put("frame_interval", QString::number(s.frame_interval));
	put("video_format", QString::number(s.video_format));
	put("use_custom_audio", yes(s.use_custom_audio));
	put("audio_device_id", s.audio_device_id);
	put("kind", QString::fromLatin1(CaptureKindIniValue(s.capture_kind)));
	put("window_title", s.window_title);
	put("window_class", s.window_class);
	put("window_exe", s.window_exe);
	put("display", QString::number(s.capture_display));
	put("cursor", yes(s.capture_cursor));
	put("window_sound", yes(s.window_sound));
	put("display_sound_window", s.display_sound_window);
	put("window_sound_notice_shown", yes(s.window_sound_notice_shown));
	put("game_mode", QString::fromLatin1(GameModeIniValue(s.game_mode)));
	put("game_anticheat", yes(s.game_anticheat));
	put("deinterlace", QString::fromLatin1(DeinterlaceIniValue(s.deinterlace)));
	put("deinterlace_field_order", QString::fromLatin1(FieldOrderIniValue(s.field_order)));
	put("deinterlace_notice_shown", yes(s.deinterlace_notice_shown));
	section("audio");
	put("monitor_id", s.monitor_id);
	put("monitor_name", s.monitor_name);
	put("volume_percent", QString::number(s.volume_percent));
	put("muted", yes(s.muted));
	put("sync_offset_ms", QString::number(s.audio_sync_offset_ms));
	section("view");
	put("keep_aspect", yes(s.keep_aspect));
	put("advanced_status_bar", yes(s.advanced_status_bar));
	put("always_on_top", yes(s.always_on_top));
	put("on_top_click_notice_shown", yes(s.on_top_click_notice_shown));
	put("record_notice_shown", yes(s.record_notice_shown));
	put("show_status_bar", yes(s.show_status_bar));
	put("dark_mode", yes(s.dark_mode));
	put("window_geometry", QString::fromLatin1(s.window_geometry.toBase64()));
	section("display");
	put("preferred", QString::number(s.preferred_display));
	section("framegen");
	put("mode", QString::fromLatin1(FrameGenModeName(s.framegen_mode)));
	put("vsync_notice_shown", yes(s.framegen_vsync_notice_shown));
	put("target_fps", QString::number(s.framegen_target_fps));
	put("adaptive_notice_shown", yes(s.framegen_adaptive_notice_shown));
	put("driver_notice_shown", yes(s.framegen_driver_notice_shown));
	put("flow_scale", QString::number(s.framegen_quality.flow_scale));
	put("performance", yes(s.framegen_quality.performance));
	section("video");
	put("vsync", yes(s.vsync));
	put("renderer", QString::fromLatin1(RendererIniValue(s.renderer)));
	put("gpu", s.gpu);
	put("frame_rate_limit", QString::number(s.frame_rate_limit));
	put("crop_top", QString::number(s.crop_top));
	put("crop_bottom", QString::number(s.crop_bottom));
	put("crop_left", QString::number(s.crop_left));
	put("crop_right", QString::number(s.crop_right));
	put("scaling", QString::fromLatin1(FilterInfo(s.scaling).ini_value));
	put("scale_mode", QString::fromLatin1(ScaleModeName(s.scale_mode)));
	put("scale_percent", QString::number(s.scale_percent));
	put("limit_framegen_off_notice_shown", yes(s.limit_framegen_off_notice_shown));
	put("framegen_limit_off_notice_shown", yes(s.framegen_limit_off_notice_shown));
	section("scaling");
	put("sharpness_bilinear_cas", QString::number(s.sharpness_bilinear_cas));
	put("sharpness_fsr1", QString::number(s.sharpness_fsr1));
	put("sharpness_nis", QString::number(s.sharpness_nis));
	put("sharpness_sgsr", QString::number(s.sharpness_sgsr));
	put("fallback_notice_shown", yes(s.scaling_fallback_notice_shown));
	section("keys");
	put("screenshot_raw", s.key_screenshot_raw);
	put("screenshot_processed", s.key_screenshot_processed);
	put("screenshot_both", s.key_screenshot_both);
	put("sync_test", s.key_sync_test);
	put("video_filters", s.key_video_filters);
	put("audio_filters", s.key_audio_filters);
	put("record", s.key_record);
	const PreviewSettings &p = s.preview;
	section("preview");
	put("open", yes(p.open));
	put("initialized", yes(p.initialized));
	put("window_geometry", QString::fromLatin1(p.window_geometry.toBase64()));
	put("fullscreen", yes(p.fullscreen));
	put("framegen_mode", QString::fromLatin1(FrameGenModeName(p.framegen_mode)));
	put("target_fps", QString::number(p.framegen_target_fps));
	put("flow_scale", QString::number(p.framegen_quality.flow_scale));
	put("performance", yes(p.framegen_quality.performance));
	put("vsync", yes(p.vsync));
	put("frame_rate_limit", QString::number(p.frame_rate_limit));
	put("scaling", QString::fromLatin1(FilterInfo(p.scaling).ini_value));
	put("scale_mode", QString::fromLatin1(ScaleModeName(p.scale_mode)));
	put("scale_percent", QString::number(p.scale_percent));
	put("sharpness_bilinear_cas", QString::number(p.sharpness_bilinear_cas));
	put("sharpness_fsr1", QString::number(p.sharpness_fsr1));
	put("sharpness_nis", QString::number(p.sharpness_nis));
	put("sharpness_sgsr", QString::number(p.sharpness_sgsr));
	section("plugins");
	put("off", PluginNamesText(s.plugins.off));
	put("crashed", PluginNamesText(s.plugins.crashed));
	section("filters");
	put("video_window_geometry", QString::fromLatin1(s.filters.video_window_geometry.toBase64()));
	put("audio_window_geometry", QString::fromLatin1(s.filters.audio_window_geometry.toBase64()));
	put("crashed", s.filters.crashed.join(QLatin1Char(',')));
	section("reshade");
	put("last_folder", s.reshade_last_folder);
	section("record");
	put("folder", s.record_folder);
	put("format", QString::fromLatin1(RecordFormatIniValue(s.record_format)));
	put("encoder", QString::fromLatin1(RecordEncoderIniValue(s.record_encoder)));
	put("quality", QString::fromLatin1(RecordQualityIniValue(s.record_quality)));
	for (RecordEncoder encoder : AllRecordEncoders()) {
		const QString key = QString::fromLatin1(RecordEncoderIniValue(encoder));
		const QString json = s.record_advanced.value(key);
		if (!json.isEmpty())
			put(("advanced_" + key.toStdString()).c_str(), json);
	}
	section("profiles");
	put("current", s.profile);
	return out.toUtf8();
}

bool KeepCopyOfSettingsFile(const QString &path)
{
	const QString copy = path + QStringLiteral(".bad");
	QFile::remove(copy);
	return QFile::copy(path, copy);
}

int SharpnessOf(const Settings &s, ScalingFilter filter)
{
	switch (filter) {
	case ScalingFilter::BilinearCas:
		return s.sharpness_bilinear_cas;
	case ScalingFilter::Fsr1:
		return s.sharpness_fsr1;
	case ScalingFilter::Nis:
		return s.sharpness_nis;
	case ScalingFilter::Sgsr:
		return s.sharpness_sgsr;
	default:
		return -1;
	}
}

void SetSharpness(Settings *s, ScalingFilter filter, int value)
{
	value = std::clamp(value, 0, 100);
	switch (filter) {
	case ScalingFilter::BilinearCas:
		s->sharpness_bilinear_cas = value;
		break;
	case ScalingFilter::Fsr1:
		s->sharpness_fsr1 = value;
		break;
	case ScalingFilter::Nis:
		s->sharpness_nis = value;
		break;
	case ScalingFilter::Sgsr:
		s->sharpness_sgsr = value;
		break;
	default:
		break;
	}
}

ScalingChoice ScalingChoiceOf(const Settings &s)
{
	ScalingChoice c;
	c.filter = s.scaling;
	c.mode = s.scale_mode;
	c.percent = s.scale_percent;
	c.sharpness = std::max(0, SharpnessOf(s, s.scaling));
	return c;
}

// The twelve video fields, once per direction between Settings and PreviewSettings.
static void VideoFieldsToPreview(const Settings &from, PreviewSettings *to)
{
	to->framegen_mode = from.framegen_mode;
	to->framegen_target_fps = from.framegen_target_fps;
	to->framegen_quality = from.framegen_quality;
	to->vsync = from.vsync;
	to->frame_rate_limit = from.frame_rate_limit;
	to->scaling = from.scaling;
	to->scale_mode = from.scale_mode;
	to->scale_percent = from.scale_percent;
	to->sharpness_bilinear_cas = from.sharpness_bilinear_cas;
	to->sharpness_fsr1 = from.sharpness_fsr1;
	to->sharpness_nis = from.sharpness_nis;
	to->sharpness_sgsr = from.sharpness_sgsr;
}

static void VideoFieldsFromPreview(const PreviewSettings &from, Settings *to)
{
	to->framegen_mode = from.framegen_mode;
	to->framegen_target_fps = from.framegen_target_fps;
	to->framegen_quality = from.framegen_quality;
	to->vsync = from.vsync;
	to->frame_rate_limit = from.frame_rate_limit;
	to->scaling = from.scaling;
	to->scale_mode = from.scale_mode;
	to->scale_percent = from.scale_percent;
	to->sharpness_bilinear_cas = from.sharpness_bilinear_cas;
	to->sharpness_fsr1 = from.sharpness_fsr1;
	to->sharpness_nis = from.sharpness_nis;
	to->sharpness_sgsr = from.sharpness_sgsr;
}

Settings PreviewView(const Settings &main)
{
	Settings view = main;
	VideoFieldsFromPreview(main.preview, &view);
	return view;
}

void StorePreviewVideo(Settings *main, const Settings &view)
{
	VideoFieldsToPreview(view, &main->preview);
}

void CopyMainVideoToPreview(Settings *main)
{
	VideoFieldsToPreview(*main, &main->preview);
	main->preview.initialized = true;
}

bool ChooseFrameRateLimit(Settings *s, int fps)
{
	fps = ValidFrameRateLimit(fps) ? fps : 0;
	const bool gen_turned_off = fps > 0 && s->framegen_mode != FrameGenMode::Off;
	s->frame_rate_limit = fps;
	if (gen_turned_off)
		s->framegen_mode = FrameGenMode::Off;
	return gen_turned_off;
}

bool ChooseFrameGenMode(Settings *s, FrameGenMode mode)
{
	const bool limit_turned_off = mode != FrameGenMode::Off && s->frame_rate_limit > 0;
	if (limit_turned_off)
		s->frame_rate_limit = 0;
	s->framegen_mode = mode;
	return limit_turned_off;
}

// "section.key" (both lower case) to the text after the first '='. A line that is not a comment, a
// section header or key=value is a warning. Keys under a broken section header are kept under the
// section "?", which nothing reads.
static QHash<QString, QString> ParseIni(const QByteArray &bytes, QStringList *warnings)
{
	QString text = QString::fromUtf8(bytes);
	if (text.startsWith(QChar(0xFEFF))) // the byte order mark Notepad adds
		text.remove(0, 1);
	QHash<QString, QString> values;
	QString section;
	int number = 0;
	for (const QString &raw : text.split(QLatin1Char('\n'))) {
		++number;
		const QString line = raw.trimmed(); // also removes a trailing \r
		if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('#')))
			continue;
		if (line.startsWith(QLatin1Char('['))) {
			if (line.endsWith(QLatin1Char(']'))) {
				section = line.mid(1, line.size() - 2).trimmed().toLower();
			} else {
				section = QStringLiteral("?");
				warnings->append(QStringLiteral("line %1: the section header \"%2\" has no ']'; the lines under it are ignored")
							 .arg(number)
							 .arg(line));
			}
			continue;
		}
		const qsizetype equals = line.indexOf(QLatin1Char('='));
		if (equals <= 0) {
			warnings->append(QStringLiteral("line %1: \"%2\" is not key=value; ignored").arg(number).arg(line));
			continue;
		}
		values.insert(section + QLatin1Char('.') + line.left(equals).trimmed().toLower(), line.mid(equals + 1).trimmed());
	}
	return values;
}

class Reader {
public:
	Reader(const QHash<QString, QString> &values, QStringList *warnings) : values_(values), warnings_(warnings) {}

	QString text(const QString &key, const QString &fallback) const { return values_.value(key, fallback); }

	bool flag(const QString &key, bool fallback) const
	{
		const auto it = values_.constFind(key);
		if (it == values_.constEnd())
			return fallback;
		const QString t = it->toLower();
		if (t == QLatin1String("true") || t == QLatin1String("1") || t == QLatin1String("yes") || t == QLatin1String("on"))
			return true;
		if (t == QLatin1String("false") || t == QLatin1String("0") || t == QLatin1String("no") || t == QLatin1String("off"))
			return false;
		warn(key, *it, QStringLiteral("true or false"));
		return fallback;
	}

	qint64 integer(const QString &key, qint64 fallback, qint64 min, qint64 max) const
	{
		const auto it = values_.constFind(key);
		if (it == values_.constEnd())
			return fallback;
		bool ok = false;
		const qint64 value = it->toLongLong(&ok);
		if (!ok || value < min || value > max) {
			warn(key, *it, QStringLiteral("a whole number from %1 to %2").arg(min).arg(max));
			return fallback;
		}
		return value;
	}

	// A comma-separated list: each item trimmed, empty items dropped.
	QStringList names(const QString &key) const
	{
		QStringList out;
		for (const QString &item : values_.value(key).split(QLatin1Char(','))) {
			const QString name = item.trimmed();
			if (!name.isEmpty())
				out.append(name);
		}
		return out;
	}

private:
	void warn(const QString &key, const QString &value, const QString &expected) const
	{
		warnings_->append(QStringLiteral("%1=%2: expected %3; the default is used").arg(key, value, expected));
	}
	const QHash<QString, QString> &values_;
	QStringList *warnings_;
};

static Settings FromIni(const QHash<QString, QString> &values, QStringList *warnings)
{
	const Reader r(values, warnings);
	Settings s;
	s.device_id = r.text(QStringLiteral("capture.device_id"), s.device_id);
	s.device_name = r.text(QStringLiteral("capture.device_name"), s.device_name);
	s.resolution = r.text(QStringLiteral("capture.resolution"), s.resolution);
	s.frame_interval = r.integer(QStringLiteral("capture.frame_interval"), s.frame_interval, 1, 1'000'000'000'000ll);
	s.video_format = (int)r.integer(QStringLiteral("capture.video_format"), s.video_format, 0, 1'000'000'000);
	s.use_custom_audio = r.flag(QStringLiteral("capture.use_custom_audio"), s.use_custom_audio);
	s.audio_device_id = r.text(QStringLiteral("capture.audio_device_id"), s.audio_device_id);
	const QString kind_text = r.text(QStringLiteral("capture.kind"), QString::fromLatin1(CaptureKindIniValue(s.capture_kind)));
	if (!ParseCaptureKind(kind_text.toStdString(), &s.capture_kind))
		warnings->append(QStringLiteral("capture.kind=%1: expected card, window, display or game; the default is used").arg(kind_text));
	s.window_title = r.text(QStringLiteral("capture.window_title"), s.window_title);
	s.window_class = r.text(QStringLiteral("capture.window_class"), s.window_class);
	s.window_exe = r.text(QStringLiteral("capture.window_exe"), s.window_exe);
	const QString display_text = r.text(QStringLiteral("capture.display"), QString::number(s.capture_display));
	// One digit from 1 to 9, as the dialog lists the displays (Display 1 to Display N) and saves the chosen one's number.
	if (display_text.size() == 1 && display_text[0] >= QLatin1Char('1') && display_text[0] <= QLatin1Char('9'))
		s.capture_display = display_text.toInt();
	else
		warnings->append(QStringLiteral("capture.display=%1: expected 1 to 9; the default is used").arg(display_text));
	s.capture_cursor = r.flag(QStringLiteral("capture.cursor"), s.capture_cursor);
	s.window_sound = r.flag(QStringLiteral("capture.window_sound"), s.window_sound);
	s.display_sound_window = r.text(QStringLiteral("capture.display_sound_window"), s.display_sound_window);
	s.window_sound_notice_shown = r.flag(QStringLiteral("capture.window_sound_notice_shown"), s.window_sound_notice_shown);
	const QString game_mode_text = r.text(QStringLiteral("capture.game_mode"), QString::fromLatin1(GameModeIniValue(s.game_mode)));
	if (!ParseGameMode(game_mode_text.toStdString(), &s.game_mode))
		warnings->append(QStringLiteral("capture.game_mode=%1: expected any or window; the default is used").arg(game_mode_text));
	s.game_anticheat = r.flag(QStringLiteral("capture.game_anticheat"), s.game_anticheat);
	const QString deinterlace_text =
		r.text(QStringLiteral("capture.deinterlace"), QString::fromLatin1(DeinterlaceIniValue(s.deinterlace)));
	if (!ParseDeinterlaceMode(deinterlace_text.toStdString(), &s.deinterlace))
		warnings->append(QStringLiteral("capture.deinterlace=%1: expected off, discard, retro, blend, blend_2x, linear, linear_2x, "
						"yadif or yadif_2x; the default is used")
					 .arg(deinterlace_text));
	const QString field_order_text =
		r.text(QStringLiteral("capture.deinterlace_field_order"), QString::fromLatin1(FieldOrderIniValue(s.field_order)));
	if (!ParseFieldOrder(field_order_text.toStdString(), &s.field_order))
		warnings->append(
			QStringLiteral("capture.deinterlace_field_order=%1: expected top or bottom; the default is used").arg(field_order_text));
	s.deinterlace_notice_shown = r.flag(QStringLiteral("capture.deinterlace_notice_shown"), s.deinterlace_notice_shown);

	s.monitor_id = r.text(QStringLiteral("audio.monitor_id"), s.monitor_id);
	s.monitor_name = r.text(QStringLiteral("audio.monitor_name"), s.monitor_name);
	s.volume_percent = (int)r.integer(QStringLiteral("audio.volume_percent"), s.volume_percent, 0, 100);
	s.muted = r.flag(QStringLiteral("audio.muted"), s.muted);
	s.audio_sync_offset_ms = (int)r.integer(QStringLiteral("audio.sync_offset_ms"), s.audio_sync_offset_ms, -1000, 1000);

	s.keep_aspect = r.flag(QStringLiteral("view.keep_aspect"), s.keep_aspect);
	s.advanced_status_bar = r.flag(QStringLiteral("view.advanced_status_bar"), s.advanced_status_bar);
	s.always_on_top = r.flag(QStringLiteral("view.always_on_top"), s.always_on_top);
	s.on_top_click_notice_shown = r.flag(QStringLiteral("view.on_top_click_notice_shown"), s.on_top_click_notice_shown);
	s.record_notice_shown = r.flag(QStringLiteral("view.record_notice_shown"), s.record_notice_shown);
	s.show_status_bar = r.flag(QStringLiteral("view.show_status_bar"), s.show_status_bar);
	s.dark_mode = r.flag(QStringLiteral("view.dark_mode"), s.dark_mode);
	s.window_geometry = QByteArray::fromBase64(r.text(QStringLiteral("view.window_geometry"), QString()).toLatin1());

	s.preferred_display = (int)r.integer(QStringLiteral("display.preferred"), s.preferred_display, 0, 2);

	const QString mode_text = r.text(QStringLiteral("framegen.mode"), QString::fromLatin1(FrameGenModeName(s.framegen_mode)));
	if (!ParseFrameGenMode(mode_text.toStdString(), &s.framegen_mode))
		warnings->append(QStringLiteral("framegen.mode=%1: expected off, auto, always, adaptive, x3, x4 or driver; the default is used").arg(mode_text));

	s.framegen_vsync_notice_shown = r.flag(QStringLiteral("framegen.vsync_notice_shown"), s.framegen_vsync_notice_shown);
	// 0 (the monitor's refresh rate) or 30 to 240; anything else reads as 0, and the warning names what is accepted.
	const QString target_text = r.text(QStringLiteral("framegen.target_fps"), QString::number(s.framegen_target_fps));
	bool target_ok = false;
	const int target = target_text.toInt(&target_ok);
	if (target_ok && ValidTargetFps(target))
		s.framegen_target_fps = target;
	else
		warnings->append(QStringLiteral("framegen.target_fps=%1: expected 0 (the monitor's refresh rate) or a whole number "
						"from 30 to 240; the default is used")
					 .arg(target_text));
	s.framegen_adaptive_notice_shown =
		r.flag(QStringLiteral("framegen.adaptive_notice_shown"), s.framegen_adaptive_notice_shown);
	s.framegen_driver_notice_shown = r.flag(QStringLiteral("framegen.driver_notice_shown"), s.framegen_driver_notice_shown);
	// Plan 20: exactly 100, 50 or 25; anything else reads as 100 with a warning.
	const QString flow_text = r.text(QStringLiteral("framegen.flow_scale"), QString::number(s.framegen_quality.flow_scale));
	if (!ParseFlowScale(flow_text.toStdString(), &s.framegen_quality.flow_scale))
		warnings->append(QStringLiteral("framegen.flow_scale=%1: expected 100, 50 or 25; the default is used").arg(flow_text));
	s.framegen_quality.performance = r.flag(QStringLiteral("framegen.performance"), s.framegen_quality.performance);
	s.vsync = r.flag(QStringLiteral("video.vsync"), s.vsync);
	const QString renderer_text =
		r.text(QStringLiteral("video.renderer"), QString::fromLatin1(RendererIniValue(s.renderer)));
	if (!ParseRenderer(renderer_text.toStdString(), &s.renderer))
		warnings->append(QStringLiteral("video.renderer=%1: expected d3d10, d3d11 or d3d12; the default is used").arg(renderer_text));
	s.gpu = r.text(QStringLiteral("video.gpu"), s.gpu); // plan 23: any text, kept as it is
	s.frame_rate_limit = (int)r.integer(QStringLiteral("video.frame_rate_limit"), s.frame_rate_limit, 0, kFrameLimitMax);
	s.crop_top = (int)r.integer(QStringLiteral("video.crop_top"), s.crop_top, 0, kCropMax);
	s.crop_bottom = (int)r.integer(QStringLiteral("video.crop_bottom"), s.crop_bottom, 0, kCropMax);
	s.crop_left = (int)r.integer(QStringLiteral("video.crop_left"), s.crop_left, 0, kCropMax);
	s.crop_right = (int)r.integer(QStringLiteral("video.crop_right"), s.crop_right, 0, kCropMax);
	const QString scaling_text = r.text(QStringLiteral("video.scaling"), QString::fromLatin1(FilterInfo(s.scaling).ini_value));
	if (!ParseScalingFilter(scaling_text.toStdString(), &s.scaling))
		warnings->append(QStringLiteral("video.scaling=%1: expected bilinear, nearest, integer, sharp_bilinear, lanczos, "
						"bilinear_cas, fsr1, nis, sgsr, anime4k or xbr; the default is used")
					 .arg(scaling_text));
	const QString scale_mode_text = r.text(QStringLiteral("video.scale_mode"), QString::fromLatin1(ScaleModeName(s.scale_mode)));
	if (!ParseScaleMode(scale_mode_text.toStdString(), &s.scale_mode))
		warnings->append(QStringLiteral("video.scale_mode=%1: expected fit or custom; the default is used").arg(scale_mode_text));
	s.scale_percent = (int)r.integer(QStringLiteral("video.scale_percent"), s.scale_percent, kScalePercentMin, kScalePercentMax);
	s.limit_framegen_off_notice_shown =
		r.flag(QStringLiteral("video.limit_framegen_off_notice_shown"), s.limit_framegen_off_notice_shown);
	s.framegen_limit_off_notice_shown =
		r.flag(QStringLiteral("video.framegen_limit_off_notice_shown"), s.framegen_limit_off_notice_shown);
	s.sharpness_bilinear_cas = (int)r.integer(QStringLiteral("scaling.sharpness_bilinear_cas"), s.sharpness_bilinear_cas, 0, 100);
	s.sharpness_fsr1 = (int)r.integer(QStringLiteral("scaling.sharpness_fsr1"), s.sharpness_fsr1, 0, 100);
	s.sharpness_nis = (int)r.integer(QStringLiteral("scaling.sharpness_nis"), s.sharpness_nis, 0, 100);
	s.sharpness_sgsr = (int)r.integer(QStringLiteral("scaling.sharpness_sgsr"), s.sharpness_sgsr, 0, 100);
	s.scaling_fallback_notice_shown = r.flag(QStringLiteral("scaling.fallback_notice_shown"), s.scaling_fallback_notice_shown);
	// The text is kept as written, an empty one included (no key); the window judges whether it is a key.
	s.key_screenshot_raw = r.text(QStringLiteral("keys.screenshot_raw"), s.key_screenshot_raw);
	s.key_screenshot_processed = r.text(QStringLiteral("keys.screenshot_processed"), s.key_screenshot_processed);
	s.key_screenshot_both = r.text(QStringLiteral("keys.screenshot_both"), s.key_screenshot_both);
	s.key_sync_test = r.text(QStringLiteral("keys.sync_test"), s.key_sync_test);
	s.key_video_filters = r.text(QStringLiteral("keys.video_filters"), s.key_video_filters);
	s.key_audio_filters = r.text(QStringLiteral("keys.audio_filters"), s.key_audio_filters);
	s.key_record = r.text(QStringLiteral("keys.record"), s.key_record);
	// Sync Test's default was F8 until the filter toggles took F7 and F8 (2026-11-20). A file written before that has no
	// audio_filters line, and its sync_test=F8 (the old default, or chosen) reads as F9, so F8 is Audio > Filters Enabled's. A
	// file that has the line was written since and keeps what sync_test holds.
	if (!values.contains(QStringLiteral("keys.audio_filters")) &&
	    s.key_sync_test.compare(QLatin1String("F8"), Qt::CaseInsensitive) == 0)
		s.key_sync_test = QString::fromLatin1(kDefaultKeySyncTest);
	// The frame rate limit and frame generation are exclusive (plan 12): a file that sets both (edited by hand) keeps the limit.
	if (s.frame_rate_limit > 0 && s.framegen_mode != FrameGenMode::Off) {
		warnings->append(QStringLiteral("video.frame_rate_limit=%1 and framegen.mode=%2: they are exclusive; frame generation is off")
					 .arg(s.frame_rate_limit)
					 .arg(QString::fromLatin1(FrameGenModeName(s.framegen_mode))));
		s.framegen_mode = FrameGenMode::Off;
	}

	// The preview window's group (plan 13): each key reads like its main-window key.
	PreviewSettings &p = s.preview;
	p.open = r.flag(QStringLiteral("preview.open"), p.open);
	p.initialized = r.flag(QStringLiteral("preview.initialized"), p.initialized);
	p.window_geometry = QByteArray::fromBase64(r.text(QStringLiteral("preview.window_geometry"), QString()).toLatin1());
	p.fullscreen = r.flag(QStringLiteral("preview.fullscreen"), p.fullscreen);
	const QString preview_mode_text =
		r.text(QStringLiteral("preview.framegen_mode"), QString::fromLatin1(FrameGenModeName(p.framegen_mode)));
	if (!ParseFrameGenMode(preview_mode_text.toStdString(), &p.framegen_mode))
		warnings->append(QStringLiteral("preview.framegen_mode=%1: expected off, auto, always, adaptive, x3, x4 or driver; the default is used")
					 .arg(preview_mode_text));
	const QString preview_target_text = r.text(QStringLiteral("preview.target_fps"), QString::number(p.framegen_target_fps));
	bool preview_target_ok = false;
	const int preview_target = preview_target_text.toInt(&preview_target_ok);
	if (preview_target_ok && ValidTargetFps(preview_target))
		p.framegen_target_fps = preview_target;
	else
		warnings->append(QStringLiteral("preview.target_fps=%1: expected 0 (the monitor's refresh rate) or a whole number "
						"from 30 to 240; the default is used")
					 .arg(preview_target_text));
	const QString preview_flow_text = r.text(QStringLiteral("preview.flow_scale"), QString::number(p.framegen_quality.flow_scale));
	if (!ParseFlowScale(preview_flow_text.toStdString(), &p.framegen_quality.flow_scale))
		warnings->append(QStringLiteral("preview.flow_scale=%1: expected 100, 50 or 25; the default is used").arg(preview_flow_text));
	p.framegen_quality.performance = r.flag(QStringLiteral("preview.performance"), p.framegen_quality.performance);
	p.vsync = r.flag(QStringLiteral("preview.vsync"), p.vsync);
	p.frame_rate_limit = (int)r.integer(QStringLiteral("preview.frame_rate_limit"), p.frame_rate_limit, 0, kFrameLimitMax);
	const QString preview_scaling_text =
		r.text(QStringLiteral("preview.scaling"), QString::fromLatin1(FilterInfo(p.scaling).ini_value));
	if (!ParseScalingFilter(preview_scaling_text.toStdString(), &p.scaling))
		warnings->append(QStringLiteral("preview.scaling=%1: expected bilinear, nearest, integer, sharp_bilinear, lanczos, "
						"bilinear_cas, fsr1, nis, sgsr, anime4k or xbr; the default is used")
					 .arg(preview_scaling_text));
	const QString preview_scale_mode_text =
		r.text(QStringLiteral("preview.scale_mode"), QString::fromLatin1(ScaleModeName(p.scale_mode)));
	if (!ParseScaleMode(preview_scale_mode_text.toStdString(), &p.scale_mode))
		warnings->append(QStringLiteral("preview.scale_mode=%1: expected fit or custom; the default is used").arg(preview_scale_mode_text));
	p.scale_percent = (int)r.integer(QStringLiteral("preview.scale_percent"), p.scale_percent, kScalePercentMin, kScalePercentMax);
	p.sharpness_bilinear_cas =
		(int)r.integer(QStringLiteral("preview.sharpness_bilinear_cas"), p.sharpness_bilinear_cas, 0, 100);
	p.sharpness_fsr1 = (int)r.integer(QStringLiteral("preview.sharpness_fsr1"), p.sharpness_fsr1, 0, 100);
	p.sharpness_nis = (int)r.integer(QStringLiteral("preview.sharpness_nis"), p.sharpness_nis, 0, 100);
	p.sharpness_sgsr = (int)r.integer(QStringLiteral("preview.sharpness_sgsr"), p.sharpness_sgsr, 0, 100);
	if (p.frame_rate_limit > 0 && p.framegen_mode != FrameGenMode::Off) {
		warnings->append(QStringLiteral("preview.frame_rate_limit=%1 and preview.framegen_mode=%2: they are exclusive; frame generation is off")
					 .arg(p.frame_rate_limit)
					 .arg(QString::fromLatin1(FrameGenModeName(p.framegen_mode))));
		p.framegen_mode = FrameGenMode::Off;
	}
	s.plugins.off = DecodedPluginNames(r.names(QStringLiteral("plugins.off")));
	s.plugins.crashed = DecodedPluginNames(r.names(QStringLiteral("plugins.crashed")));
	s.filters.video_window_geometry =
		QByteArray::fromBase64(r.text(QStringLiteral("filters.video_window_geometry"), QString()).toLatin1());
	s.filters.audio_window_geometry =
		QByteArray::fromBase64(r.text(QStringLiteral("filters.audio_window_geometry"), QString()).toLatin1());
	s.filters.crashed = r.names(QStringLiteral("filters.crashed"));
	s.reshade_last_folder = r.text(QStringLiteral("reshade.last_folder"), s.reshade_last_folder); // plan 24: any text, kept as it is
	s.record_folder = r.text(QStringLiteral("record.folder"), s.record_folder); // plan 27: any text, kept as it is
	const QString record_format_text =
		r.text(QStringLiteral("record.format"), QString::fromLatin1(RecordFormatIniValue(s.record_format)));
	if (!ParseRecordFormat(record_format_text.toStdString(), &s.record_format))
		warnings->append(QStringLiteral("record.format=%1: expected mkv, mp4 or hybrid_mp4; the default is used").arg(record_format_text));
	const QString record_encoder_text =
		r.text(QStringLiteral("record.encoder"), QString::fromLatin1(RecordEncoderIniValue(s.record_encoder)));
	if (!ParseRecordEncoder(record_encoder_text.toStdString(), &s.record_encoder))
		warnings->append(QStringLiteral("record.encoder=%1: expected x264, x264_lowcpu, amd, amd_hevc, amd_av1, nvenc, nvenc_hevc, "
						"nvenc_av1, qsv or qsv_av1; the default is used")
					 .arg(record_encoder_text));
	const QString record_quality_text =
		r.text(QStringLiteral("record.quality"), QString::fromLatin1(RecordQualityIniValue(s.record_quality)));
	if (!ParseRecordQuality(record_quality_text.toStdString(), &s.record_quality))
		warnings->append(QStringLiteral("record.quality=%1: expected high, indistinguishable, lossless or advanced; the default is used")
					 .arg(record_quality_text));
	for (RecordEncoder encoder : AllRecordEncoders()) {
		const QString name = QString::fromLatin1(RecordEncoderIniValue(encoder));
		const QString json = r.text(QStringLiteral("record.advanced_") + name, QString());
		if (!json.isEmpty())
			s.record_advanced.insert(name, json);
	}
	s.profile = r.text(QStringLiteral("profiles.current"), s.profile); // plan 25: any text; the window checks that the folder exists
	return s;
}

Settings SettingsFromText(const QByteArray &text, QStringList *warnings)
{
	QStringList local;
	QStringList *collected = warnings ? warnings : &local;
	return FromIni(ParseIni(text, collected), collected);
}

LoadResult LoadSettings(const QString &path, Settings *out, QStringList *warnings)
{
	*out = Settings{};
	QFile file(path);
	if (!file.exists())
		return LoadResult::Missing;
	if (!file.open(QIODevice::ReadOnly))
		return LoadResult::Unreadable;
	const QByteArray bytes = file.readAll();
	const bool read_ok = file.error() == QFileDevice::NoError;
	file.close();
	if (!read_ok)
		return LoadResult::Unreadable;

	QStringList local;
	QStringList *collected = warnings ? warnings : &local;
	*out = SettingsFromText(bytes, collected);
	return LoadResult::Loaded;
}

bool SaveSettings(const QString &path, const Settings &settings)
{
	if (!QDir().mkpath(QFileInfo(path).path()))
		return false;
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	file.write(SettingsText(settings));
	return file.commit();
}

// ---- the settings.json of the versions before yavcu.ini ---------------------------------------------

static Settings FromLegacyJson(const QJsonObject &root)
{
	Settings s;
	const QJsonObject capture = root["capture"].toObject();
	const QJsonObject audio = root["audio"].toObject();
	const QJsonObject view = root["view"].toObject();

	s.device_id = capture["device_id"].toString();
	s.device_name = capture["device_name"].toString();
	s.resolution = capture["resolution"].toString();
	const qint64 interval = capture["frame_interval"].toInteger(s.frame_interval);
	if (interval > 0)
		s.frame_interval = interval;
	s.video_format = capture["video_format"].toInt(0);
	s.use_custom_audio = capture["use_custom_audio"].toBool(false);
	s.audio_device_id = capture["audio_device_id"].toString();

	s.monitor_id = audio["monitor_id"].toString(s.monitor_id);
	s.monitor_name = audio["monitor_name"].toString(s.monitor_name);
	s.volume_percent = std::clamp(audio["volume_percent"].toInt(100), 0, 100);
	s.muted = audio["muted"].toBool(false);

	s.keep_aspect = view["keep_aspect"].toBool(true);
	s.always_on_top = view["always_on_top"].toBool(false);
	s.show_status_bar = view["show_status_bar"].toBool(true);
	s.dark_mode = view["dark_mode"].toBool(true);
	s.window_geometry = QByteArray::fromBase64(view["window_geometry"].toString().toLatin1());
	return s;
}

bool LoadLegacyJsonSettings(const QString &json_path, Settings *out)
{
	*out = Settings{};
	QFile file(json_path);
	if (!file.open(QIODevice::ReadOnly))
		return false;
	const QByteArray bytes = file.readAll();
	if (file.error() != QFileDevice::NoError)
		return false;
	file.close();
	QJsonParseError error;
	const QJsonDocument doc = QJsonDocument::fromJson(bytes, &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject())
		return false;
	*out = FromLegacyJson(doc.object());
	return true;
}

} // namespace yavcu
