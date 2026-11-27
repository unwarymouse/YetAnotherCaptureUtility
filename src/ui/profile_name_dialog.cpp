// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/profile_name_dialog.h"
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include "core/profiles.h"

ProfileNameDialog::ProfileNameDialog(const QString &title, const QString &name, const QStringList &existing, QWidget *parent)
	: QDialog(parent), existing_(existing)
{
	setObjectName(QStringLiteral("profileNameDialog"));
	setWindowTitle(title);
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(yavcu::ProfileNameLabel(), this);
	edit_ = new QLineEdit(name, this);
	edit_->setObjectName(QStringLiteral("profileName"));
	edit_->setAccessibleName(tr("Profile name"));
	label->setBuddy(edit_); // Alt+N
	// The reason a name is refused: shown under the field and given to it as its accessible description.
	reason_ = new QLabel(this);
	reason_->setObjectName(QStringLiteral("profileNameReason"));
	reason_->setWordWrap(true);
	reason_->setVisible(false);
	buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(label);
	layout->addWidget(edit_);
	layout->addWidget(reason_);
	layout->addWidget(buttons_);
	edit_->selectAll();
	edit_->setFocus();
}

QString ProfileNameDialog::name() const
{
	return yavcu::ProfileNameFromText(edit_->text());
}

QPushButton *ProfileNameDialog::okButton() const
{
	return buttons_->button(QDialogButtonBox::Ok);
}

void ProfileNameDialog::accept()
{
	const QString reason = yavcu::CheckProfileName(name(), existing_);
	reason_->setText(reason);
	reason_->setVisible(!reason.isEmpty());
	edit_->setAccessibleDescription(reason);
	if (!reason.isEmpty()) {
		// A screen reader does not read a description change of the field that has the focus: the reason is also given in a
		// warning box titled as the dialog (the owner's preference: a box, no announcement). Then the focus is back in the
		// field with its text selected, for typing another name.
		if (record_warnings_)
			warnings_for_check_ << QStringLiteral("%1: %2").arg(windowTitle(), reason);
		else
			QMessageBox::warning(this, windowTitle(), reason);
		edit_->setFocus();
		edit_->selectAll();
		return;
	}
	QDialog::accept();
}
