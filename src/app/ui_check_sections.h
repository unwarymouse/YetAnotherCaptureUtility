// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <string>
#include "core/record_presets.h"

class MainWindow;
class QLabel;
class QMenu;
class QWidget;

namespace yavcu {
class Engine;
struct Settings;
} // namespace yavcu

// The parts of the UI check; RunUiCheck (ui_check.cpp) runs them in this order. Each writes its lines
// and checks through the report harness (check_harness.h).
namespace uicheck {

// The name of the window's focus widget (its object name, else its class), "(none)" without one.
QString FocusName(const QWidget &window);

// Window checks, test-pattern mode: restarts with and without frames, the focus on the message and
// picture pages and while the menu bar has it, zoom without a picture, device changes, the capture
// field while a capture starts, fullscreen, maximize and zoom. `message` is the capture message
// label; `rate` the chosen frame rate.
void CheckWindowBehaviour(yavcu::Engine &engine, MainWindow &window, QLabel *message, double rate);
// Part of CheckWindowBehaviour: real Alt, Escape, arrow and Return key events (delivered through Qt,
// so the window need not be in the foreground) while the page switches from the message to the
// picture; the focus must reach the picture once the menu is left.
void CheckMenuKeyboardFocus(yavcu::Engine &engine, MainWindow &window);
// File > Capture Source: its place and shortcut; in test-pattern mode it must do nothing.
void CheckCaptureSourceEntry(MainWindow &window, bool live);
// Test-pattern mode, after the check's window closed: a saved geometry entirely off screen gives a
// window inside its screen at the default size (default_frame, measured on the check's window).
void CheckOffScreenGeometry(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder,
			    const QRect &default_frame);

// Test-pattern mode, after the check's window closed: a window started with the advanced status bar on and no
// saved geometry takes the default size with a 16:9 picture area, whatever number of rows the bar wraps to.
void CheckAdvancedBarDefaultSize(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);

// Audio checks: the volume, mute and output device menus, and (test-pattern mode) the sound path.
void CheckAudio(yavcu::Engine &engine, MainWindow &window, bool live);

// Frame generation on the test pattern: Video > Frame Generation > Always x2 makes the output present
// in-between frames (when the AMD runtime is present; the section says "skipped" otherwise), the status
// field follows, and Off stops it with the picture still flowing.
void CheckFrameGeneration(MainWindow &window);
// Why AMD's x2 could not run when AMD's runtime (amfrt64.dll) is not installed: the stage's frame generation error, else the
// window's message "Frame generation could not run: ..." that names amfrt64.dll (the window turns the stage's generation off
// after a failure, which clears the stage's error); empty when nothing says so. The frame generation sections skip, with this
// reason printed, what needs x2 running on such a PC.
QString AmdRuntimeMissing(const MainWindow &window);

// Video > Frame Rate Limit on the 30 fps test pattern: the submenu, ticks and access keys; 10 fps presents 9 to 11 frames a
// second; the exclusion with frame generation both ways and its messages; the Custom dialog; leaves the limit Off and frame
// generation Off.
void CheckFrameRateLimit(MainWindow &window);

// View > Preview Window (plan 13) on the 30 fps test pattern: the entry, the preview's title and menus, the first open copying
// the main window's video settings, frames in both windows, its own limit and exclusion, crop and Keep Aspect Ratio following
// the main window, a scaling filter failing in the preview (its notice once), Copy Settings from Main Window, closing, reopening with its own settings, and the [preview] round trip.
// Leaves the preview closed, both limits Off and frame generation Off.
void CheckPreviewWindow(MainWindow &window);

// Help > Plugins... (plan 14): the Help menu, OBS's own rows, the test plugins' rows (test_plugins: the ui check was given
// build\app\test-plugins; yavcu-test-crash is held back as crashed), the dialog's controls, names, ticks and Space, Cancel and
// OK through the menu entry, and the crash notice recorded once. Leaves [plugins] as it found it.
void CheckPlugins(yavcu::Engine &engine, MainWindow &window, bool test_plugins);

// The filter panel (plan 15) on a Color Correction filter added through the engine: every control named, the panel itself no tab
// stop, the wheel changing no value, a value reaching the filter, a reset shown again, OBS's "No properties available"
// (test_plugins: the test plugin's filter has no settings), the note without a filter. Leaves no filter.
void CheckFilterPanel(yavcu::Engine &engine, bool test_plugins);

// Video > Filters... and Audio > Filters... (plan 15) by keyboard on the 30 fps test pattern: the entries, opening once per kind,
// the window's texts and keys, the Add menu (test_plugins: with the test plugin's filter), Add and its names, the panel's names
// and the tab order, the picture in both windows, Space, F2 and a refused clash, Ctrl+Up and Move Down on the source, Defaults,
// Remove with its box, filters.json in `folder`, Escape and the kept geometry, the audio window (its filter attached or not as the
// source has sound or not), greyed rows and Try Again (loaded from a file made in `folder`), the notices. Also the keyboard focus
// going to the list when Move Down, Move Up or Remove goes grey under it. Leaves no filter and no filter window.
void CheckFilters(yavcu::Engine &engine, MainWindow &window, bool test_plugins, const QString &folder);

// Video > Filters Enabled (F7) and Audio > Filters Enabled (F8), 2026-11-20: their place after Filters..., text, access key E,
// object names, tick and key, added to the window; unticking and ticking through the actions with the four status messages,
// the filter leaving and coming back on the source, its row keeping its tick, the filter window's line (its text with and
// without a key, a tab stop before the list) appearing and going, the focus it had going to the list. Leaves both kinds on, no
// filter and no filter window.
void CheckFilterToggles(yavcu::Engine &engine, MainWindow &window);

// Video > Filters...'s ReShade effect (plan 24) on the 30 fps test pattern: the program's own test shaders copied into
// <folder>\reshade\Shaders (and a texture into <folder>\reshade\Textures); the Add menu's entry; a new filter's panel (the folder,
// the effect list, the definitions and the Status, each named, a tab stop each); the folder becoming [reshade] last_folder; an
// effect's settings in the file's order with their labels, descriptions, groups and values; the tab order; an edit reaching the
// filter; the technique list; the Status following the filter in place; a broken effect's Status, the keyboard focus staying on
// the Status through the rebuild; a text field's cursor kept through a rebuild; a second filter starting in the last folder;
// filters.json. Runs after CheckFilterToggles. Leaves no filter and no filter window.
void CheckReshadeFilter(yavcu::Engine &engine, MainWindow &window, const QString &folder);

// Clicks on the picture with Always on Top (2026-12-03), test-pattern mode: View > Always on Top's entry and its notice once; a
// window of the check's own under the picture, counted as the focused program's: the click passes through to it (the window's
// WS_EX_LAYERED and WS_EX_TRANSPARENT, Windows' hit test) while the picture goes on showing on screen, is the window's own on the
// menu bar and while this program is focused, is dropped where that window is not under it; Always on Top off clears it all.
// Leaves Always on Top off.
void CheckPictureClicks(MainWindow &window);

// File > Start Recording and File > Recording Settings... (plan 27) on the test pattern: the File entries and their access keys,
// the key's row in the Settings dialog, a recording started and stopped (the REC field, the notice once, the saved message and
// file), a source change stopping it, the missing encoder and folder, and the Recording Settings dialog's keyboard. Records
// into <temp_folder>\record, removed at the end; never into the Videos folder.
void CheckRecording(yavcu::Engine &engine, MainWindow &window, const QString &temp_folder);

// Live check with --record <encoder> (plan 27, ui_check_live_record.cpp): the measuring period recorded with OBS's encoder (High,
// MKV) into %TEMP%\yavcu-live-record, started with the period and stopped when it ends (with --sync-test, after the sync tests),
// probed with the ffprobe of the OBS dependency pack, judged and deleted. Never records into the owner's folders.
class LiveRecording {
public:
	explicit LiveRecording(yavcu::Engine &engine) : engine_(engine) {}
	~LiveRecording(); // stops a recording that still runs and removes the folder
	LiveRecording(const LiveRecording &) = delete;
	LiveRecording &operator=(const LiveRecording &) = delete;
	// Starts the recording; the reason is printed when it was refused (finish() then fails the judged line).
	void start(MainWindow &window, yavcu::RecordEncoder encoder);
	// Stops it, probes the file, prints the "record:" line and judges the frame count against the capture's rate times the time the
	// recording really ran (within 5 %); a box the window would have shown for the recording (a failed end) is printed and fails the
	// judged line. Deletes the file.
	void finish(bool sync_test);

private:
	yavcu::Engine &engine_;
	MainWindow *window_ = nullptr;
	std::string folder_;
	std::string path_;
	std::string refused_;
	yavcu::RecordEncoder encoder_ = yavcu::RecordEncoder::X264;
	yavcu::FrameRate rate_;
	uint64_t start_ns_ = 0;
	double start_ms_ = 0.0;
	uint32_t canvas_num_ = 0, canvas_den_ = 0;
	bool started_ = false;
	bool finished_ = false;
};

// Menu helpers shared by the sections (ui_check_video.cpp): the access key of a text (the letter after the first
// single '&', lower case; empty without one); whether every text has one and no two share one (*keys gets
// "text: KEY" for each); a menu's entry texts without separators; texts without their '&'.
QString AccessKey(const QString &text);
bool UniqueKeys(const QStringList &texts, QStringList *keys);
QStringList EntryTexts(const QMenu &menu);
QStringList WithoutAmpersand(QStringList texts);
// Helpers of the frame generation sections (ui_check_adaptive.cpp): the notices recorded from position `from` on that contain
// `text`; the advanced status bar's sixth text, the Gen figure (empty while the bar is off); its seventh, the Audio figure,
// as a number of ms (INT_MIN when it is not that text).
int NoticesWith(const MainWindow &window, int from, const QString &text);
QString GenFigure(const MainWindow &window);
int AudioFigureMs(const MainWindow &window);
// Waits (at most 12 s) until Adaptive's D held still across two reads 600 ms apart, so the Audio figure, written from the poll
// before and moved in steps of 3 ms, has caught up with it; whether it held still.
bool WaitForSteadyAdaptiveDelay(const MainWindow &window);

// The Video menu on the test pattern: its place and entries, unique access keys (also of the menu bar),
// VSync off and on, the Crop dialog's controls, names, tab order and Reset, and a crop applied through
// the window (the message, the settings, the picture's size at Zoom 100 %, no white in the lower
// quarter). Leaves VSync on and no crop.
void CheckVideoMenu(MainWindow &window);
// Video > Deinterlacing (plan 26) on the 30 fps test pattern: its place after Preferred GPU and before Crop..., its title, status
// tip, entries, object names, exclusive groups, ticks, access keys and status tips; a choice ticked, its message, the engine's
// source following it, the notice recorded once; the field order; about 60 pictures a second with Retro on the interlaced pattern;
// greyed with display capture and back with the test pattern, the choice kept. Leaves Off, the top field first and the plain
// pattern.
void CheckDeinterlace(yavcu::Engine &engine, MainWindow &window);

// Video > Renderer (plan 16) on the 30 fps test pattern: its place after VSync, entries, access keys, ticks and status tip; the
// preview without an entry, following the main window; Direct3D 12 (message, tick, setting, field, frames); the ticked entry
// chosen again doing nothing; Direct3D 10 (the same, from Direct3D 12); a fallback made by the check in both windows (the message, the tick kept, the field, one notice
// with its reason); chosen again; a second fallback with no second notice. Leaves Direct3D 11, no failure and the preview closed.
// (A check's window saves no yavcu.ini; the saved setting is checked by the first-run check.)
void CheckRenderer(MainWindow &window);
// A window started with Direct3D 12 and one with Direct3D 10, as a saved yavcu.ini gives it: the entry ticked, that renderer in
// use, no notice.
void CheckRendererRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);

