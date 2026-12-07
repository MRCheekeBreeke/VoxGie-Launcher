#pragma once
#include <QString>
#include <QStringList>
class DataConfig {
public:
    explicit DataConfig(QString path);
    // Missing config means use fallback. Invalid config is never replaced implicitly.
    bool load(const QString &fallback, QString *dataRoot, QString *error, QString *theme = nullptr, QString *seenNotes = nullptr, bool *darkTheme = nullptr, bool *showChangelog = nullptr, QStringList *hiddenPrompts = nullptr) const;
    bool save(const QString &dataRoot, QString *error) const;
    bool saveSeenNotes(const QString &fallback, const QString &version, QString *error) const;
    bool saveAppearance(const QString &fallback, bool darkTheme, bool showChangelog, QString *error) const;
    bool saveHiddenPrompts(const QString &fallback, const QStringList &hidden, QString *error) const;
    bool saveTheme(const QString &fallback, const QString &theme, QString *error) const;
private:
    bool write(const QString &dataRoot, const QString &theme, const QString &seenNotes, bool darkTheme, bool showChangelog, const QStringList &hiddenPrompts, QString *error) const;
    QString path_;
};
