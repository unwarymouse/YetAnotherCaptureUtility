// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

// The picture area: a native child window that the output stage draws into.
// Qt paints nothing here.
class VideoWidget : public QWidget {
	Q_OBJECT
public:
	explicit VideoWidget(QWidget *parent = nullptr);
	QPaintEngine *paintEngine() const override { return nullptr; }

signals:
	void pixelSizeChanged(int width, int height); // client size in physical pixels
	void repaintNeeded();
	void doubleClicked();

protected:
	bool nativeEvent(const QByteArray &event_type, void *message, qintptr *result) override;
	void paintEvent(QPaintEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;
};
