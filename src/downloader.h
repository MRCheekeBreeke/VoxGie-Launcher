#pragma once
#include "releases.h"
#include <QCryptographicHash>
#include <QObject>
#include <QTimer>
class QNetworkAccessManager;
class QNetworkReply;
class QTemporaryFile;

// Exactly one download at a time. Only takeFile() transfers cleanup responsibility.
class Downloader : public QObject {
    Q_OBJECT
public:
    explicit Downloader(QNetworkAccessManager *manager = nullptr, QObject *parent = nullptr);
    ~Downloader() override;
    bool start(const Release &release, const QString &tempDirectory, QString *error);
    bool startLauncher(const Release &release, const QString &repository, const QString &tempDirectory, QString *error);
    void cancel();
    QString takeFile();
    bool busy() const { return active_; }
    void setTimeouts(int idleMs, int totalMs);
signals:
    void progress(qint64 received, qint64 total);
    void completed(bool githubDigestChecked);
    void failed(QString reason);
private:
    bool startAsset(const Asset &asset, const QString &tempDirectory, QString *error);
    void request(const QUrl &url);
    void consume();
    void finishReply();
    void fail(const QString &reason);
    QNetworkAccessManager *manager_;
    QNetworkReply *reply_ = nullptr;
    QTemporaryFile *file_ = nullptr;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    QTimer idle_, total_;
    Asset asset_;
    qint64 received_ = 0;
    int redirects_ = 0, idleMs_ = 30000, totalMs_ = 300000;
    bool active_ = false, complete_ = false;
    QString abortReason_;
};
