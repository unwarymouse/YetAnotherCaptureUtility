// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDateTime>
#include <QElapsedTimer>
#include <QList>
#include <QMainWindow>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>
#include "core/crop.h"
#include "core/deinterlace.h"
#include "core/filter_rules.h"
#include "core/frame_stats.h"
#include "core/framegen.h"
#include "core/pace_trace.h"
#include "core/picture_click.h"
#include "core/profiles.h"
#include "core/record_presets.h"
#include "core/renderer.h"
#include "core/scaling.h"
#include "core/screenshot.h"
#include "core/settings.h"
#include "core/sync_test.h"
#include "core/sync_tone.h"
#include "engine/loopback_capture.h"
#include "ui/settings_dialog.h"
#include "ui/video_menu.h"
#include "ui/window_shared.h"

class FiltersWindow;
class QAction;
class QFrame;
class QLabel;
class QMenu;
class PreviewWindow;
class ProfileNameDialog;
class QActionGroup;
class QScreen;
class QStackedWidget;
class VideoWidget;
class VolumeControl;
class CaptureSourceDialog;
class RecordDialog;

namespace yavcu {
class Engine;
class OutputStage;
struct CaptureConfig;
} // namespace yavcu

class MainWindow : public QMainWindow {
	Q_OBJECT
	// The preview window (plan 13) reads and writes its part of the settings, says things on this window's status bar, saves
	// through this window and shares its one-time notices.
	friend class PreviewWindow;
	// The filter windows (plan 15) read and write their part of the settings, record a check's messages, and save through this
	// window.
	friend class FiltersWindow;

public:
	// An empty settings_path turns saving off. show_without_activating (checks only) keeps the window
	// from taking the keyboard focus when it is shown; it must be known before the window's native
	// handle exists, which the constructor creates for the output stage.
	MainWindow(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &settings_path,
		   const QString &data_folder, bool test_pattern = false, bool show_without_activating = false);
	~MainWindow() override;

	// Queues the frame generator's kernels on the shared worker, so a later choice of Adaptive or Always x3 starts from the
	// shader cache (plan 11). The viewer calls it after the window is shown.
	void warmShaders();

