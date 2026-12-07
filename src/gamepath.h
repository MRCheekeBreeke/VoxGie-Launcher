#pragma once
#include <QString>
#include <memory>
#include <vector>

// Provides ASCII-only paths to games that interpret argv using a Windows codepage.
// The real directories remain in place; mappings live until the child exits.
class GamePaths {
public:
    GamePaths();
    ~GamePaths();
    bool prepare(const QString &world, const QString &settings, QString *gameWorld, QString *gameSettings, QString *error);
private:
#ifdef Q_OS_WIN
    struct Mapping { QString device; QString target; };
    std::vector<Mapping> mappings_;
    bool mapDirectory(const QString &path, QString *alias, QString *error);
#endif
};