// Video > Preferred GPU (plan 23) on the test pattern: the submenu's place right after Renderer, status tip, the adapters, entries
// (Automatic, then one for each listed adapter), ticks and access keys; the Renderer field naming the GPU in use; the preview
// without an entry; a choice answered No (the question, the message, the setting, the tick, nothing restarted); the ticked entry
// chosen again doing nothing; a Yes (counted, nothing restarted, frames still flowing); Automatic again. Leaves Automatic ticked and
// the answer No. A check's window records the question and the restart and never restarts, closes or saves anything.
void CheckPreferredGpu(yavcu::Engine &engine, MainWindow &window);
// A window started with a listed GPU ticks its entry and shows no notice; one started with a GPU that is not there ticks Automatic,
// keeps the saved name, and records the missing-GPU notice once.
void CheckGpuRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);
// File > Profile (plan 25), after the restored-window sections: its own windows in <folder>\profiles-check. Leaves no filter, no
// window and no profile folder outside that folder.
void CheckProfiles(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);

// Video > Scaling on the test pattern: the submenu's place, order, ticks and unique access keys; each filter's
// message, setting and Sharpness... state; the Filter figure; a filter that cannot be built (made to fail by the
// check) and the fallback notice, each recorded once; the Sharpness and Scale Factor dialogs' controls, names,
// ranges and tab order; custom factors applied (cut-off edges, black around); the settings' round trip. Leaves
// Bilinear, fit, the default sharpness values and the advanced bar off. Leaves behind: the fallback notice's flag set in
// the window's settings, the recorded notices (the failure notice of Sharp Bilinear, whose build the check makes fail
// through a hook, and the fallback notice) and the failure hook cleared.
void CheckScaling(MainWindow &window);
// Test-pattern mode, after the check's window closed: a window started with scaling settings ticks the saved
// filter and keeps the factor and the sharpness.
void CheckScalingRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);