	QStringList menuTitles() const;       // top-level menu titles without '&'
	// The six status fields, left to right; REC h:mm:ss is a seventh, before the output rate, while a recording runs.
	QStringList statusTexts() const;
	// The twelve texts of the advanced status bar, left to right; empty while the bar is off.
	QStringList advancedStatusTexts() const;
	// What the status bar's accessible name is: the current message and, while the advanced bar is on and
	// visible, its twelve texts, separated by ", ". A screen reader's "read status bar" command reads it.
	QString statusBarReadout() const;
	// Whether the advanced status bar is shown now (on in the settings and the window not fullscreen).
	bool advancedStatusBarVisibleForCheck() const;
	yavcu::StatsSnapshot stats() const;
	const yavcu::Settings &settings() const { return settings_; }
	// The texts of the notices that a window made for a check would have shown in a message box; in that
	// mode no box is opened (it would block the check and take the keyboard focus).
	QStringList noticesForCheck() const { return notices_for_check_; }
	// Plan 24: a filter changed (as a filter window reports it), and the save now: filters.json, and the settings file the window
	// was given unless it shows the test pattern (the ui check gives its window the files of its temporary folder, never the
	// user's).
	void filtersChangedForCheck() { filtersChanged(); }
	bool saveNowForCheck() { return saveNow(); }
	// Help > Plugins... (plan 14): stores the [plugins] lists (they apply at the next start) and says so on the status bar.
	void applyPluginSettings(const yavcu::PluginSettings &plugins);
	// Tells the owner that a plugin closed the program while it loaded at the last start: posted like the other notices,
	// recorded in a check's window. RunViewer calls it once at such a start.
	void notePluginCrash(const QString &name);
	// Plan 23: the preferred GPU's notice (missing or failed at start), given by RunViewer after show(); empty: none.
	void noteGpuNotice(const QString &text);
	// Plan 23: Video > Preferred GPU's Yes. Saves, then closes the window; RunViewer reports it and main starts the program again
	// once the engine has stopped and the instance lock is released. When the settings cannot be saved it restarts nothing and
	// says so in a box. In a check's window it only counts (restartRequestsForCheck).
	void requestRestart();
	bool restartRequested() const { return restart_requested_; }
	// Plan 25: the box main shows when the program cannot start itself again after a profile was loaded; empty: Preferred GPU's.
	QString restartFailureText() const { return restart_failure_text_; }
	// Checks (plan 23): the answer a check's window gives the restart question (default No), the questions it was asked ("<title>:
	// <text>") and the restarts it was asked for.
	void setGpuAnswerForCheck(bool yes) { gpu_answer_yes_for_check_ = yes; }
	QStringList gpuQuestionsForCheck() const { return gpu_questions_for_check_; }
	int restartRequestsForCheck() const { return restart_requests_for_check_; }
	static QString pluginCrashNoticeText(const QString &name);
	// The texts feedback() put on the status bar since the last clear; kept only in a check's window.
	QStringList messagesForCheck() const { return messages_for_check_; }
	// The warnings the window itself wrote to the log (a screenshot key it could not use); kept only in a check's window.
	QStringList logForCheck() const { return log_for_check_; }
	void clearMessagesForCheck() { messages_for_check_.clear(); }
	// File > Start Recording (plan 27, main_window_record.cpp): starts a recording into the folder of Recording Settings, or stops
	// the one that runs. The checks read the REC field (empty while it is hidden), ask whether a recording runs and which file was
	// last finished, give the window a folder of its own and the notice's flag, and open the Recording Settings dialog without
	// exec() (a modeless one that is shown without being activated; null while recording).
	void toggleRecording();
	QString recordFieldTextForCheck() const;
	bool recordingForCheck() const;
	QString lastRecordFileForCheck() const { return last_record_file_; }
	// Checks: the source's rate as File > Start Recording takes it (decision 5), for a recording the check starts itself.
	yavcu::FrameRate recordSourceRateForCheck() const { return recordSourceRate(); }
	void setRecordFolderForCheck(const QString &folder) { settings_.record_folder = folder; }
	void setRecordNoticeShownForCheck(bool shown) { settings_.record_notice_shown = shown; }
	// Checks: a live check's window (it shows boxes) puts the recording's boxes (a refusal, a failed end) into noticesForCheck() too,
	// so no box opens and takes the focus.
	void divertRecordBoxesForCheck(bool divert) { divert_record_boxes_for_check_ = divert; }
	// Checks: the encoder of the settings (an encoder the PC lacks gives way to x264 at the start; the setting stays).
	void setRecordEncoderForCheck(yavcu::RecordEncoder encoder) { settings_.record_encoder = encoder; }
	RecordDialog *openRecordDialogForCheck();
	// Checks: the frame generation field's text (the status bar is hidden in fullscreen); the output stage.
	QString frameGenerationTextForCheck() const { return frameGenerationText(); }
	yavcu::OutputStage *stageForCheck() const { return stage_.get(); }
	// Checks: sets the flag of the frame generation and VSync notice, so that a check can see whether a choice records it again.
	void setFrameGenVsyncNoticeShownForCheck(bool shown) { settings_.framegen_vsync_notice_shown = shown; }
	// Checks: the same for the Adaptive notice's flag.
	void setAdaptiveNoticeShownForCheck(bool shown) { settings_.framegen_adaptive_notice_shown = shown; }
	// Checks: the same for the window sound notice's flag (shared by window and game capture).
	void setWindowSoundNoticeShownForCheck(bool shown) { settings_.window_sound_notice_shown = shown; }
	void setDeinterlaceNoticeShownForCheck(bool shown) { settings_.deinterlace_notice_shown = shown; }
	void setOnTopClickNoticeShownForCheck(bool shown) { settings_.on_top_click_notice_shown = shown; }
	// Clicks on the picture with Always on Top (2026-12-03, main_window_click.cpp). Checks: the answer in force; whether the
	// window watches the pointer (Always on Top on, the window shown and not active; a check's window never starts the timer,
	// whose readings would be the owner's pointer); the picture's click filter.
	yavcu::PictureClick pictureClickForCheck() const { return picture_click_; }
	bool clickWatchWantedForCheck() const { return click_watch_wanted_; }
	bool pictureDropsClickForCheck() { return pictureDropsClick(); }
	// Checks: `focused` (an HWND) stands for the foreground window; with other_program the check's own windows count as another
	// program's, so a check's window can be the focused program's. Null: Windows' foreground window again. Then the answer for
	// the pointer at `screen_pixel` (physical pixels), applied.
	void setFocusedWindowForCheck(void *focused, bool other_program)
	{
		focused_for_check_ = focused;
		focused_other_for_check_ = other_program;
	}
	void evaluatePictureClickForCheck(const QPoint &screen_pixel);
	// Plan 26: the check window's test pattern weaves two fields (TestPatternMotion::interlaced) from its next start.
	void setInterlacedPatternForCheck(bool on) { interlaced_pattern_for_check_ = on; }
	// Checks: the status bar's volume control; the keyboard focus to the page (message or picture) and whether it or a child of it
	// has the focus.
	VolumeControl *volumeControlForCheck() const { return volume_control_; }
	void focusPictureForCheck();
	// Checks: the thirteen advanced figures' texts whether the bar is shown or not; starts a sync test and waits for it (at most
	// 5 s), false when it was refused; the last test's times as the log has them.
	QStringList advancedStatusTextsAlwaysForCheck() const;
	// Starts a sync test and waits up to 5 s for its result: true with *out when it ran; false when it was refused (the message
	// says why) or did not end within 5 s (then it is aborted).
	bool runSyncTestForCheck(yavcu::SyncOutcome *out);
	void setVolumeForCheck(int percent);
	void setMutedForCheck(bool muted) { applyMute(muted, false); }
	QString syncDetailForCheck() const { return sync_detail_; }
	bool pictureHasFocusForCheck() const;
	// Restarts the current capture as a plain restart: nothing is shown as a device change, and
	// the result is "Picture shown" or the "No picture" message, as after the first start.
	void restartCaptureForCheck();
	// Restarts the capture as File > Capture Source does after OK, also in test-pattern mode: the
	// change is shown on the status bar when the first frames of the new capture flow.
	void restartAsDeviceChangeForCheck();
	// Takes a choice the way File > Capture Source takes the dialog's choice after OK: the settings
	// change, then the capture restarts. Not for test-pattern mode.
	void chooseCaptureForCheck(const yavcu::CaptureConfig &chosen, const QString &device_name);
	// File > Capture Source (plan 21): asks for the capture card, a window or a display, then restarts the capture with the choice.
	// Does nothing in test-pattern mode.
	void chooseCaptureSource();
	// Checks (plan 21): a new Capture Source dialog, not modal, that the check drives (it is shown without being activated); its OK
	// applies the choice as File > Capture Source does. Replaces the one an earlier call made. In test-pattern mode a Window or Display
	// choice makes the window capture that source; useTestPatternForCheck puts the test pattern back.
	CaptureSourceDialog *captureSourceDialogForCheck();
	void useTestPatternForCheck();
	// Checks: whether the first-start device choice ran, and whether the saved geometry was applied
	// (false: the default size was used).
	bool firstStartChoiceRan() const { return first_start_choice_ran_; }
	bool saveFailureShown() const { return save_failure_shown_; }
	bool frameGenerationActive() const;
	// Checks: turns the output stage's display timing on or off (OutputStage::setDisplayTiming); turning
	// it on starts the display figures of stats() again.
	void setDisplayTimingForCheck(bool on);
	// Checks: turns the scaling timing on or off (OutputStage::setScalingTiming). The window turns it on and off
	// with the advanced status bar; a check that prints or judges the scaling time turns it on itself.
	void setScalingTimingForCheck(bool on);
	// Checks: the repeat figures of the output stage (OutputStage::setRepeatFigures): each picture compared with the one before.
	void setRepeatFiguresForCheck(bool on);
	// Checks: the program's own generator's graphics-card time (OutputStage::setGeneratorTiming). The window turns it on and
	// off with the advanced status bar, like the scaling timing.
	void setGeneratorTimingForCheck(bool on);
	// Checks: the output stage's record of Adaptive's presents (OutputStage::setAdaptiveRecording, at most its first 4096
	// presents since it was turned on), and the intervals between the screen times of two successive presents, counted as they
	// arrive over the whole period since it was turned on: how many there are and how many are more than 0.5 ms from one
	// refresh of refresh_ms (a refresh shown twice or missed).
	void setAdaptiveRecordingForCheck(bool on);
	void adaptiveScreenIntervalsForCheck(double refresh_ms, uint64_t *intervals, uint64_t *off_refresh) const;
	// Checks: why the repeat figures could not be made (OutputStage::repeatError); empty when they could.
	QString repeatErrorForCheck() const;
	// Checks: the output stage's pacing trace of the period since display timing was last turned on
	// (OutputStage::paceTrace).
	std::vector<yavcu::PaceRecord> paceTrace() const;
	QString frameGenerationError() const;
	bool savedGeometryApplied() const { return geometry_restored_; }
	// Checks: the size of the source picture (0x0 before the first frames), and a copy of the next new
	// frame as presented (see OutputStage::captureFrame). False when the output did not start.
	QSize sourceSize() const { return QSize((int)source_w_, (int)source_h_); }
	// The crop from the settings, and what Video > Crop does on OK: settings, output stage, status bar message, save.
	yavcu::Crop crop() const;
	void applyCropForCheck(const yavcu::Crop &crop) { applyCrop(crop); }
	// Video > Scaling: what Sharpness... and Scale Factor... do on OK (settings, output stage, status bar message,
	// save), for the checks.
	void applySharpnessForCheck(int sharpness) { applySharpness(sharpness); }
	void applyScaleFactorForCheck(yavcu::ScaleMode mode, int percent) { applyScaleFactor(mode, percent); }
	// Video > Frame Generation > Target Frame Rate...: what the dialog's OK does (settings, output stage, status bar message,
	// save), for the checks. 0 is the monitor's refresh rate.
	void applyTargetFpsForCheck(int target_fps) { applyTargetFps(target_fps); }
	// Video > Frame Rate Limit: what an entry or Custom...'s OK does (settings, output stage, ticks, field, message, save).
	void applyFrameRateLimitForCheck(int fps) { applyFrameRateLimit(fps); }
	// Checks: the monitor rate read now, not from the one-second cache (the same source as monitorHz()).
	double monitorHzForCheck() const;
	// Checks: the scaling filter (an int value of yavcu::ScalingFilter; -1 none) fails whenever the output builds it,
	// through the normal failure path (OutputStage::failScalingFilterForCheck). With -1 a filter that has already failed
	// stays on Bilinear until the output is built again.
	void failScalingFilterForCheck(int filter);
	// Checks (plan 16): Direct3D 12 fails at that point in both windows' outputs from their next build on
	// (OutputStage::failRendererForCheck).
	void failRendererForCheck(yavcu::RendererFailPoint point);
	bool captureFrameForCheck(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height, uint32_t timeout_ms);
	// Screenshots (View > Take Screenshot ...) go to a folder beside the program, made on first use. A check's window never
	// writes there: it saves into the folder it was given here, and without one it refuses to save (the failure is
	// recorded like the other notices).
	void setScreenshotFolderForCheck(const QString &folder) { screenshot_folder_ = folder; }
	// Checks: the time the file names are made from, instead of the clock (an invalid time: the clock).
	void setScreenshotTimeForCheck(const QDateTime &time) { screenshot_time_for_check_ = time; }
	// The keys of the three screenshot actions, in Qt's portable key text; empty = no key. File > Settings... applies them
	// on OK: the actions' shortcuts, the settings, a status bar message for each changed key, save.
	ScreenshotKeys screenshotKeys() const;
	void applyScreenshotKeysForCheck(const ScreenshotKeys &keys) { applyScreenshotKeys(keys); }
	// The keys the window's other entries have, besides the three screenshot actions: every action's shortcuts and the
	// Alt+letter of each menu's title, with the entry's plain title. File > Settings... uses it to refuse a key that is taken.
	std::vector<yavcu::KeyUse> shortcutUses() const;
	// Checks, for the frame-count rule: the milliseconds from the window's first capture start to the
	// first presented frame (-1 before it), that frame's NowNs() (0 before it), NowNs() when the window
	// closed and stopped its output (0 before), and the source's frame interval from the capture
	// timestamps (see OutputStage::captureIntervalNs).
	qint64 firstPictureMs() const;
	uint64_t firstPresentNs() const;
	uint64_t closedNs() const { return closed_ns_; }
	uint64_t captureIntervalNs() const;
	// View > Preview Window (plan 13): opens or closes the preview; the window, if open, for the checks.
	// activate false (the reopening at start-up): the preview is shown without taking the keyboard focus.
	void setPreviewOpen(bool open, bool activate = true);
	PreviewWindow *previewWindow() const { return preview_.get(); }
	// Video > Filters... and Audio > Filters... (plan 15): opens the window of that kind, or raises it when it is open.
	void openFiltersWindow(yavcu::FilterKind kind);
	FiltersWindow *filtersWindow(yavcu::FilterKind kind) const;
	// filters.json: written with the settings' save (also in a check's window); empty: the filters are not saved (an unreadable
	// file that could not be kept as filters.bad.json). RunViewer and the ui check set it.
	void setFiltersFile(const QString &path) { filters_path_ = path; }
	// The filter that closed the program at the last start (app/filter_start.h), and a filters.json that could not be read: posted
	// like the other notices, recorded in a check's window. RunViewer calls them once at such a start.
	void noteFilterCrash(const yavcu::FilterMarker &marker, const QString &type_name);
	void noteFilterFileUnreadable(bool kept);
	// Checks: [filters] as a start would have it (the crashed items of a check's held-back filter).
	void setFilterSettingsForCheck(const yavcu::FilterSettings &filters) { settings_.filters = filters; }
	// File > Profile (plan 25): the folder of yavcu.ini (the program's folder). The profiles are in its "profiles" folder; a window
	// without it has no profiles (the submenu shows No profiles and its four entries are disabled). RunViewer and the ui check's
	// profile section set it, before show().
	void setSettingsFolder(const QString &folder);
	// Checks (plan 25): the answer a check's window gives the unsaved-changes question (default Cancel), the replace question
	// (default Cancel) and the delete question (default No); the questions it was asked ("<title>: <text>"); the open Save As or Rename dialog (null when none); whether the
	// profile in use has unsaved changes.
	void setProfileAnswerForCheck(yavcu::ProfileAnswer answer) { profile_answer_for_check_ = answer; }
	void setProfileReplaceAnswerForCheck(yavcu::ProfileReplaceAnswer answer) { profile_replace_answer_for_check_ = answer; }
	void setProfileDeleteAnswerForCheck(bool yes) { profile_delete_yes_for_check_ = yes; }
	QStringList profileQuestionsForCheck() const { return profile_questions_for_check_; }
	ProfileNameDialog *profileDialogForCheck() const;
	bool profileUnsaved() const { return profile_unsaved_; }
	// Runs nobody answers (a ViewerReport is filled, or the window closes itself after a time): the closing question is never
	// asked, so no modal box can hold the close. RunViewer sets it.
	void setNoClosingQuestion() { no_closing_question_ = true; }

protected:
	void closeEvent(QCloseEvent *event) override;
	// Activation, minimizing, showing and hiding: the click watch (main_window_click.cpp).
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	// WM_SETTINGCHANGE and WM_SYSCOLORCHANGE: Windows high contrast may have been turned on or off.
	bool nativeEvent(const QByteArray &event_type, void *message, qintptr *result) override;

private:
	// File > Profile (plan 25, main_window_profiles.cpp).
	void buildProfileMenu(QMenu *file);
	void rebuildProfileMenu();  // the entries made again: on the File menu's aboutToShow and after a profile action
	void updateProfileState();  // the unsaved mark: the ticked entry's text and the title, in place
	void postProfileAction(std::function<void()> action); // plan decision 10
	// The unsaved-changes question when the profile in use has unsaved changes; DontSave when nothing had to be asked.
	yavcu::ProfileAnswer profileChangesAnswer();
	// Before a load with no profile in use: "Replace the current settings and filters with profile <name>?" (Save As..., Replace,
	// Cancel; Cancel the default).
	yavcu::ProfileReplaceAnswer profileReplaceAnswer(const QString &name);
	bool writeProfile(const QString &name); // the working state into the profile's folder; false with its notice
	void saveProfile();
	void saveProfileAs();
	// Save As; after runs once the new profile is written and in use (not when the dialog is cancelled or the write fails).
	void saveProfileAsThen(std::function<void()> after);
	void renameProfile();
	void deleteProfile();
	void chooseProfile(const QString &name); // a profile's entry that is not ticked: loads it and starts the program again
	void openProfileNameDialog(const QString &title, const QString &name, const QStringList &existing,
				   std::function<void(const QString &)> on_ok);
	void noteProfileNotice(const QString &text); // a box titled Profile, posted like the other notices; recorded in a check
	bool writeSettingsAndFilters(); // the save itself (saveNow writes, then updates the profile's state)
	QString reshade_program_shaders_;   // <settings folder>\shaders when it is the ReShade start folder (plan 25)
	QString settings_folder_;           // empty: no profiles
	QMenu *profile_menu_ = nullptr;
	QActionGroup *profile_group_ = nullptr;
	QAction *profile_separator_ = nullptr;
	QAction *profile_save_ = nullptr;
	QAction *profile_save_as_ = nullptr;
	QAction *profile_rename_ = nullptr;
	QAction *profile_delete_ = nullptr;
	QList<QAction *> profile_entries_;  // the entries before the separator ("No profiles" or one per profile)
	bool profile_unsaved_ = false;
	bool no_closing_question_ = false;
	bool profile_loaded_ = false; // a profile was loaded: the files are its own until the program starts again
	QString restart_failure_text_;
	QPointer<ProfileNameDialog> profile_dialog_;
	yavcu::ProfileAnswer profile_answer_for_check_ = yavcu::ProfileAnswer::Cancel;
	yavcu::ProfileReplaceAnswer profile_replace_answer_for_check_ = yavcu::ProfileReplaceAnswer::Cancel;
	bool profile_delete_yes_for_check_ = false;
	QStringList profile_questions_for_check_;
	QStringList profile_notices_pending_; // the profile notices that wait for a moment when a box may open

