// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/profiles.h"
#include <QJsonDocument>
#include <QJsonParseError>
#include <QList>
#include <algorithm>

namespace yavcu {
namespace {

struct KeyLine {
	QString section; // lower case, as the settings' reader keeps it
	QString key;     // lower case
	QString line;    // the trimmed "key=value" line
};

// The lines before the first section header (the header comment, kept as they are) and the key lines with their sections, read
// as the settings' reader reads them: trimmed, "[name]" a section ("?" for a header without ']'), "key=value" a key; comments,
// empty lines and other lines inside the sections are left out.
void SplitIni(const QByteArray &text, QStringList *header, QList<KeyLine> *keys)
{
	QString all = QString::fromUtf8(text);
	if (all.startsWith(QChar(0xFEFF)))
		all.remove(0, 1);
	QString section;
	bool in_header = true;
	for (const QString &raw : all.split(QLatin1Char('\n'))) {
		const QString line = raw.trimmed();
		if (line.startsWith(QLatin1Char('['))) {
			in_header = false;
			section = line.endsWith(QLatin1Char(']')) ? line.mid(1, line.size() - 2).trimmed().toLower() : QStringLiteral("?");
			continue;
		}
		if (in_header) {
			header->append(raw);
			continue;
		}
		if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('#')))
			continue;
		const qsizetype equals = line.indexOf(QLatin1Char('='));
		if (equals <= 0)
			continue;
		keys->append({section, line.left(equals).trimmed().toLower(), line});
	}
}

// The header, then the key lines, a "\n[section]\n" before each run of one section.
QByteArray JoinIni(const QStringList &header, const QList<KeyLine> &keys)
{
	QString out = header.join(QLatin1Char('\n'));
	if (!out.isEmpty() && !out.endsWith(QLatin1Char('\n')))
		out += QLatin1Char('\n');
	QString section;
	bool first = true;
	for (const KeyLine &k : keys) {
		if (first || k.section != section) {
			out += QStringLiteral("\n[%1]\n").arg(k.section);
			section = k.section;
			first = false;
		}
		out += k.line + QLatin1Char('\n');
	}
	return out.toUtf8();
}

QString MenuEscaped(QString name)
{
	return name.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

} // namespace

bool IsPcKey(const QString &section, const QString &key)
{
	const QString s = section.trimmed().toLower();
	const QString k = key.trimmed().toLower();
	if (s == QLatin1String("profiles") || k.endsWith(QLatin1String("_notice_shown")))
		return true;
	static const QStringList pc = {
		QStringLiteral("view.window_geometry"),       QStringLiteral("preview.window_geometry"),
		QStringLiteral("filters.video_window_geometry"), QStringLiteral("filters.audio_window_geometry"),
		QStringLiteral("preview.initialized"),        QStringLiteral("plugins.crashed"),
		QStringLiteral("filters.crashed"),            QStringLiteral("plugins.off"),
		QStringLiteral("reshade.last_folder"),
	};
	return pc.contains(s + QLatin1Char('.') + k);
}

QByteArray ProfileText(const QByteArray &settings_text)
{
	QStringList header;
	QList<KeyLine> keys;
	SplitIni(settings_text, &header, &keys);
	QList<KeyLine> kept;
	for (const KeyLine &k : keys)
		if (!IsPcKey(k.section, k.key))
			kept.append(k);
	return JoinIni(header, kept);
}

QByteArray MergeProfile(const QByteArray &working_text, const QByteArray &profile_text)
{
	QStringList header, unused;
	QList<KeyLine> working, profile;
	SplitIni(working_text, &header, &working);
	SplitIni(profile_text, &unused, &profile);
	QList<KeyLine> merged;
	for (const KeyLine &k : profile)
		if (!IsPcKey(k.section, k.key))
			merged.append(k);
	for (const KeyLine &k : working)
		if (IsPcKey(k.section, k.key))
			merged.append(k);
	return JoinIni(header, merged);
}

bool SameFilters(const QByteArray &a, const QByteArray &b)
{
	auto parse = [](const QByteArray &text, bool *ok) {
		const QByteArray t = text.trimmed().isEmpty() ? QByteArray("{\"filters\": []}") : text;
		QJsonParseError error;
		const QJsonDocument doc = QJsonDocument::fromJson(t, &error);
		*ok = error.error == QJsonParseError::NoError;
		return doc;
	};
	bool a_ok = false, b_ok = false;
	const QJsonDocument da = parse(a, &a_ok);
	const QJsonDocument db = parse(b, &b_ok);
	if (!a_ok || !b_ok)
		return a == b;
	return da == db;
}

bool ProfileDiffers(const Settings &working, const QByteArray &working_filters, const QByteArray &profile_settings,
		    const QByteArray &profile_filters)
{
	const QByteArray now = SettingsText(SettingsFromText(SettingsText(working)));
	const QByteArray loaded = SettingsText(SettingsFromText(MergeProfile(now, profile_settings)));
	return now != loaded || !SameFilters(working_filters, profile_filters);
}

