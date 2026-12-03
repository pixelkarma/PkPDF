#pragma once

#include <QStringList>

namespace ViewerSettings {

struct Preferences {
    bool saveRecentDocuments = true;
    bool warnOnOpen = true;
    bool warnOnSave = true;
};

Preferences loadPreferences();
void savePreferences(const Preferences &preferences);

QStringList recentDocuments();
void rememberDocument(const QString &path);
void clearRecentDocuments();

} // namespace ViewerSettings
