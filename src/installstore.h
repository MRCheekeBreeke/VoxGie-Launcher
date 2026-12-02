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
    QString root_;
};
