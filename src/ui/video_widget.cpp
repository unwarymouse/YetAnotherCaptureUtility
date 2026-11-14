// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/video_widget.h"
#include <windows.h>
#include <QMouseEvent>

VideoWidget::VideoWidget(QWidget *parent) : QWidget(parent)
{
	setAttribute(Qt::WA_NativeWindow);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAccessibleName(tr("Capture picture"));
	setMinimumSize(160, 90);
}

void VideoWidget::resizeEvent(QResizeEvent *)
{
	RECT rc = {};
	GetClientRect(reinterpret_cast<HWND>(winId()), &rc);
	emit pixelSizeChanged(rc.right - rc.left, rc.bottom - rc.top);
}

void VideoWidget::paintEvent(QPaintEvent *)
{
	emit repaintNeeded();
}

void VideoWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		emit doubleClicked();
}
