#pragma once
#include <QString>
class DataConfig {
public:
    explicit DataConfig(QString path);
    // Missing config means use fallback. Invalid config is never replaced implicitly.
    bool load(const QString &fallback, QString *dataRoot, QString *error, QString *theme = nullptr) const;
    bool save(const QString &dataRoot, QString *error) const;
    bool saveTheme(const QString &fallback, const QString &theme, QString *error) const;
private:
    bool write(const QString &dataRoot, const QString &theme, QString *error) const;
    QString path_;
};