// Video > Frame Generation > Adaptive and Target Frame Rate... on the test pattern (plan 8): the entries, their place and
// unique access keys; Adaptive's message, setting and tick; its notice recorded once; Adaptive running (the status field,
// the Gen figure); the dialog's controls, names, range and tab order; the target's messages; the settings' round trip.
// Leaves frame generation off, the monitor's rate as the target and the advanced bar off; the notice's flag stays set.
void CheckAdaptive(MainWindow &window);
// Test-pattern mode, after the check's window closed: a window started with Adaptive and a target ticks Adaptive and keeps
// the target.
void CheckAdaptiveRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);

// Video > Frame Generation > Always x3 and Always x4 on the test pattern (plan 9): their place after Always x2, texts, access
// keys and ticks; their messages and settings; no notice once Adaptive's was shown; x3 running on the 30 fps pattern (the
// field, the Gen figure with its multiplier and hold, the stats' target, the Audio figure following D); x4 while x3 runs
// (the generator keeps running); Target Frame Rate... while x4 runs (saved, its message says it is not used); the settings'
// round trip. Runs after CheckAdaptive (whose notice flag it expects set). Leaves frame generation off, the monitor's rate as
// the target and the advanced bar off.
void CheckMultipliers(MainWindow &window);
// Video > Frame Generation > Driver (plan 18) on the test pattern: its place after Adaptive, text, group and status tip, unique
// access keys; its message, setting and notice recorded once (no VSync and no Adaptive notice from the choice); the field
// "Driver: fullscreen needed" and no driver presents in a window; fullscreen on (driver presents on, VSync off, frames flow, the
// field "Driver: on"); fullscreen off again; the VSync entry recording no notice with Driver; the exclusion with the frame rate
// limit both ways; a second choice records no second notice; on Direct3D 10 (plan 19) the field "Driver: not on Direct3D 10", the
// entry's Direct3D 10 status tip and no driver presents in fullscreen, then the normal ones back on Direct3D 11. Runs after
// CheckMultipliers. Leaves frame generation Off, no
// limit and the window not fullscreen; the Driver notice's flag stays set.
void CheckDriverMode(MainWindow &window);
// Test-pattern mode, after the check's window closed: windows started with x3 and with x4 tick their entry and show no
// notice; in a window whose notice flag is clear, the first of Always x4, Always x3 and Adaptive records the notice and the
// others do not.
void CheckMultipliersRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);
// Video > Frame Generation > Flow Scale and Performance Mode (plan 20) on the test pattern: their place after Target Frame Rate... and a
// separator, texts, access keys, status tips and ticks; each choice's message, setting, tick and the stage's value with frame
// generation Off; both changed while Adaptive runs (it keeps running and making frames); the preview's own entries, messages and
// settings, and Copy Settings from Main Window. Runs after CheckDriverMode. Leaves frame generation Off, flow scale 100 %,
// Performance Mode off and the preview closed.
void CheckGeneratorQuality(MainWindow &window);
// Test-pattern mode, after the check's window closed: a window started with flow scale 25 % and Performance Mode ticks both and
// gives its stage the setting; its preview, opened for the first time, takes them from it.
void CheckGeneratorQualityRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);

