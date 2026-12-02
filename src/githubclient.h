#pragma once
#include "releases.h"
#include <QByteArray>
#include <QJsonArray>
#include <QObject>
#include <QTimer>
class QNetworkAccessManager;
class QNetworkReply;

// Manager can be supplied by tests; ownership stays with caller.
class GithubClient : public QObject {
    Q_OBJECT
public:
    explicit GithubClient(QNetworkAccessManager *manager = nullptr, QObject *parent = nullptr);
    ~GithubClient() override;
    void setRepository(const QString &repository);
    // The launcher updater uses GitHub's explicit Latest endpoint; the game
    // catalogue retains its complete paginated releases list.
    void setLatestOnly(bool latest);
    void refresh();
    void cancel();
    // Configure before refresh; useful for constrained networks and deterministic tests.
    void setTimeouts(int pageMs, int totalMs);
    bool busy() const { return active_; }
signals:
    void completed(QJsonArray raw, QVector<Release> releases);
    void failed(QString message);
    void progress(int page);
private:
    void requestPage();
    void finishPage();
    void fail(const QString &message);
    QNetworkAccessManager *manager_;
    QString repository_ = QStringLiteral("MRCheekeBreeke/VoxGie");
    QNetworkReply *reply_ = nullptr;
    QTimer pageTimer_, totalTimer_;
    QByteArray buffer_;
    QJsonArray pages_;
    int page_ = 0;
    qsizetype totalBytes_ = 0;
    int pageTimeoutMs_ = 30000, totalTimeoutMs_ = 180000;
    bool active_ = false;
    bool latestOnly_ = false;
    QString abortReason_;
};
