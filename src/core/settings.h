// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>
#include "core/deinterlace.h"
#include "core/framegen.h"
#include "core/generator_quality.h"
#include "core/record_presets.h"
#include "core/renderer.h"
#include "core/scaling.h"
#include "core/screenshot.h"
#include "core/window_match.h"

namespace yavcu {

// The preview window's own settings (plan 13): its video settings (the main window's keys of the same names) and its window.
struct PreviewSettings {
	bool open = false;        // it was open when the program ended: it reopens at the next start
	bool initialized = false; // its first open copied the main window's video settings
	QByteArray window_geometry;
	bool fullscreen = false;
	FrameGenMode framegen_mode = FrameGenMode::Off;
	int framegen_target_fps = 0;
	GeneratorQuality framegen_quality; // the preview's own (plan 20)
	bool vsync = true;
	int frame_rate_limit = 0;
	ScalingFilter scaling = ScalingFilter::Bilinear;
	ScaleMode scale_mode = ScaleMode::Fit;
	int scale_percent = kScalePercentDefault;
	int sharpness_bilinear_cas = kDefaultSharpnessCas;
	int sharpness_fsr1 = kDefaultSharpnessFsr1;
	int sharpness_nis = kDefaultSharpnessNis;
	int sharpness_sgsr = kDefaultSharpnessSgsr;
	bool operator==(const PreviewSettings &) const = default;
};

// Help > Plugins... (plan 14, core/plugin_list.h): the third-party plugins the owner turned off, and those that closed the
// program while loading; neither is loaded. Names as the plugin's DLL is named, compared without case.
struct PluginSettings {
	QStringList off;
	QStringList crashed;
	bool operator==(const PluginSettings &) const = default;
};

// Video > Filters... and Audio > Filters... (plan 15, core/filter_rules.h): the two windows' places, and the filters that closed
// the program while they were set up ("video:<name>" or "audio:<name>", CrashedFilterItem); those are held back until Try Again.
struct FilterSettings {
	QByteArray video_window_geometry;
	QByteArray audio_window_geometry;
	QStringList crashed;
	bool operator==(const FilterSettings &) const = default;
};

struct Settings {
	// capture
	QString device_id;   // win-dshow device id; empty = pick the first device
	QString device_name; // shown in the status bar
	QString resolution;  // "1920x1080"; empty = device default
	qint64 frame_interval = 333333; // 100 ns units; 30 fps
	int video_format = 0;           // DShow::VideoFormat; 0 = any
	bool use_custom_audio = false;
	QString audio_device_id;
	// File > Capture Source... (plan 21, core/window_match.h): what is captured; the saved window (empty until one is chosen); the
	// display (1 to 9); whether the mouse pointer and a window's own sound are captured; the program whose sound goes with a
	// display ("title:class:exe" in OBS's text, empty = none); and the one-time notice about a window's sound.
	CaptureKind capture_kind = CaptureKind::Card;
	QString window_title;
	QString window_class;
	QString window_exe;
	int capture_display = 1;
	bool capture_cursor = true;
	bool window_sound = true;
	QString display_sound_window;
	bool window_sound_notice_shown = false;
	// Game capture (plan 22): any fullscreen game or the saved window's game (window_title, window_class, window_exe, with cursor
	// and window_sound for the page's ticks), and OBS's anti-cheat compatibility hook (OBS's default, on).
	GameMode game_mode = GameMode::Any;
	bool game_anticheat = true;
	// Video > Deinterlacing (plan 26, core/deinterlace.h): libobs's deinterlacing of a capture device's picture, its field order,
	// and the one-time notice (this PC's own, as every *_notice_shown key).
	DeinterlaceMode deinterlace = DeinterlaceMode::Off;
	FieldOrder field_order = FieldOrder::Top;
	bool deinterlace_notice_shown = false;
	// sound output
	QString monitor_id = QStringLiteral("default");
	QString monitor_name = QStringLiteral("Default");
	int volume_percent = 100; // 0..100
	bool muted = false;
	// view
	bool keep_aspect = true;
	bool advanced_status_bar = false; // View > Advanced Status Bar
	bool always_on_top = false;
	// The notice that a click on the picture goes to the focused program while it has the focus (2026-12-03).
	bool on_top_click_notice_shown = false;
	bool record_notice_shown = false; // plan 27: the one-time notice of File > Start Recording
	bool show_status_bar = true;
	bool dark_mode = true; // the dark theme; a file without the field gets it
	QByteArray window_geometry; // QWidget::saveGeometry()
	// The display the window opens on at the start: 0 = automatic (where it was last), 1 = the primary
	// display, 2 = the next one. See core/display_choice.h.
	int preferred_display = 0;
	// Frame generation (core/framegen.h) and the manual audio sync correction in milliseconds (positive
	// delays the sound), -1000 to 1000.
	FrameGenMode framegen_mode = FrameGenMode::Off;
	bool framegen_vsync_notice_shown = false; // the one-time notice that frame generation always uses VSync
	// Adaptive frame generation (core/adaptive.h): the target frame rate, 0 = the monitor's refresh rate, else 30 to 240;
	// and the one-time notice that Adaptive adds delay.
	int framegen_target_fps = 0;
	bool framegen_adaptive_notice_shown = false;
	bool framegen_driver_notice_shown = false; // the one-time notice of Driver (plan 18)
	// Video > Frame Generation > Flow Scale and Performance Mode (plan 20): the program's own generator's quality.
	GeneratorQuality framegen_quality;
	int audio_sync_offset_ms = 0;
	// Video: presenting with VSync (off: at once, may tear), and the pixels trimmed from each edge of the
	// captured picture (core/crop.h), 0 to 8192 each.
	bool vsync = true;
	// Video > Renderer (plan 16): the graphics interface of both windows' outputs; the preview follows the main window.
	Renderer renderer = Renderer::D3D11;
	// Video > Preferred GPU (plan 23): the written name of the adapter the whole program uses (core/gpu_choice.h), taken at the
	// next start; empty: Automatic, the first adapter. A name that is not found is kept (the adapter may come back).
	QString gpu;
	int frame_rate_limit = 0; // Video > Frame Rate Limit (core/frame_limit.h): 0 off, else 1 to 240 fps
	// The one-time notices that a frame rate limit turned frame generation off, and that frame generation turned a limit off.
	bool limit_framegen_off_notice_shown = false;
	bool framegen_limit_off_notice_shown = false;
	int crop_top = 0;
	int crop_bottom = 0;
	int crop_left = 0;
	int crop_right = 0;
	// Video > Scaling (core/scaling.h): the chosen filter, the scale mode, the custom percentage (kept while the
	// mode is fit), the sharpness of each filter that has one (0 to 100), and the one-time notice that a filter
	// which only enlarges was replaced by Lanczos.
	ScalingFilter scaling = ScalingFilter::Bilinear;
	ScaleMode scale_mode = ScaleMode::Fit;
	int scale_percent = kScalePercentDefault;
	int sharpness_bilinear_cas = kDefaultSharpnessCas;
	int sharpness_fsr1 = kDefaultSharpnessFsr1;
	int sharpness_nis = kDefaultSharpnessNis;
	int sharpness_sgsr = kDefaultSharpnessSgsr;
	bool scaling_fallback_notice_shown = false;
	// File > Settings: the keys of the three screenshot actions (core/screenshot.h), in Qt's portable key text; empty = no key.
	QString key_screenshot_raw = QString::fromLatin1(kDefaultKeyRaw);
	QString key_screenshot_processed = QString::fromLatin1(kDefaultKeyProcessed);
	QString key_screenshot_both = QString::fromLatin1(kDefaultKeyBoth);
	// The key of Audio > Sync Test (plan 10), in the same text; empty = no key.
	QString key_sync_test = QString::fromLatin1(kDefaultKeySyncTest);
	// The keys of Video > Filters Enabled and Audio > Filters Enabled (all filters of the kind off and on), in the same text.
	QString key_video_filters = QString::fromLatin1(kDefaultKeyVideoFilters);
	QString key_audio_filters = QString::fromLatin1(kDefaultKeyAudioFilters);
	QString key_record = QString::fromLatin1(kDefaultKeyRecord); // File > Start Recording (plan 27)
	// File > Recording Settings... (plan 27, core/record_presets.h): the folder (empty: the user's Videos folder), the format,
	// the encoder and the quality as OBS's Simple mode has them, and each encoder's Advanced settings as libobs's JSON (key: the
	// encoder's ini value).
	QString record_folder;
	RecordFormat record_format = RecordFormat::Mkv;
	RecordEncoder record_encoder = RecordEncoder::X264;
	RecordQuality record_quality = RecordQuality::High;
	QMap<QString, QString> record_advanced;
	PreviewSettings preview;
	PluginSettings plugins;
	FilterSettings filters;
	// Video > Filters...'s ReShade effect (plan 24): the Shaders folder last used in any ReShade filter, the default of a new one.
	QString reshade_last_folder;
	// File > Profile (plan 25, core/profiles.h): the profile in use, the name of a folder in <settings folder>\profiles; empty: none.
	// A name whose folder has no yavcu.ini is no profile in use (the window clears it).
	QString profile;
	bool operator==(const Settings &) const = default;
};
enum class LoadResult {
	Loaded,     // *out holds the file's settings; a bad line gave its setting the default (see warnings)
	Missing,    // no file; *out holds the defaults
	Unreadable, // the file exists but could not be read; it is left untouched; defaults. The caller must
		    // not save to this path.
};

// Reads the INI file at path (yavcu.ini). Always leaves *out valid. Each line that cannot be used is
// described in *warnings (when given) and its setting keeps the default.
LoadResult LoadSettings(const QString &path, Settings *out, QStringList *warnings = nullptr);
// Writes atomically (a temporary file renamed over the old one); creates the folder if needed.
bool SaveSettings(const QString &path, const Settings &settings);
// What SaveSettings writes (UTF-8), and the settings LoadSettings reads from such a text: each line that cannot be used is
// described in *warnings (when given) and its setting keeps the default. Profiles (plan 25) work on this text.
QByteArray SettingsText(const Settings &settings);
Settings SettingsFromText(const QByteArray &text, QStringList *warnings = nullptr);
// Reads the settings.json of the versions before yavcu.ini, for the one-time migration. True when the
// file was read as settings; false (and *out the defaults) when it is missing or not settings JSON. Never
// changes the file.
bool LoadLegacyJsonSettings(const QString &json_path, Settings *out);

// Copies the file at `path` to `path + ".bad"` (an older .bad is replaced). False when the copy fails.
// Never changes `path`.
bool KeepCopyOfSettingsFile(const QString &path);

// The sharpness kept for a filter, 0 to 100; -1 for a filter without sharpness.
int SharpnessOf(const Settings &s, ScalingFilter filter);
// Stores it (clamped to 0..100); does nothing for a filter without sharpness.
void SetSharpness(Settings *s, ScalingFilter filter, int value);
// What the output stage is given: the chosen filter, the scale mode and percentage, and that filter's
// sharpness (0 for a filter without it).
ScalingChoice ScalingChoiceOf(const Settings &s);

// The settings the preview window works with: the main settings with the preview's video fields in place of the main
// window's (crop, Keep Aspect Ratio and every other field stay the main window's).
Settings PreviewView(const Settings &main);
// Writes the video fields of a view back into main.preview (and nothing else).
void StorePreviewVideo(Settings *main, const Settings &view);
// main.preview's video fields become the main window's; initialized becomes true.
void CopyMainVideoToPreview(Settings *main);
// The exclusion of plan 12 as rules on a Settings value: sets the limit (0 off) and, when it is above 0, frame generation
// Off; true when frame generation was on and is now off. Invalid values read as 0.
bool ChooseFrameRateLimit(Settings *s, int fps);
// Sets the mode and, for any mode but Off, the limit 0; true when a limit was on and is now off.
bool ChooseFrameGenMode(Settings *s, FrameGenMode mode);

} // namespace yavcu