// View > Take Screenshot (Raw, Processed, Both) and File > Settings... on the test pattern: the entries, their keys and
// access keys; the Settings dialog's controls, names, tab order, the Change... box (keys not accepted, refused keys, Esc),
// Reset to Defaults and OK (the action's key, the settings, a save and a load); each kind of screenshot into a temporary
// folder (JPEG files, their sizes, the same date and time for Both, _2 and _3 in one second, with a crop, in fullscreen); the
// failure texts of a folder that cannot be made and of a window without a folder; no picture; F10 (one trigger, no menu
// active); Fullscreen's Alt+Enter. Leaves the window as it found it; the recorded notices grow by the failure texts.
void CheckScreenshots(yavcu::Engine &engine, MainWindow &window);
// Test-pattern mode, after the check's window closed: a window started with screenshot keys that are not keys reads the
// defaults.
void CheckScreenshotKeysRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);

// View > Advanced Status Bar on the test pattern: the entry's place and access key, the bar's properties,
// the message, the setting, the twelve texts after 3 seconds, fullscreen, and off again. Leaves the bar and
// the display timing off.
void CheckAdvancedStatusBar(MainWindow &window);

// Dialog checks: the Capture Source dialog's controls, names, tab order, lists, cache and keys.
void CheckCaptureSourceDialog(yavcu::Engine &engine, MainWindow &window);
// File > Capture Source with a window and a display (plan 21, test-pattern mode): the dialog's three choices, the window and display
// pages, its tab order and names; choosing the check's own window (made without activation) shows its picture, the sound notice is
// recorded once, the window's closing shows the waiting message and its reopening the picture again; ends on the test pattern.
void CheckWindowCaptureSource(yavcu::Engine &engine, MainWindow &window);
// File > Capture Source > Game (plan 22, test-pattern mode): the fourth choice and its page (two modes, the window list switching,
// the ticks, the hook line, access keys, tab order), the greyed choice without the plugin (a check-only switch), and capturing the
// check's game (the program at game_target_path, started without activation) in window mode: its colour in the window, the capture
// field, the waiting message after it ends; ends on the test pattern.
void CheckGameCaptureSource(yavcu::Engine &engine, MainWindow &window, const QString &game_target_path);

