#include "viewer_settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace {

constexpr auto recentDocumentsKey = "recentDocuments";
constexpr auto saveRecentDocumentsKey = "saveRecentDocuments";
constexpr auto warnOnOpenKey = "warnAnnotationsOnOpen";
constexpr auto warnOnSaveKey = "warnAnnotationsOnSave";
constexpr qsizetype recentDocumentLimit = 10;

QSettings viewerSettings()
{
#ifdef Q_OS_HAIKU
    const auto directory = QDir::home().filePath(QStringLiteral("config/settings/PkPDF"));
#else
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
#endif
    const auto path = QDir(directory).filePath(QStringLiteral("settings.ini"));
    if (!QFile::exists(path)) {
        const auto legacy = QFileInfo(directory).dir().filePath(QStringLiteral("PDF Viewer/settings.ini"));
        if (QFile::exists(legacy) && QDir().mkpath(directory))
            QFile::copy(legacy, path);
    }
    return QSettings(path, QSettings::IniFormat);
}

bool savesRecentDocuments(const QSettings &settings)
{
    return settings.value(QLatin1String(saveRecentDocumentsKey), true).toBool();
}

} // namespace

namespace ViewerSettings {

Preferences loadPreferences()
{
    const auto settings = viewerSettings();
    return {
        savesRecentDocuments(settings),
        settings.value(QLatin1String(warnOnOpenKey), true).toBool(),
        settings.value(QLatin1String(warnOnSaveKey), true).toBool()
    };
}

void savePreferences(const Preferences &preferences)
{
    auto settings = viewerSettings();
    settings.setValue(QLatin1String(saveRecentDocumentsKey), preferences.saveRecentDocuments);
    settings.setValue(QLatin1String(warnOnOpenKey), preferences.warnOnOpen);
    settings.setValue(QLatin1String(warnOnSaveKey), preferences.warnOnSave);
    if (!preferences.saveRecentDocuments)
        settings.remove(QLatin1String(recentDocumentsKey));
}

QStringList recentDocuments()
{
    const auto settings = viewerSettings();
    if (!savesRecentDocuments(settings))
        return {};
    return settings.value(QLatin1String(recentDocumentsKey)).toStringList();
}

void rememberDocument(const QString &path)
{
    auto settings = viewerSettings();
    if (!savesRecentDocuments(settings))
        return;

    const QFileInfo file(path);
    const auto canonicalPath = file.canonicalFilePath();
    const auto entry = canonicalPath.isEmpty() ? file.absoluteFilePath() : canonicalPath;
    auto recent = settings.value(QLatin1String(recentDocumentsKey)).toStringList();
    recent.removeAll(entry);
    recent.prepend(entry);
    if (recent.size() > recentDocumentLimit)
        recent.resize(recentDocumentLimit);
    settings.setValue(QLatin1String(recentDocumentsKey), recent);
}

void clearRecentDocuments()
{
    auto settings = viewerSettings();
    settings.remove(QLatin1String(recentDocumentsKey));
}

} // namespace ViewerSettings
