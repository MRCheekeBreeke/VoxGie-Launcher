#pragma once
#include "installstore.h"
#include "gamepath.h"
#include <QObject>
#include <QProcess>
#include <memory>

// A verified lease must remain alive for the entire process, preventing
// concurrent replacement. A per-world or per-catalog lock covers other launchers.
class GameProcess : public QObject {
    Q_OBJECT
public:
    explicit GameProcess(QObject *parent = nullptr);
    bool start(std::shared_ptr<VerifiedInstall> verified, const QString &worldsRoot,
               const QString &settings, QString *error);
    bool busy() const { return process_.state() != QProcess::NotRunning; }
signals:
    void started();
    void finished(int exitCode, bool crashed, QString errorOutput);
    void failed(QString reason);
private:
    void releaseLocks();
    QProcess process_;
    std::shared_ptr<VerifiedInstall> verified_;
    std::unique_ptr<QLockFile> worldLock_;
    std::unique_ptr<GamePaths> paths_;
    QByteArray errorTail_;
};