// Theme checks, test-pattern mode: the dark theme at the start, View > Dark Mode, the contrast of the
// palette's main pairs in both themes, the title bars, the Capture Source dialog, and the picture's
// window handle and frames through every switch (also in fullscreen). Saves the window's grab in
// each theme as <report_path>.dark.png and <report_path>.light.png.
void CheckTheme(MainWindow &window, yavcu::Engine &engine, const QString &report_path);
// The six status bar fields, left to right, found by their accessible descriptions (missing ones are null). The Renderer field's
// description names the GPU in use (plan 23): exactly GpuFieldDescription(adapter_name), the engine's adapterName().
QList<QLabel *> StatusFields(MainWindow &window, const std::string &adapter_name);

// The status bar's volume control (plan 10), test-pattern mode: its place before the permanent fields, the mute button's and the
// slider's names and keys, the slider and Volume Up, the focus rule (no message while the control has the focus), Escape, and
// the button and Audio > Mute agreeing both ways. Puts the volume, the mute state and the focus back.
void CheckVolumeControl(MainWindow &window, const yavcu::Engine &engine);

// Live check with --sync-test (plan 10): at half volume and unmuted, five sync tests 3 s apart; each test's message and times and
// the median gap are printed on "sync" lines, not judged. Restores the volume and the mute afterwards.
void RunSyncMarks(MainWindow &window);
// Status bar messages, test-pattern mode: a 3 second message (Volume Down while muted) is shown in
// full in the room the capture field leaves, the six fields are still returned by statusTexts() while it shows, and the
// capture field comes back after it. Saves the window's grab with the message as
// <report_path>.message.png.
void CheckStatusMessage(MainWindow &window, const yavcu::Engine &engine, const QString &report_path);
// Windows high contrast, test-pattern mode, through the check's override (the system setting is
// never changed): with it on, View > Dark Mode is disabled with its explanation, the program's
// palettes are gone, the shortcut changes nothing and the change shows its message; with it off again the
// program's theme and the entry return. The picture keeps its window handle throughout.
void CheckHighContrast(MainWindow &window);

// Live checks, after the measuring period: three switches to another resolution (or rate) and back,
// then the dialog's list query ten times while frames flow.
void CheckRestarts(yavcu::Engine &engine, MainWindow &window);
void CheckEnumeration(yavcu::Engine &engine, MainWindow &window);

} // namespace uicheck
