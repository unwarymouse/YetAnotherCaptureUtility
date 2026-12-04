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

bool VideoWidget::nativeEvent(const QByteArray &event_type, void *message, qintptr *result)
{
	// The native window's own size, when it changes. Qt's resize event is not that: a widget resized
	// while hidden (the picture page behind the message page) gets its resize event when it is shown,
	// before Qt gives the native window the new size, so the client size read then is the old one.
	const MSG *msg = static_cast<const MSG *>(message);
	if (msg->message == WM_SIZE && msg->wParam != SIZE_MINIMIZED)
		emit pixelSizeChanged((int)LOWORD(msg->lParam), (int)HIWORD(msg->lParam));
	// Sent to the picture first (its parent is asked only by DefWindowProc), so the answer here covers the picture alone.
	if (msg->message == WM_MOUSEACTIVATE && drop_click_ && drop_click_()) {
		if (result)
			*result = MA_NOACTIVATEANDEAT;
		return true;
	}
	if (msg->message == WM_SETCURSOR)
		emit pointerOver();
	return QWidget::nativeEvent(event_type, message, result);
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
