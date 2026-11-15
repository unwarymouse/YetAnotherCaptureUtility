// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/flow_layout.h"
#include <QWidget>
#include <algorithm>

FlowLayout::FlowLayout(QWidget *parent) : QLayout(parent)
{
	setContentsMargins(6, 2, 6, 2);
}

FlowLayout::~FlowLayout()
{
	while (QLayoutItem *item = takeAt(0))
		delete item;
}

void FlowLayout::addItem(QLayoutItem *item)
{
	items_.append(item);
}

int FlowLayout::count() const
{
	return (int)items_.size();
}

QLayoutItem *FlowLayout::itemAt(int index) const
{
	return index >= 0 && index < items_.size() ? items_.at(index) : nullptr;
}

QLayoutItem *FlowLayout::takeAt(int index)
{
	return index >= 0 && index < items_.size() ? items_.takeAt(index) : nullptr;
}

Qt::Orientations FlowLayout::expandingDirections() const
{
	return {};
}

bool FlowLayout::hasHeightForWidth() const
{
	return true;
}

int FlowLayout::heightForWidth(int width) const
{
	return place(QRect(0, 0, width, 0), false);
}

void FlowLayout::setGeometry(const QRect &rect)
{
	QLayout::setGeometry(rect);
	place(rect, true);
}

// The widest item decides the width the layout can be as narrowest; the height is that of one row.
QSize FlowLayout::minimumSize() const
{
	QSize size;
	for (const QLayoutItem *item : items_)
		size = size.expandedTo(item->minimumSize());
	const QMargins margins = contentsMargins();
	return size + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
}

// All items in one row.
QSize FlowLayout::sizeHint() const
{
	int width = 0, height = 0;
	for (const QLayoutItem *item : items_) {
		const QSize hint = item->sizeHint();
		width += hint.width() + (width ? horizontal_spacing_ : 0);
		height = std::max(height, hint.height());
	}
	const QMargins margins = contentsMargins();
	return QSize(width + margins.left() + margins.right(), height + margins.top() + margins.bottom());
}

// The one placement code: setGeometry moves the items with it, heightForWidth only measures.
int FlowLayout::place(const QRect &rect, bool apply) const
{
	const QMargins margins = contentsMargins();
	const QRect inside = rect.adjusted(margins.left(), margins.top(), -margins.right(), -margins.bottom());
	int x = inside.x();
	int y = inside.y();
	int row_height = 0;
	for (QLayoutItem *item : items_) {
		if (item->isEmpty())
			continue;
		const QSize hint = item->sizeHint();
		// A new row when this item does not fit after the ones before it (the first of a row always stays).
		if (x > inside.x() && x + hint.width() > inside.right() + 1) {
			x = inside.x();
			y += row_height + vertical_spacing_;
			row_height = 0;
		}
		if (apply)
			item->setGeometry(QRect(QPoint(x, y), hint));
		x += hint.width() + horizontal_spacing_;
		row_height = std::max(row_height, hint.height());
	}
	return y + row_height - rect.y() + margins.bottom();
}