	// Video > Deinterlacing (plan 26, main_window_deinterlace.cpp): the submenu, a mode or field order chosen, the submenu
	// enabled only for a capture device or the test pattern, and the one-time notice (posted and waiting like the window sound
	// notice, recorded in a check's window).
	void addDeinterlaceMenu(QMenu *video);
	void applyDeinterlace(yavcu::DeinterlaceMode mode);
	void applyFieldOrder(yavcu::FieldOrder order);
	void updateDeinterlaceMenu();
	void showDeinterlaceNoticeOnce();
	// Video > Preferred GPU (plan 23): another entry is saved and the restart question follows; the ticked one does nothing.
	void applyPreferredGpu(int number);
	bool saveGpuChoiceNow();
	void showGpuCannotKeep();
	std::vector<std::string> gpu_names_; // the written names, menu order (plan 23)
	int gpu_ticked_ = 0;                 // the ticked entry: 0 Automatic, else its number
	bool gpu_answer_yes_for_check_ = false;
	QStringList gpu_questions_for_check_;
	int restart_requests_for_check_ = 0;
	bool restart_requested_ = false;
	bool gpu_notice_noted_ = false;
	QString gpu_notice_pending_; // the preferred GPU's notice, while it waits for a moment when it may open
	// Video > Renderer (plan 16).
	void applyRenderer(yavcu::Renderer renderer);
	void updateRendererMessage(); // the poll: the message of a choice, once the build has held still for a second
	void noteRendererFallback(yavcu::Renderer failed, const QString &reason); // the box, once per run for both windows
	bool renderer_message_due_ = false;
	uint64_t renderer_builds_at_choice_ = 0;
	uint64_t renderer_builds_seen_ = 0;
	QElapsedTimer renderer_builds_clock_;
	bool renderer_fallback_noted_ = false;
	yavcu::Renderer renderer_fallback_failed_ = yavcu::Renderer::D3D12; // the renderer the box names, for its title
	QString renderer_fallback_pending_; // the box's text while it waits for a moment when it may open

