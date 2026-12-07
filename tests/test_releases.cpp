#include "releases.h"
#include "cache.h"
#include "githubclient.h"
#include "downloader.h"
#include "updatecheck.h"
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQueue>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <cstring>

static QJsonObject release(const QString &tag, bool pre = false, QString date = "2024-01-01T00:00:00Z") {
    return {{"tag_name", tag}, {"name", tag}, {"prerelease", pre}, {"published_at", date}, {"assets", QJsonArray{}}};
}
struct Response {
    Response(QByteArray data = {}, int status = 200, QNetworkReply::NetworkError error = QNetworkReply::NoError,
             bool pending = false, QByteArray remaining = {}, QUrl redirect = {})
        : data(std::move(data)), status(status), error(error), pending(pending), remaining(std::move(remaining)), redirect(std::move(redirect)) {}
    QByteArray data; int status; QNetworkReply::NetworkError error; bool pending; QByteArray remaining; QUrl redirect;
};
class FakeReply : public QNetworkReply {
public:
    FakeReply(const QNetworkRequest &req, Response response, QObject *parent) : QNetworkReply(parent), response_(std::move(response)) {
        setRequest(req); setUrl(req.url()); open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        if (response_.status) setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response_.status);
        if (!response_.redirect.isEmpty()) setAttribute(QNetworkRequest::RedirectionTargetAttribute, response_.redirect);
        if (!response_.remaining.isEmpty()) setRawHeader("X-RateLimit-Remaining", response_.remaining);
        if (!response_.pending) QTimer::singleShot(0, this, [this] { complete(); });
    }
    void abort() override {
        if (done_) return;
        setError(QNetworkReply::OperationCanceledError, "cancelled"); done_ = true; setFinished(true); emit finished();
    }
    qint64 bytesAvailable() const override { return response_.data.size() - pos_ + QNetworkReply::bytesAvailable(); }
protected:
    qint64 readData(char *data, qint64 maxlen) override {
        auto n = qMin(maxlen, qint64(response_.data.size() - pos_));
        if (n <= 0) return -1;
        memcpy(data, response_.data.constData() + pos_, size_t(n)); pos_ += n; return n;
    }
