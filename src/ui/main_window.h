// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <memory>
#include "core/frame_stats.h"
#include "core/settings.h"

class QAction;
class QLabel;
class QMenu;
class QStackedWidget;
class VideoWidget;

namespace yavcu {
class Engine;
class OutputStage;
} // namespace yavcu

class MainWindow : public QMainWindow {
	Q_OBJECT
public:
	// An empty settings_path turns saving off.
	MainWindow(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &settings_path,
		   const QString &data_folder, bool test_pattern = false);
	~MainWindow() override;

	void showNotice(const QString &text); // status bar message for 10 seconds
	QStringList menuTitles() const;       // top-level menu titles without '&'
	QStringList statusTexts() const;      // the six status fields, left to right
	yavcu::StatsSnapshot stats() const;
	const yavcu::Settings &settings() const { return settings_; }

protected:
	void closeEvent(QCloseEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;

private:
	void buildMenus();
	void buildStatusBar();
	void startCapture();
	void poll();
	void toggleFullscreen();
	void setAlwaysOnTop(bool on);
	void setZoom(int percent);
	void showPicture(bool picture, const QString &message = QString());
	void scheduleSave();
	void saveNow();

	yavcu::Engine &engine_;
	yavcu::Settings settings_;
	QString settings_path_;
	QString data_folder_;
	bool test_pattern_ = false;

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

	QLabel *capture_label_ = nullptr;
	QLabel *output_label_ = nullptr;
	QLabel *framegen_label_ = nullptr;
	QLabel *api_label_ = nullptr;
	QLabel *delay_label_ = nullptr;
	QLabel *dropped_label_ = nullptr;

	QTimer poll_timer_;
	QTimer save_timer_;
	uint32_t source_w_ = 0;
	uint32_t source_h_ = 0;
	qint64 capture_started_ms_ = 0;
	quint64 presented_at_start_ = 0;
	quint64 dropped_at_start_ = 0; // output stage drops when the capture last started
	quint64 skipped_at_start_ = 0; // frame tap skips when the capture last started
	bool had_frames_ = false;
};