	// A message that says one setting turned another off stays longer than the usual 3 seconds (the owner's wish, 2026-11-19).
	static constexpr int kTurnedOffMessageMs = 10000;
	// The preview was closed by its close button, its View > Close Preview or View > Preview Window unticked: the entry's
	// tick, the message, save; the window is deleted after its own event has returned.
	void previewClosed();
	// The main window closes: the preview stops and is deleted, Settings::preview.open kept as it is. The session's end does not
	// call this: see session_ending_.
	void shutDownPreview();
	// A filter window changed a filter: filters.json is written with the next save.
	void filtersChanged();
	void takeReshadeLastFolder(); // [reshade] last_folder from the ReShade filters' last folder
	// Try Again worked, or a held-back row was removed: its item leaves [filters] crashed.
	void forgetCrashedFilter(yavcu::FilterKind kind, const QString &name);
	// The main window closes: both filter windows close (each stores its geometry first).
	void closeFilterWindows();
	// Video > Filters Enabled (F7) or Audio > Filters Enabled (F8) ticked or unticked: every filter of the kind on or off in the
	// engine, the status bar says so, the kind's filter window shows or hides its line. For the session only: not saved.
	void applyFiltersOn(yavcu::FilterKind kind, bool on);
	// Adds the kind's Filters Enabled entry to the menu (after its Filters...); returns it.
	QAction *addFiltersOnAction(QMenu *menu, yavcu::FilterKind kind);
	// The Video or Audio > Filters Enabled entry; the filter windows add both, so their keys work there too.
	QAction *filtersOnAction(yavcu::FilterKind kind) const
	{
		return kind == yavcu::FilterKind::Video ? video_filters_on_action_ : audio_filters_on_action_;
	}
	// The key of that entry from the settings (portable text; empty: no key), for the filter window's line.
	QString filtersOnKey(yavcu::FilterKind kind) const;
	// The one-time notices that a Frame Generation choice may bring, in either window: the limit turned off, frame generation
	// uses VSync, Adaptive's caveat (also for x3 and x4).
	void showFrameGenModeNotices(yavcu::FrameGenMode mode, bool limit_turned_off);
	void buildMenus();
	QMenu *buildAudioMenu(); // main_window_audio.cpp; returns the menu it added
	void buildStatusBar();
	void buildAdvancedStatusBar();
	// Fills the advanced bar's figures that are cheap to read, every poll: from the snapshot and the count of
	// late copies that the caller has taken.
	void updateAdvancedStatus(const yavcu::StatsSnapshot &stats, quint64 late);
	// Display timing for the advanced bar: turned on and read again every 2 seconds, so the figures are
	// those of the last 2 seconds. Only while the bar is on and shown (not in fullscreen).
	void startAdvancedCycle();
	void stopAdvancedCycle();
	void readAdvancedDisplayFigures();
	// Without saved geometry (or with one that lies mostly outside every screen): a picture area of
	// 1280x720, at most 90 % of the screen's available area, centred on that screen.
	void applyDefaultGeometry(QScreen *screen);
	void moveToScreen(QScreen *target, const QRect &saved_frame);
	bool showOnPreferredDisplay();
	void updateFrameGeneration(); // decides, from the mode and the two rates, what frame generation runs; label and audio delay
	void applyAudioDelay(bool force);
	QString frameGenerationText() const;
	// Driver (plan 18): the output stage presents with VSync off while Driver is chosen and the window is fullscreen.
	void updateDriverPresent();
	// A Frame Generation entry chosen: the setting, the output stage, the message, save, the notices.
	void applyFrameGenMode(yavcu::FrameGenMode mode);
	// Target Frame Rate...'s OK: 0 (the monitor's refresh rate) or 30 to 240.
	void applyTargetFps(int target_fps);
	void applyFlowScale(int percent);
	void applyPerformanceMode(bool on);
	// A Frame Rate Limit entry chosen (0 off, else 1 to 240): the setting, frame generation turned off, the output stage, the
	// ticks, the field, the message, save.
	void applyFrameRateLimit(int fps);
	// The eight things the Video menu's shared entries do in this window (ui/video_menu.h).
	VideoMenuActions mainVideoActions();
	// The refresh rate of the monitor the picture window is on, as the output stage reads it (MonitorRefreshHz); 0 when not
	// known. The one source of the status messages, the Auto rule, both audio delays and the Monitor figure. Read again at
	// most once a second (it asks Windows for the monitor's display mode).
	double monitorHz() const;
	mutable double monitor_hz_ = 0.0;
	mutable QElapsedTimer monitor_hz_clock_;
	double adaptive_delay_ms_ = 0.0; // D as the last poll's statistics gave it, for the audio delay
	bool frame_gen_wanted_ = false;   // the output stage was last asked for frame generation (x2 or Adaptive)
	yavcu::GenerationRequest requested_; // what the output stage was last asked for: the kind, Adaptive's target, x3's or x4's multiplier
	bool frame_gen_failed_ = false;   // the generator could not run: no new attempt until the mode is changed
	int applied_audio_delay_ms_ = 0;  // what the engine was last given: the automatic part plus the Sync Offset
	bool audio_delay_has_auto_ = false; // that value included the delay frame generation adds
	void startCapture();
	void createCapture(); // the source for the current settings; the first-start choice when none
	void updateCaptureField(bool flowing);
	// Restarts the capture with the settings just chosen; poll() shows the result.
	void beginDeviceChange();
	// Stores a chosen device and format in the settings and restarts the capture with them.
	void applyDeviceChoice(const yavcu::CaptureConfig &chosen, const QString &device_name);
	// The Capture Source dialog's OK: the choice goes into the settings, the capture restarts, the window sound notice is due when
	// a window is captured with its sound.
	void applyCaptureSource(const CaptureSourceDialog &dialog);
	// "Capture device changed to <name>, <W>x<H> at <fps> fps", or "Capture source changed to <name>, <W>x<H>" for a window or a
	// display
	QString deviceChangeText() const;
	// The name the capture field and the messages use: the card's, or the engine's for a window or a display.
	QString captureName() const;
	// The saved frame interval as the window shows it: 0 (no rate) for the device default, whose rate
	// the capture plugin chooses.
	qint64 shownInterval() const;
	void poll();
	void toggleFullscreen();
	void setAlwaysOnTop(bool on);
	// Clicks on the picture with Always on Top (main_window_click.cpp): the timer and the picture's filter; the watch started or
	// stopped as the window's state asks; the answer for the pointer at a screen point, read and applied (the window's styles);
	// whether a click on the picture now is dropped (Always on Top on, another program focused); the one-time notice.
	void setUpPictureClicks();
	void updateClickWatch();
	void evaluatePictureClick(int screen_x, int screen_y);
	void applyPictureClick(yavcu::PictureClick click);
	bool pictureDropsClick();
	void showOnTopClickNoticeOnce();
	void setZoom(int percent);
	void applyCrop(const yavcu::Crop &crop);
	void applyScalingFilter(yavcu::ScalingFilter filter);
	void applySharpness(int sharpness);
	void applyScaleFactor(yavcu::ScaleMode mode, int percent);
	// Sharpness... is enabled only for a filter with sharpness; its status tip says why when it is not.
	void updateSharpnessAction();
	// A notice of the scaling filters is due: a filter failed that has not been announced, or the fallback to
	// Lanczos happened and its notice was never shown.
	bool scalingNoticeDue(const yavcu::StatsSnapshot &s) const;
	// Shows (or, in a check's window, records) the due notices; outside a check one box per call. Never called from
	// inside poll() except in a check's window: poll() queues it.
	void showDueScalingNotices(const yavcu::StatsSnapshot &s);
	// True while a notice must not open: another box or dialog is open, or the menu is in use.
	bool noticeMustWait() const;
	// The window a notice box belongs to: the program's active window (the preview, a Filters window), so the keyboard focus goes
	// back there after OK; this window when none of the program's is active.
	QWidget *noticeParent();
	// The first time a filter that only enlarges is replaced by Lanczos: a message box once ever
	// (Settings::scaling_fallback_notice_shown). In a check's window the text is recorded instead. False when it
	// must wait (nothing was shown), true when shown or recorded.
	bool showScalingFallbackNoticeOnce();
	// A filter that could not be built: a message box once per run and filter, naming it and saying that Bilinear
	// is used. In a check's window the text is recorded instead. False when it must wait, true when shown or recorded.
	bool showScalingFailureNotice(yavcu::ScalingFilter filter);
	// A screenshot of the picture: the raw frame, the processed one, or both of one source frame, saved as JPEG in the
	// screenshots folder. Says what it did with feedback(), or with a message box when a file could not be written (in a
	// check's window the text is recorded instead).
	void takeScreenshot(bool raw, bool processed);
	// The failure text of a screenshot: queued, and shown in a message box when no other box is open and no menu is in use;
	// posted, never opened from inside poll(). In a check's window it is recorded and no box opens.
	void reportScreenshotFailure(const QString &text);
	void queueScreenshotFailures();
	void showScreenshotFailure();
	void applyScreenshotKeys(const ScreenshotKeys &keys);
	void checkScreenshotKeys();
	// A warning line in the log; a check's window keeps the text too.
	void logWarning(const QString &text);
	void showPicture(bool picture, const QString &message = QString());
	// The message page with this text; the message label takes the keyboard focus, so a screen reader
	// reads it.
	void showMessage(const QString &text);
	// Gives the current page (the message or the picture) the keyboard focus, unless the menu is in
	// use: moving the focus then would end the menu's keyboard mode or make a screen reader jump. The
	// move is then held, and poll() makes it once the menu is left, to the page current at that time.
	void focusCurrentPage();
	// A popup menu is open, or the menu bar is in its keyboard mode (it has the focus and an active
	// entry); also the preview's menu bar.
	bool menuInUse() const;
	void scheduleSave();
	// Tells the owner once that frame generation always presents with VSync. Called from menu choices only. Like the
	// scaling and screenshot boxes, it is posted, never opened from inside the slot, and waits while a menu or another box
	// is open (queueOlderNotices).
	void showFrameGenVsyncNoticeOnce();
	// Tells the owner once that Adaptive adds delay (Settings::framegen_adaptive_notice_shown). Called from the menu choice
	// only; posted and waiting like the frame generation and VSync notice. In a check's window the text is recorded.
	void showAdaptiveNoticeOnce();
	static QString adaptiveNoticeText();
	// Tells the owner once that a captured program's own sound is heard twice on the same output device
	// (Settings::window_sound_notice_shown, plan 21). Called when a window is chosen with its sound; posted and waiting like the
	// Adaptive notice, recorded in a check's window.
	void showWindowSoundNoticeOnce();
	static QString windowSoundNoticeText();
	// Tells the owner once what Driver does and what it needs (Settings::framegen_driver_notice_shown, plan 18). Posted and
	// waiting like the Adaptive notice; recorded in a check's window.
	void showDriverNoticeOnce();
	static QString driverNoticeText();
	// Tells the owner once that choosing a frame rate limit turned frame generation off
	// (Settings::limit_framegen_off_notice_shown), and once that choosing frame generation turned the limit off
	// (Settings::framegen_limit_off_notice_shown). Posted and waiting like the notices above; recorded in a check's window.
	void showLimitTurnedFrameGenOffNoticeOnce();
	void showFrameGenTurnedLimitOffNoticeOnce();
	static QString limitTurnedFrameGenOffNoticeText();
	static QString frameGenTurnedLimitOffNoticeText();
	bool saveNow(); // true only when the settings were written
	// Tells the owner once that the settings could not be saved (a message box); posted and waiting like the one above,
	// except while the window closes (then it opens at once, unless another box is open).
	void showSaveFailureNoticeOnce();
	// The older notices (the frame generation and VSync box, and the settings-not-saved box; the Adaptive notice has its own call
	// above): one call is posted behind the code that wanted
	// the box, and the poll posts it again while a box is still waiting for a moment when none may open.
	void queueOlderNotices();
	void showOlderNotice();
	void openSaveFailureBox(); // opens the settings-not-saved box and sets its once-only flags
	static QString frameGenVsyncNoticeText();
	static QString saveFailureNoticeText();
	void rebuildOutputDevices(QMenu *menu);
	void changeVolume(int delta);
	// Mute on or off: the setting, the engine, the menu's tick and the volume control's button; with_message shows it.
	void applyMute(bool muted, bool with_message);
	// Audio > Sync Test (plan 10): starts a test (a gray frame and a beep, the recording of the sound device); the timer ends it
	// after 2.5 s and finishSyncTest shows the message. abortSyncTest ends a test that runs without a message (the window closes).
	void startSyncTest();
	void finishSyncTest();
	void abortSyncTest();
	void applySoundDevice();
	bool volumeControlHasFocus() const;
	// File > Start Recording (plan 27, main_window_record.cpp).
	// The source's frame rate for the recording canvas (decision 5).
	yavcu::FrameRate recordSourceRate() const;
	// The menu text, Recording Settings..., the REC field and its timer follow whether a recording runs.
	void updateRecordUi();
	// A box titled Recording, posted like the other notices; recorded in a check's window.
	void noteRecordBox(const QString &text);
	void showRecordNoticeOnce();
	// A restart (Preferred GPU, a profile): a running recording stops first, with its message.
	void stopRecordingForRestart();
	// Stops the recording that runs (not the engine's own ends); last_record_file_ is the file's name.
	void finishRecording();
	// The poll: the recordings the engine ended itself (a source or size change, libobs's error), with their messages.
	void takeRecordingEnds();
	// The one way to tell the user something: the status bar for 3 seconds (timeout_ms; 10 seconds for a message that says a
	// setting turned another one off). about_volume: a volume or mute message, which is not shown while the volume control has
	// the focus (the control shows the change); any other message then moves the focus to the picture first.
	void feedback(const QString &text, bool about_volume = false, int timeout_ms = 3000);
	// Asks again whether Windows high contrast is on; when that changed, applies the theme (the system's
	// colours, or the program's as the setting says), updates View > Dark Mode and says so with feedback().
	void checkHighContrast();
	// View > Dark Mode is disabled, with the reason as its tooltip, while high contrast decides.
	void updateDarkModeAction();

