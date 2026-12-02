#include "downloader.h"
#include "assetselection.h"
#include <QDir>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTemporaryFile>

namespace {
bool allowedRedirect(const QUrl &u) {
    const auto host = u.host().toLower();
    return u.isValid() && u.scheme() == "https" && u.userInfo().isEmpty() && u.port() == -1 && !u.hasFragment() &&
        (host == "github.com" || host == "release-assets.githubusercontent.com" || host == "objects.githubusercontent.com");
}
}
Downloader::Downloader(QNetworkAccessManager *manager, QObject *parent) : QObject(parent), manager_(manager ? manager : new QNetworkAccessManager(this)) {
    idle_.setSingleShot(true); total_.setSingleShot(true);
    connect(&idle_, &QTimer::timeout, this, [this] { if (reply_) { abortReason_ = QStringLiteral("Истекло время ожидания загрузки"); reply_->abort(); } });
    connect(&total_, &QTimer::timeout, this, [this] { if (reply_) { abortReason_ = QStringLiteral("Истекло общее время загрузки"); reply_->abort(); } });
}
Downloader::~Downloader() {
    if (reply_) { disconnect(reply_, nullptr, this, nullptr); reply_->abort(); reply_->deleteLater(); }
}
void Downloader::setTimeouts(int idleMs, int totalMs) {
    if (!active_ && idleMs > 0 && totalMs > 0) { idleMs_ = idleMs; totalMs_ = totalMs; }
}
bool Downloader::start(const Release &r, const QString &dir, QString *error) {
    Asset a;
    if (!selectWindowsAsset(r, &a, error)) return false;
    return startAsset(a, dir, error);
}
bool Downloader::startLauncher(const Release &r, const QString &repository, const QString &dir, QString *error) {
    Asset a;
    if (!selectLauncherAsset(r, repository, &a, error)) return false;
    return startAsset(a, dir, error);
}
bool Downloader::startAsset(const Asset &a, const QString &dir, QString *error) {
    if (active_) { if (error) *error = QStringLiteral("Загрузка уже выполняется"); return false; }
    if (!QDir(dir).exists()) { if (error) *error = QStringLiteral("Временный каталог недоступен"); return false; }
    delete file_; file_ = new QTemporaryFile(QDir(dir).filePath("voxgie-download-XXXXXX.zip"), this);
    if (!file_->open()) { if (error) *error = QStringLiteral("Не удалось создать временный файл"); delete file_; file_ = nullptr; return false; }
    asset_ = a; received_ = 0; redirects_ = 0; hash_.reset(); abortReason_.clear(); active_ = true; complete_ = false;
    total_.start(totalMs_); request(a.url); return true;
}
void Downloader::request(const QUrl &url) {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "VoxGie-Launcher/0.1");
    req.setRawHeader("Accept-Encoding", "identity");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    reply_ = manager_->get(req); reply_->setReadBufferSize(64 * 1024);
    connect(reply_, &QIODevice::readyRead, this, &Downloader::consume);
    connect(reply_, &QNetworkReply::finished, this, &Downloader::finishReply);
    idle_.start(idleMs_);
}
void Downloader::consume() {
    if (!reply_) return;
    auto status = reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200) { while (reply_ && reply_->bytesAvailable() > 0) reply_->read(65536); return; }
    while (reply_ && reply_->bytesAvailable() > 0) {
        auto data = reply_->read(qMin<qint64>(65536, asset_.size - received_ + 1));
        if (data.isEmpty()) break;
        if (received_ + data.size() > asset_.size) { abortReason_ = QStringLiteral("Размер загрузки превышает заявленный"); reply_->abort(); return; }
        if (file_->write(data) != data.size()) { abortReason_ = QStringLiteral("Ошибка записи временного файла"); reply_->abort(); return; }
        hash_.addData(data); received_ += data.size(); idle_.start(idleMs_);
        emit progress(received_, asset_.size);
    }
}
void Downloader::finishReply() {
    if (!reply_) return;
    consume();
    if (!reply_) return; // abort() may emit finished synchronously
    idle_.stop(); auto *r = reply_; reply_ = nullptr;
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto netError = r->error();
    const auto location = r->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    const auto url = r->url();
    r->deleteLater();
    if (!abortReason_.isEmpty()) { auto e = abortReason_; abortReason_.clear(); fail(e); return; }
    if (netError != QNetworkReply::NoError) { fail(QStringLiteral("Ошибка сети или TLS при загрузке")); return; }
    if (status >= 300 && status < 400) {
        auto next = url.resolved(location);
        if (location.isEmpty() || ++redirects_ > 5 || !allowedRedirect(next)) { fail(QStringLiteral("Небезопасное или избыточное перенаправление загрузки")); return; }
        request(next); return;
    }
    if (status != 200 || netError != QNetworkReply::NoError) { fail(QStringLiteral("Не удалось скачать архив (сеть/TLS или HTTP %1)").arg(status)); return; }
    if (received_ != asset_.size) { fail(QStringLiteral("Загрузка неполная: размер не совпадает")); return; }
    if (!asset_.digest.isEmpty() && hash_.result().toHex() != asset_.digest.mid(7).toLatin1().toLower()) {
        fail(QStringLiteral("SHA-256 архива не совпадает с GitHub")); return;
    }
    if (!file_->flush()) { fail(QStringLiteral("Ошибка сохранения временного файла")); return; }
    file_->close(); total_.stop(); active_ = false; complete_ = true;
    emit completed(!asset_.digest.isEmpty());
}
void Downloader::cancel() {
    if (!active_) return;
    if (reply_) { abortReason_ = QStringLiteral("Загрузка отменена"); reply_->abort(); }
    else fail(QStringLiteral("Загрузка отменена"));
}
void Downloader::fail(const QString &reason) {
    total_.stop(); idle_.stop(); active_ = false; complete_ = false;
    delete file_; file_ = nullptr; emit failed(reason);
}
QString Downloader::takeFile() {
    if (!complete_ || !file_) return {};
    auto path = file_->fileName(); file_->setAutoRemove(false); delete file_; file_ = nullptr; complete_ = false; return path;
}