private:
    void complete() {
        if (done_) return;
        if (response_.error != QNetworkReply::NoError) setError(response_.error, "fake network error");
        emit readyRead();
        if (done_) return;
        done_ = true; setFinished(true); emit finished();
    }
    Response response_; qint64 pos_ = 0; bool done_ = false;
};
class FakeManager : public QNetworkAccessManager {
public:
    QQueue<Response> responses;
    QList<QUrl> urls;
protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &req, QIODevice *) override {
        urls.append(req.url());
        if (responses.isEmpty()) return new FakeReply(req, {"", 0, QNetworkReply::UnknownNetworkError}, this);
        return new FakeReply(req, responses.dequeue(), this);
    }
};
class Tests : public QObject {
    Q_OBJECT
private slots:
    void visibleTags() {
        QVERIFY(!isVisibleGameRelease("0.0.1"));
        QVERIFY(isVisibleGameRelease("0.0.10"));
        QVERIFY(isVisibleGameRelease("0.0.1a"));
        QVERIFY(isVisibleGameRelease("0.0.2"));
        for (const auto &tag : {QString("0.0.2"), QString("0.0.3"), QString("0.0.3a"), QString("0.0.4"), QString("0.0.4a"), QString("0.0.5"), QString("0.0.6")}) QVERIFY(isSupportedGameTag(tag));
        QVERIFY(!isSupportedGameTag("0.0.1")); QVERIFY(isSupportedGameTag("0.0.7")); QVERIFY(!isSupportedGameTag("0.0.8"));
        QVERIFY(usesLegacySingleWorld("0.0.6")); QVERIFY(!usesLegacySingleWorld("0.0.7")); QVERIFY(!usesLegacySingleWorld("0.0.8"));
    }
    void parsing() {
        QJsonArray a{release("0.0.3a", true), release("1.0", false, "2025-01-01T00:00:00Z")};
        QVector<Release> r; QString e;
        QVERIFY2(parseReleases(a, &r, &e), qPrintable(e));
        QCOMPARE(r.size(), 2); QCOMPARE(r[0].tag, QString("1.0")); QCOMPARE(r[1].tag, QString("0.0.3a")); QVERIFY(r[1].prerelease);
        auto withBody = release("body"); withBody.insert("body", QStringLiteral("## Новое\n- Исправление"));
        QVERIFY(parseReleases({withBody}, &r, &e)); QCOMPARE(r[0].body, QStringLiteral("## Новое\n- Исправление")); QVERIFY(!r[0].bodyTruncated);
        withBody.insert("body", QJsonValue::Null); QVERIFY(parseReleases({withBody}, &r, &e)); QVERIFY(r[0].body.isEmpty());
        withBody.insert("body", QString(140000, QLatin1Char('x'))); QVERIFY(parseReleases({withBody}, &r, &e)); QVERIFY(r[0].bodyTruncated); QCOMPARE(r[0].body.size(), 128 * 1024);
        withBody.insert("body", 42); QVERIFY(!parseReleases({withBody}, &r, &e));
        auto bad = release("x", false, "not-a-date"); QVERIFY(!parseReleases({bad}, &r, &e));
        bad = release("x"); bad.remove("assets"); QVERIFY(!parseReleases({bad}, &r, &e));
        bad = release("x\nunsafe"); QVERIFY(!parseReleases({bad}, &r, &e));
        QVERIFY(!parseReleases({release("same"), release("same")}, &r, &e));
        bad = release("x"); bad["assets"] = QJsonArray{QJsonObject{{"name", "a.zip"}, {"size", 2}, {"browser_download_url", "http://example.com/a.zip"}}};
        QVERIFY(!parseReleases({bad}, &r, &e));
    }
    void cache() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); ReleaseCache cache(dir.filePath(QString::fromUtf8("мир cache.json")));
        QJsonArray raw{release("0.0.3a", true)}; QString e; auto now = QDateTime::currentDateTimeUtc();
        QVERIFY2(cache.save(raw, now, &e), qPrintable(e));
        QJsonArray loaded; QDateTime at; QVERIFY2(cache.load(&loaded, &at, &e), qPrintable(e));
        QCOMPARE(loaded, raw); QCOMPARE(at.toSecsSinceEpoch(), now.toSecsSinceEpoch());
        QFile f(dir.filePath(QString::fromUtf8("мир cache.json"))); QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate)); f.write("broken"); f.close();
        QVERIFY(!cache.load(&loaded, &at, &e));
    }
    void pagination() {
        FakeManager m; QJsonArray page;
        for (int i = 0; i < 100; ++i) page.append(release(QString("tag-%1").arg(i)));
        m.responses.enqueue({QJsonDocument(page).toJson(QJsonDocument::Compact)});
        m.responses.enqueue({QJsonDocument(QJsonArray{release("0.0.3a", true)}).toJson(QJsonDocument::Compact)});
        GithubClient c(&m); QSignalSpy done(&c, &GithubClient::completed); QSignalSpy fail(&c, &GithubClient::failed);
        c.refresh(); QTRY_COMPARE(done.size(), 1); QCOMPARE(fail.size(), 0); QCOMPARE(m.urls.size(), 2);
        QVERIFY(m.urls[1].query().contains("page=2")); QCOMPARE(qvariant_cast<QJsonArray>(done[0][0]).size(), 101);
    }
    void errors() {
        for (auto response : {Response{"{}"}, Response{"[]", 403, QNetworkReply::ContentAccessDenied, false, "0"}, Response{"", 0, QNetworkReply::SslHandshakeFailedError}}) {
            FakeManager m; m.responses.enqueue(response); GithubClient c(&m); QSignalSpy done(&c, &GithubClient::completed); QSignalSpy fail(&c, &GithubClient::failed);
            c.refresh(); QTRY_COMPARE(fail.size(), 1); QCOMPARE(done.size(), 0); QVERIFY(!c.busy());
            if (response.status == 403) QVERIFY(fail[0][0].toString().contains(QStringLiteral("лимит")));
        }
    }
    void partialAndOversized() {
        QJsonArray page; for (int i = 0; i < 100; ++i) page.append(release(QString("t%1").arg(i)));
        FakeManager m; m.responses.enqueue({QJsonDocument(page).toJson(QJsonDocument::Compact)});
        m.responses.enqueue({"not json"});
        GithubClient c(&m); QSignalSpy done(&c, &GithubClient::completed); QSignalSpy fail(&c, &GithubClient::failed);
        c.refresh(); QTRY_COMPARE(fail.size(), 1); QCOMPARE(done.size(), 0);
        m.responses.enqueue({QByteArray(4 * 1024 * 1024 + 1, 'x')});
        c.refresh(); QTRY_COMPARE(fail.size(), 2); QCOMPARE(done.size(), 0);
    }
    void timeout() {
        FakeManager m; m.responses.enqueue({"", 200, QNetworkReply::NoError, true});
        GithubClient c(&m); c.setTimeouts(10, 1000); QSignalSpy fail(&c, &GithubClient::failed);
        c.refresh(); QTRY_COMPARE(fail.size(), 1);
        QVERIFY(fail[0][0].toString().contains(QStringLiteral("Время ожидания")));
        QVERIFY(!c.busy());
    }
    void launcherUpdates() {
        QVector<Release> versions; Release r; r.tag = "v1.2.0"; versions << r;
        r.tag = "2.0.0"; r.prerelease = true; versions << r;
        r.tag = "0.0.3a"; r.prerelease = false; versions << r;
        Release out; QString error;
        QVERIFY(latestStableLauncherUpdate(versions, "0.1.0", &out, &error)); QCOMPARE(out.tag, QString("v1.2.0"));
        QVERIFY(!latestStableLauncherUpdate(versions, "1.2.0", &out, &error)); QVERIFY(error.isEmpty());
        QVERIFY(!latestStableLauncherUpdate(versions, "bad", &out, &error)); QVERIFY(!error.isEmpty());
        FakeManager m; m.responses.enqueue({"[]"}); GithubClient c(&m); c.setRepository("MRCheekeBreeke/VoxGie-Launcher");
        QSignalSpy done(&c, &GithubClient::completed); c.refresh(); QTRY_COMPARE(done.size(), 1);
        QVERIFY(m.urls[0].path().contains("VoxGie-Launcher"));
        FakeManager latest; latest.responses.enqueue({QJsonDocument(release("0.1.2")).toJson(QJsonDocument::Compact)});
        GithubClient latestClient(&latest); latestClient.setRepository("MRCheekeBreeke/VoxGie-Launcher"); latestClient.setLatestOnly(true);
        QSignalSpy latestDone(&latestClient, &GithubClient::completed), latestFailed(&latestClient, &GithubClient::failed);
        latestClient.refresh(); QTRY_COMPARE(latestDone.size(), 1); QCOMPARE(latestFailed.size(), 0);
        QCOMPARE(latest.urls[0].path(), QString("/repos/MRCheekeBreeke/VoxGie-Launcher/releases/latest"));
        const auto fetched = qvariant_cast<QVector<Release>>(latestDone[0][1]);
        QCOMPARE(fetched.size(), 1); QCOMPARE(fetched[0].tag, QString("0.1.2"));
        QVERIFY(latestStableLauncherUpdate(fetched, "0.1.1", &out, &error));
        latest.responses.enqueue({"[]"}); latestClient.refresh(); QTRY_COMPARE(latestFailed.size(), 1);
        latest.responses.enqueue({"{}", 404, QNetworkReply::ContentNotFoundError}); latestClient.refresh(); QTRY_COMPARE(latestFailed.size(), 2);
    }
    void download() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        Release r; r.tag = "0.0.3a"; Asset a; a.name = "VoxGie-0.0.3a-windows-x64.zip";
        a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie/releases/download/0.0.3a/VoxGie-0.0.3a-windows-x64.zip");
        a.size = 4; a.digest = "sha256:" + QCryptographicHash::hash("test", QCryptographicHash::Sha256).toHex(); r.assets = {a};
        FakeManager m; Response redirect; redirect.status = 302; redirect.redirect = QUrl("https://release-assets.githubusercontent.com/blob?signature=redacted");
        m.responses.enqueue(redirect); m.responses.enqueue({"test"}); Downloader d(&m); QString error;
        QSignalSpy ok(&d, &Downloader::completed), fail(&d, &Downloader::failed);
        QVERIFY2(d.start(r, dir.path(), &error), qPrintable(error)); QTRY_COMPARE(ok.size(), 1);
        QVERIFY(ok[0][0].toBool()); QCOMPARE(m.urls.size(), 2); QString path = d.takeFile();
        QFile f(path); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("test")); f.close(); QVERIFY(f.remove());
        m.responses.enqueue({"bad!"}); QVERIFY(d.start(r, dir.path(), &error)); QTRY_COMPARE(fail.size(), 1); QVERIFY(d.takeFile().isEmpty());
        m.responses.enqueue({"tes"}); QVERIFY(d.start(r, dir.path(), &error)); QTRY_COMPARE(fail.size(), 2);
        m.responses.enqueue({"testX"}); QVERIFY(d.start(r, dir.path(), &error)); QTRY_COMPARE(fail.size(), 3);
        redirect.redirect = QUrl("https://evil.example/file"); m.responses.enqueue(redirect);
        QVERIFY(d.start(r, dir.path(), &error)); QTRY_COMPARE(fail.size(), 4);
        m.responses.enqueue({"", 200, QNetworkReply::NoError, true}); QVERIFY(d.start(r, dir.path(), &error)); d.cancel(); QTRY_COMPARE(fail.size(), 5);
        d.setTimeouts(10, 1000); m.responses.enqueue({"", 200, QNetworkReply::NoError, true});
        QVERIFY(d.start(r, dir.path(), &error)); QTRY_COMPARE(fail.size(), 6);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 0);
    }
    void launcherDownload() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); Release r; r.tag = "0.1.4";
        Asset a; a.name = "VoxGie-Launcher-0.1.4-windows-x64.zip";
        a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie-Launcher/releases/download/0.1.4/" + a.name);
        a.size = 4; a.digest = "sha256:" + QCryptographicHash::hash("test", QCryptographicHash::Sha256).toHex(); r.assets = {a};
        FakeManager m; Response redirect; redirect.status = 302; redirect.redirect = QUrl("https://objects.githubusercontent.com/blob?sig=redacted");
        m.responses.enqueue(redirect); m.responses.enqueue({"test"}); Downloader d(&m); QString error;
        QSignalSpy done(&d, &Downloader::completed), fail(&d, &Downloader::failed);
        QVERIFY2(d.startLauncher(r, "MRCheekeBreeke/VoxGie-Launcher", dir.path(), &error), qPrintable(error));
        QTRY_COMPARE(done.size(), 1); QVERIFY(done[0][0].toBool()); auto path = d.takeFile(); QVERIFY(QFile::remove(path));
        m.responses.enqueue({"bad!"}); QVERIFY(d.startLauncher(r, "MRCheekeBreeke/VoxGie-Launcher", dir.path(), &error));
        QTRY_COMPARE(fail.size(), 1); QVERIFY(d.takeFile().isEmpty());
        r.assets[0].digest.clear(); QVERIFY(!d.startLauncher(r, "MRCheekeBreeke/VoxGie-Launcher", dir.path(), &error));
    }
    void cancellationAndClose() {
        FakeManager m; m.responses.enqueue({"", 200, QNetworkReply::NoError, true});
        GithubClient c(&m); QSignalSpy fail(&c, &GithubClient::failed); c.refresh(); QVERIFY(c.busy()); c.cancel();
        QTRY_COMPARE(fail.size(), 1); QVERIFY(!c.busy());
        m.responses.enqueue({"", 200, QNetworkReply::NoError, true});
        auto *closing = new GithubClient(&m); closing->refresh(); delete closing; QCoreApplication::processEvents();
    }
};
QTEST_GUILESS_MAIN(Tests)
#include "test_releases.moc"
