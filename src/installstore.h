#pragma once
#include "releases.h"
#include "zipstage.h"
#include <atomic>
#include <functional>
#include <memory>
#include <QLockFile>

struct VerifiedInstall {
    QString tag;
    QString executable;
    std::unique_ptr<QLockFile> lock;
};
// Creates only new directories, rejecting existing symbolic links/reparse points.
bool ensureDataDirectory(const QString &path);
bool safeExistingDataPath(const QString &path);

// Stores ONLY game files. Worlds/configuration must live outside this root.
// Methods are synchronous; the UI must call them on a worker thread.
class InstallStore {
public:
    explicit InstallStore(QString root);
    // Game files live in <launcherDir>/versions; transaction files are kept in
    // its .launcher subdirectory on the same volume for safe renames.
    static InstallStore portable(const QString &launcherDir);
    // Prefer a portable installation; retain access to an existing previous
    // data-directory installation without silently moving or deleting it.
    static InstallStore forExisting(const QString &launcherDir, const QString &dataRoot, const QString &tag);
    QString temporaryPath() const;
    bool initialize(QString *error) const;
    bool install(const Release &release, const QString &archive, QString *error,
                 const std::atomic_bool *cancel = nullptr,
                 std::function<void(int,int)> progress = {}) const;
    bool removeVersion(const QString &tag, QString *error) const;
    bool verify(const QString &tag, QString *exePath, QString *error) const;
    std::shared_ptr<VerifiedInstall> acquireVerified(const QString &tag, QString *error) const;
    QString versionPath(const QString &tag) const;
    QVector<Release> localReleases() const;
private:
    InstallStore(QString root, QString versions);
    QString root_;
    QString versions_;
};