	yavcu::Engine &engine_;
	yavcu::Settings settings_;
	QString settings_path_;
	QString data_folder_;
	bool test_pattern_ = false;
	// The source is the test pattern: in test-pattern mode until a check chooses a window or a display through the dialog.
	bool pattern_source_ = false;
	QPointer<CaptureSourceDialog> check_source_dialog_;
	bool divert_record_boxes_for_check_ = false;
	bool checks_only_ = false; // the constructor's show_without_activating: no message boxes
	QStringList notices_for_check_;
	QStringList messages_for_check_;

	std::unique_ptr<yavcu::OutputStage> stage_;
	bool stage_ok_ = false;
	QString stage_error_;

	QStackedWidget *stack_ = nullptr;
	QLabel *message_ = nullptr;
	VideoWidget *video_ = nullptr;

	QList<QMenu *> menus_; // top-level menus in menu bar order
	QAction *fullscreen_action_ = nullptr;
	QAction *on_top_action_ = nullptr;
	QAction *aspect_action_ = nullptr;
	QAction *status_action_ = nullptr;
	QAction *advanced_action_ = nullptr;
	QAction *preview_action_ = nullptr;
	QAction *dark_action_ = nullptr;
	QAction *sharpness_action_ = nullptr;
	QAction *mute_action_ = nullptr;
	QAction *sync_action_ = nullptr;
	// Video > Filters Enabled and Audio > Filters Enabled (F7, F8; 2026-11-20).
	QAction *video_filters_on_action_ = nullptr;
	QAction *audio_filters_on_action_ = nullptr;
	QTimer sync_timer_;
	bool sync_running_ = false;
	std::unique_ptr<yavcu::LoopbackRecorder> sync_recorder_;
	yavcu::SyncOutcome sync_last_;
	bool has_sync_last_ = false;
	QString sync_detail_;
	VolumeControl *volume_control_ = nullptr;
	QAction *screenshot_actions_[3] = {}; // raw, processed, both
	QString screenshot_folder_;           // checks only: where a check's window saves; empty = beside the program
	QDateTime screenshot_time_for_check_;
	QStringList log_for_check_;           // the warnings logWarning() wrote; kept only in a check's window
	QStringList screenshot_failures_;     // failure texts waiting for a message box
	bool screenshot_failure_queued_ = false;
	bool scaling_notice_queued_ = false;  // a call of showDueScalingNotices is queued behind the poll
	bool framegen_notice_pending_ = false; // the frame generation and VSync box waits for a moment when it may open
	bool save_failure_pending_ = false;    // the settings-not-saved box waits for such a moment
	bool adaptive_notice_pending_ = false; // the Adaptive notice waits for a moment when it may open
	bool driver_notice_pending_ = false;   // the Driver notice waits likewise
	bool window_sound_notice_pending_ = false; // the window sound notice waits likewise
	bool deinterlace_notice_pending_ = false; // the deinterlacing notice waits likewise (plan 26)
	bool on_top_click_notice_pending_ = false; // the Always on Top notice waits likewise (2026-12-03)
	bool record_notice_pending_ = false;       // the recording notice waits likewise (plan 27)
	QStringList record_boxes_pending_;         // the recording's refusals and failures wait for such a moment
	QAction *record_action_ = nullptr;         // File > Start Recording
	QAction *record_settings_action_ = nullptr; // File > Recording Settings...
	QTimer record_timer_;                      // the REC field, once a second while recording
	QString last_record_file_;                 // the file name of the last recording that ended
	QPointer<RecordDialog> record_check_dialog_; // the dialog openRecordDialogForCheck made
	QTimer *click_timer_ = nullptr;           // reads the pointer while the watch runs
	bool click_watch_wanted_ = false;
	yavcu::PictureClick picture_click_ = yavcu::PictureClick::Normal;
	void *focused_for_check_ = nullptr;
	bool focused_other_for_check_ = true;
	QMenu *deinterlace_menu_ = nullptr;       // Video > Deinterlacing
	bool interlaced_pattern_for_check_ = false;
	bool limit_off_gen_notice_pending_ = false; // the "limit turned frame generation off" notice waits likewise
	bool gen_off_limit_notice_pending_ = false; // the "frame generation turned the limit off" notice waits likewise
	QString plugin_crash_pending_; // the plugin of the crash notice that waits for a moment when it may open
	bool older_notice_queued_ = false;     // a call of showOlderNotice is queued
	bool closing_ = false;                 // closeEvent has begun
	// Windows asked to save for a logoff or shutdown (it may be cancelled, so nothing was torn down); the preview's closeEvent
	// then keeps Settings::preview.open and does not report a close by the user.
	bool session_ending_ = false;
	uint32_t scaling_failures_shown_ = 0; // ScalingBit of each filter whose failure box was shown (or recorded)

