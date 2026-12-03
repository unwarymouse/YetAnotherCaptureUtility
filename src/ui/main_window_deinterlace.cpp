// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Deinterlacing (plan 26): MainWindow's part. libobs deinterlaces the capture device's source (Engine::setDeinterlace); the
// preview shows the same picture, so only the main window has the submenu.
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include "core/deinterlace.h"
#include "engine/engine.h"
#include "ui/main_window.h"

using namespace yavcu;

void MainWindow::addDeinterlaceMenu(QMenu *video)
{
	deinterlace_menu_ = video->addMenu(QString::fromLatin1(DeinterlaceMenuTitle()));
	deinterlace_menu_->setObjectName(QStringLiteral("deinterlaceMenu"));
	deinterlace_menu_->setStatusTip(QString::fromLatin1(DeinterlaceMenuStatusTip()));
	// The entry in the parent menu shows its action's status tip, not the menu's own: both carry it (as File > Profile does).
	deinterlace_menu_->menuAction()->setStatusTip(deinterlace_menu_->statusTip());
	QActionGroup *modes = new QActionGroup(deinterlace_menu_);
	modes->setExclusive(true);
	for (const DeinterlaceMode mode : kDeinterlaceModes) {
		QAction *choice = deinterlace_menu_->addAction(QString::fromLatin1(DeinterlaceMenuText(mode)));
		choice->setObjectName(QString::fromLatin1(DeinterlaceObjectName(mode)));
		choice->setStatusTip(QString::fromLatin1(DeinterlaceStatusTip(mode)));
		choice->setCheckable(true);
		choice->setChecked(settings_.deinterlace == mode);
		modes->addAction(choice);
		connect(choice, &QAction::triggered, this, [this, mode] { applyDeinterlace(mode); });
	}
	deinterlace_menu_->addSeparator();
	QActionGroup *orders = new QActionGroup(deinterlace_menu_);
	orders->setExclusive(true);
	for (const FieldOrder order : kFieldOrders) {
		QAction *choice = deinterlace_menu_->addAction(QString::fromLatin1(FieldOrderMenuText(order)));
		choice->setObjectName(QString::fromLatin1(FieldOrderObjectName(order)));
		choice->setStatusTip(QString::fromLatin1(FieldOrderStatusTip(order)));
		choice->setCheckable(true);
		choice->setChecked(settings_.field_order == order);
		orders->addAction(choice);
		connect(choice, &QAction::triggered, this, [this, order] { applyFieldOrder(order); });
	}
	updateDeinterlaceMenu();
}

void MainWindow::applyDeinterlace(DeinterlaceMode mode)
{
	if (mode == settings_.deinterlace)
		return; // the ticked entry chosen again
	settings_.deinterlace = mode;
	engine_.setDeinterlace(settings_.deinterlace, settings_.field_order);
	feedback(QString::fromStdString(DeinterlaceMessage(mode)));
	scheduleSave();
	if (mode != DeinterlaceMode::Off)
		showDeinterlaceNoticeOnce();
}

void MainWindow::applyFieldOrder(FieldOrder order)
{
	if (order == settings_.field_order)
		return;
	settings_.field_order = order;
	engine_.setDeinterlace(settings_.deinterlace, settings_.field_order);
	feedback(QString::fromStdString(FieldOrderMessage(order)));
	scheduleSave();
}

void MainWindow::updateDeinterlaceMenu()
{
	// A capture device or the test pattern only: window, display and game capture are never deinterlaced (the setting is kept).
	if (deinterlace_menu_)
		deinterlace_menu_->setEnabled(pattern_source_ || settings_.capture_kind == CaptureKind::Card);
}

void MainWindow::showDeinterlaceNoticeOnce()
{
	if (settings_.deinterlace_notice_shown || deinterlace_notice_pending_)
		return;
	if (checks_only_) {
		settings_.deinterlace_notice_shown = true;
		scheduleSave();
		notices_for_check_ << QString::fromLatin1(DeinterlaceNoticeText());
		return;
	}
	// Posted like the other notices: the choice's slot must not start the box's event loop.
	deinterlace_notice_pending_ = true;
	queueOlderNotices();
}
