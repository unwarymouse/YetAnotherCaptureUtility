// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>
#include <functional>

// The picture area: a native child window that the output stage draws into.
// Qt paints nothing here.
class VideoWidget : public QWidget {
	Q_OBJECT
public:
	explicit VideoWidget(QWidget *parent = nullptr);
	QPaintEngine *paintEngine() const override { return nullptr; }
	// Asked when a mouse button goes down on the picture while the window is not active (WM_MOUSEACTIVATE): true drops the
	// click without activating the window (MA_NOACTIVATEANDEAT). Unset: Windows' default.
	void setClickFilter(std::function<bool()> drop_click) { drop_click_ = std::move(drop_click); }
	bool hasClickFilterForCheck() const { return (bool)drop_click_; }

signals:
	void pixelSizeChanged(int width, int height); // client size in physical pixels
	void repaintNeeded();
	void doubleClicked();
	// The mouse pointer moved over the picture or a button went down on it (WM_SETCURSOR), the window active or not.
	void pointerOver();

protected:
	bool nativeEvent(const QByteArray &event_type, void *message, qintptr *result) override;
	void paintEvent(QPaintEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
	std::function<bool()> drop_click_;
};
