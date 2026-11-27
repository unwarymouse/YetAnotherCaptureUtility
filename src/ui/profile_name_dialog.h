// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QStringList>

class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;

// File > Profile > Save As... and Rename... (plan 25): one field, "Profile &name:", and OK and Cancel. OK with a bad name keeps the
// dialog open and shows the reason under the field, as the field's accessible description (core/profiles.h, CheckProfileName).
class ProfileNameDialog : public QDialog {
	Q_OBJECT
public:
	// existing: the names the new one must not match, capitals not counted.
	ProfileNameDialog(const QString &title, const QString &name, const QStringList &existing, QWidget *parent);
	QString name() const; // the typed text without its leading spaces (ProfileNameFromText)
	QLineEdit *nameEdit() const { return edit_; }
	QLabel *reasonLabel() const { return reason_; }
	QPushButton *okButton() const;
	void accept() override;

private:
	QStringList existing_;
	QLineEdit *edit_ = nullptr;
	QLabel *reason_ = nullptr;
	QDialogButtonBox *buttons_ = nullptr;
};
