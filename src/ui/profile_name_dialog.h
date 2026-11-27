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
	// Checks (plan 25): the refusal's warning box is not opened but recorded ("<title>: <reason>"), so it never shows in front of
	// the owner. MainWindow sets it for a check's window.
	void setRecordWarningsForCheck(bool record) { record_warnings_ = record; }
	QStringList warningsForCheck() const { return warnings_for_check_; }

private:
	QStringList existing_;
	bool record_warnings_ = false;
	QStringList warnings_for_check_;
	QLineEdit *edit_ = nullptr;
	QLabel *reason_ = nullptr;
	QDialogButtonBox *buttons_ = nullptr;
};
