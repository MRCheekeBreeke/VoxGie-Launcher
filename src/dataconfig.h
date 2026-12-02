#pragma once
#include <QString>
class DataConfig {
public:
    explicit DataConfig(QString path);
    // Missing config means use fallback. Invalid config is never replaced implicitly.
    bool load(const QString &fallback, QString *dataRoot, QString *error) const;
    bool save(const QString &dataRoot, QString *error) const;
private:
    QString path_;
};