	QLabel *capture_label_ = nullptr;
	QLabel *record_label_ = nullptr; // REC h:mm:ss, hidden while no recording runs (plan 27)
	QLabel *output_label_ = nullptr;
	QLabel *framegen_label_ = nullptr;
	QLabel *api_label_ = nullptr;
	QLabel *delay_label_ = nullptr;
	QLabel *dropped_label_ = nullptr;

	QFrame *advanced_bar_ = nullptr;
	QLabel *adv_to_screen_ = nullptr;
	QLabel *adv_jitter_ = nullptr;
	QLabel *adv_rate_ = nullptr;
	QLabel *adv_monitor_ = nullptr;
	QLabel *adv_scale_ = nullptr;
	QLabel *adv_gen_ = nullptr;
	QLabel *adv_audio_ = nullptr;
	QLabel *adv_vsync_ = nullptr;
	QLabel *adv_crop_ = nullptr;
	QLabel *adv_late_ = nullptr;
	QLabel *adv_unseen_ = nullptr;
	QLabel *adv_filter_ = nullptr;
	QLabel *adv_sync_ = nullptr;
	QTimer advanced_timer_; // the 2 second cycle of the display figures
	quint64 late_at_start_ = 0; // late copies when the capture started

	QTimer poll_timer_;
	QTimer save_timer_;
	uint32_t source_w_ = 0;
	uint32_t source_h_ = 0;
	// A captured window's new size that has not held for 500 ms yet (poll), and since when (capture_clock_ time); 0 x 0: none.
	uint32_t size_pending_w_ = 0;
	uint32_t size_pending_h_ = 0;
	qint64 size_pending_ms_ = 0;
	QElapsedTimer capture_clock_; // since the capture last (re)started
	uint64_t first_capture_start_ns_ = 0; // NowNs() when the window first started a capture
	uint64_t closed_ns_ = 0;              // NowNs() when the window closed
	qint64 canvas_changed_ms_ = 0; // capture_clock_ time of the last canvas size change
	// Counters taken at the first poll at least 250 ms after the capture (re)started and after the
	// last canvas size change, so frames of a capture that was just replaced do not count, and the
	// copies that miss their deadline while the canvas textures are recreated are not drops.
	bool baseline_taken_ = false;
	quint64 presented_at_start_ = 0;
	// The frames that reached the output (presented plus held back by the frame rate limit) and the time they last grew: at a
	// limit of 1 fps a present comes up to a second apart, but the held back frames show the stream is flowing.
	OutputFlow output_flow_;
	quint64 dropped_at_start_ = 0;   // output stage drops
	quint64 source_lost_at_start_ = 0; // frame tap skips plus frames lost before the tap
	bool graphics_lost_ = false;     // the engine's graphics device was reset; stays
	bool had_frames_ = false;
	bool signal_lost_ = false;  // frames had arrived and then stopped
	// A device change waits for its result: the first frames of the new capture, or "No picture".
	bool change_pending_ = false;
	FullscreenState fullscreen_state_; // maximized, and the geometry saved while in fullscreen, when fullscreen was entered
	bool save_failure_shown_ = false;
	bool focus_pending_ = false;       // a focus move held back while the menu is in use
	int zoom_serial_ = 0;              // the newest zoom; an older one's result is not shown
	bool first_start_choice_ran_ = false;
	bool geometry_restored_ = false;   // the saved geometry was applied at construction
	bool high_contrast_ = false;       // Windows high contrast decides the colours
	// The preview window while it is open (plan 13), and one that was just closed, deleted once its own event has returned.
	std::unique_ptr<PreviewWindow> preview_;
	std::unique_ptr<PreviewWindow> closed_preview_;
	// The filter windows while they are open (plan 15); each is deleted when it closes (Qt::WA_DeleteOnClose).
	QPointer<FiltersWindow> video_filters_;
	QPointer<FiltersWindow> audio_filters_;
	QString filters_path_;      // filters.json; empty: not saved
	bool filters_dirty_ = false; // a filter changed since the last save
	QList<QPair<QString, QString>> filter_notices_pending_; // the title and text of each filter notice that waits
};