QString CheckProfileName(const QString &name, const QStringList &existing)
{
	if (name.trimmed().isEmpty())
		return QStringLiteral("Enter a name.");
	static const QString bad = QStringLiteral("\\/:*?\"<>|");
	for (const QChar c : name)
		if (c.unicode() < 0x20 || bad.contains(c))
			return QStringLiteral("A name cannot contain \\ / : * ? \" < > |.");
	static const QStringList reserved = {
		QStringLiteral("CON"),  QStringLiteral("PRN"),  QStringLiteral("AUX"),  QStringLiteral("NUL"),
		QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"), QStringLiteral("COM5"),
		QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"), QStringLiteral("COM9"),
		QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"), QStringLiteral("LPT4"), QStringLiteral("LPT5"),
		QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"), QStringLiteral("LPT9"),
	};
	// Windows keeps these names with any extension: the part before the first dot, its trailing spaces taken off.
	QString base = name.section(QLatin1Char('.'), 0, 0);
	while (base.endsWith(QLatin1Char(' ')))
		base.chop(1);
	if (reserved.contains(base.toUpper()))
		return QStringLiteral("%1 is a name Windows keeps for itself.").arg(name);
	if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
		return QStringLiteral("A name cannot end with a dot or a space.");
	if (name != name.trimmed()) // a no-break or ideographic space: kept in the folder name, but the saved current name is trimmed
		return QStringLiteral("A name cannot start or end with a space.");
	for (const QString &other : existing)
		if (other.compare(name, Qt::CaseInsensitive) == 0)
			return QStringLiteral("A profile named %1 already exists.").arg(name);
	return QString();
}

QString ProfileNameFromText(const QString &typed)
{
	qsizetype first = 0;
	while (first < typed.size() && (typed[first] == QLatin1Char(' ') || typed[first] == QLatin1Char('\t')))
		++first;
	return typed.mid(first);
}

QStringList SortProfileNames(QStringList names)
{
	std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
		const int c = a.compare(b, Qt::CaseInsensitive);
		return c != 0 ? c < 0 : a < b;
	});
	return names;
}

QString ProfileMenuText() { return QStringLiteral("&Profile"); }
QString ProfileStatusTip()
{
	return QStringLiteral("Named sets of all the settings and filters. Loading a profile starts the program again.");
}
QString ProfileEntryText(int number, const QString &name, bool unsaved)
{
	return (number <= 9 ? QStringLiteral("&") : QString()) + QString::number(number) + QLatin1Char(' ') + MenuEscaped(name) +
	       (unsaved ? QStringLiteral(" *") : QString());
}
QString ProfileEntryObjectName(int number) { return QStringLiteral("profile%1").arg(number); }
QString NoProfilesText() { return QStringLiteral("No profiles"); }
QString ProfileSaveText() { return QStringLiteral("&Save"); }
QString ProfileSaveAsText() { return QStringLiteral("Save &As..."); }
QString ProfileRenameText() { return QStringLiteral("&Rename..."); }
QString ProfileDeleteText() { return QStringLiteral("&Delete..."); }
QString ProfileWindowTitle(const QString &name, bool unsaved)
{
	const QString program = QStringLiteral("Yet Another Video Capture Utility");
	if (name.isEmpty())
		return program;
	return program + QStringLiteral(" - ") + name + (unsaved ? QStringLiteral(" *") : QString());
}
QString ProfileSaveAsTitle() { return QStringLiteral("Save Profile As"); }
QString ProfileRenameTitle() { return QStringLiteral("Rename Profile"); }
QString ProfileNameLabel() { return QStringLiteral("Profile &name:"); }
QString ProfileQuestionTitle() { return QStringLiteral("Profile"); }
QString ProfileChangesQuestion(const QString &name) { return QStringLiteral("Save the changes to profile %1?").arg(name); }
QString ProfileReplaceQuestion(const QString &name)
{
	return QStringLiteral("Replace the current settings and filters with profile %1?").arg(name);
}
QString ProfileDeleteTitle() { return QStringLiteral("Delete Profile"); }
QString ProfileDeleteQuestion(const QString &name)
{
	return QStringLiteral("Delete the profile %1? Its saved settings and filters are removed.").arg(name);
}
QString ProfileLoadFailedNotice(const QString &name, const QString &reason)
{
	return QStringLiteral("The profile %1 could not be loaded: %2.").arg(name, reason);
}
QString ProfileSaveFailedNotice(const QString &name, const QString &reason)
{
	return QStringLiteral("The profile %1 could not be saved: %2.").arg(name, reason);
}
QString ProfileRenameFailedNotice(const QString &from, const QString &to)
{
	return QStringLiteral("The profile %1 could not be renamed to %2.").arg(from, to);
}
QString ProfileDeleteFailedNotice(const QString &name) { return QStringLiteral("The profile %1 could not be deleted.").arg(name); }
QString ProfileRestartFailedText(const QString &name)
{
	return QStringLiteral("The program could not be started again. Start it again yourself to use the profile %1.").arg(name);
}
QString ProfileSavedMessage(const QString &name) { return QStringLiteral("Profile %1 saved").arg(name); }
QString ProfileRenamedMessage(const QString &name) { return QStringLiteral("Profile renamed to %1").arg(name); }
QString ProfileDeletedMessage(const QString &name) { return QStringLiteral("Profile %1 deleted").arg(name); }
QString ProfileNoSavingReason() { return QStringLiteral("the settings cannot be saved in this run"); }
QString ProfileNoFiltersReason() { return QStringLiteral("the filters cannot be saved in this run"); }
QString ProfileWriteFailedReason() { return QStringLiteral("the program's settings or filters could not be written"); }
QString ProfileFiltersTextFailedReason() { return QStringLiteral("the filters could not be written"); }

} // namespace yavcu
