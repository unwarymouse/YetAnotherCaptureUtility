// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QLayout>
#include <QList>

// A layout that places its items left to right and starts a new row when the next one does not fit.
// Its height depends on its width (hasHeightForWidth), so a widget that holds it grows taller in a
// narrow window instead of hiding items.
class FlowLayout : public QLayout {
public:
	explicit FlowLayout(QWidget *parent = nullptr);
	~FlowLayout() override;

	void addItem(QLayoutItem *item) override;
	int count() const override;
	QLayoutItem *itemAt(int index) const override;
	QLayoutItem *takeAt(int index) override;
	Qt::Orientations expandingDirections() const override;
	bool hasHeightForWidth() const override;
	int heightForWidth(int width) const override;
	void setGeometry(const QRect &rect) override;
	QSize sizeHint() const override;
	QSize minimumSize() const override;

private:
	// Places the items inside `rect` (when `apply` is true, moves them there) and returns the height used.
	int place(const QRect &rect, bool apply) const;

	QList<QLayoutItem *> items_;
	int horizontal_spacing_ = 12;
	int vertical_spacing_ = 2;
};
