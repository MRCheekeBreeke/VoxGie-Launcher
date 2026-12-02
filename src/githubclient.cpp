#include "githubclient.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

namespace { constexpr qsizetype PageLimit = 4 * 1024 * 1024; constexpr qsizetype TotalLimit = 20 * 1024 * 1024; }
GithubClient::GithubClient(QNetworkAccessManager *manager, QObject *parent) : QObject(parent), manager_(manager ? manager : new QNetworkAccessManager(this)) {
    pageTimer_.setSingleShot(true); totalTimer_.setSingleShot(true);
    connect(&pageTimer_, &QTimer::timeout, this, [this] { if (reply_) { abortReason_ = QStringLiteral("Время ожидания страницы истекло"); reply_->abort(); } });
    connect(&totalTimer_, &QTimer::timeout, this, [this] { if (reply_) { abortReason_ = QStringLiteral("Время получения списка истекло"); reply_->abort(); } });
}
GithubClient::~GithubClient() {
    if (reply_) { disconnect(reply_, nullptr, this, nullptr); reply_->abort(); reply_->deleteLater(); }
}
void GithubClient::setRepository(const QString &repository) {
    if (!active_) repository_ = repository;
}
void GithubClient::setLatestOnly(bool latest) { if (!active_) latestOnly_ = latest; }
void GithubClient::setTimeouts(int pageMs, int totalMs) {
    if (!active_ && pageMs > 0 && totalMs > 0) { pageTimeoutMs_ = pageMs; totalTimeoutMs_ = totalMs; }
}
void GithubClient::refresh() {
    if (active_) return;
    static const QRegularExpression repoPattern(QStringLiteral("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$"));
    if (!repoPattern.match(repository_).hasMatch()) { emit failed(QStringLiteral("Репозиторий не настроен")); return; }
    active_ = true; page_ = 1; totalBytes_ = 0; pages_ = {}; abortReason_.clear();
    totalTimer_.start(totalTimeoutMs_); requestPage();
}
void GithubClient::cancel() {
    if (!active_) return;
    if (reply_) { abortReason_ = QStringLiteral("Получение списка отменено"); reply_->abort(); }
    else fail(QStringLiteral("Получение списка отменено"));
}
void GithubClient::requestPage() {
    if (!active_) return;
    emit progress(page_);
    if (!active_) return;
    QUrl url(latestOnly_ ? QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(repository_)
                         : QStringLiteral("https://api.github.com/repos/%1/releases?per_page=100&page=%2").arg(repository_).arg(page_));
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "VoxGie-Launcher/0.1 (release browser)");
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    // A redirect could send the request to an unexpected origin. GitHub's API URL is fixed.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    buffer_.clear();
    reply_ = manager_->get(request);
    reply_->setReadBufferSize(64 * 1024);
    connect(reply_, &QIODevice::readyRead, this, [this] {
        if (!reply_) return;
        const auto limit = qMin(PageLimit, TotalLimit - totalBytes_);
        buffer_ += reply_->read(qMax(qsizetype(0), limit - buffer_.size()) + 1);
        if (buffer_.size() > limit) {
            abortReason_ = QStringLiteral("Ответ GitHub превышает ограничение размера"); reply_->abort();
        }
    });
    connect(reply_, &QNetworkReply::finished, this, &GithubClient::finishPage);
    pageTimer_.start(pageTimeoutMs_);
}
void GithubClient::finishPage() {
    if (!reply_) return;
    pageTimer_.stop();
    auto *reply = reply_; reply_ = nullptr;
    const auto limit = qMin(PageLimit, TotalLimit - totalBytes_);
    buffer_ += reply->read(qMax(qsizetype(0), limit - buffer_.size()) + 1);
    auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    auto networkError = reply->error();
    auto errorText = reply->errorString();
    auto remaining = reply->rawHeader("X-RateLimit-Remaining");
    reply->deleteLater();
    if (!abortReason_.isEmpty()) { auto reason = abortReason_; abortReason_.clear(); fail(reason); return; }
    if (buffer_.size() > PageLimit || totalBytes_ + buffer_.size() > TotalLimit) { fail(QStringLiteral("Ответ GitHub превышает ограничение размера")); return; }
    if (status == 403 || status == 429) {
        fail(remaining == "0" || status == 429 ? QStringLiteral("Достигнут лимит GitHub API. Повторите позже.") : QStringLiteral("GitHub отказал в доступе (403). Проверьте доступность репозитория.")); return;
    }
    if (status >= 300 && status < 400) { fail(QStringLiteral("Неожиданное перенаправление GitHub API")); return; }
    if (status != 200 || networkError != QNetworkReply::NoError) {
        fail(status ? QStringLiteral("Ошибка GitHub API: HTTP %1 (%2)").arg(status).arg(errorText) : QStringLiteral("Ошибка сети или TLS: %1").arg(errorText)); return;
    }
    QJsonParseError parseError;
    auto doc = QJsonDocument::fromJson(buffer_, &parseError);
    if (parseError.error != QJsonParseError::NoError || (latestOnly_ ? !doc.isObject() : !doc.isArray())) {
        fail(QStringLiteral("GitHub вернул некорректный JSON")); return;
    }
    auto page = latestOnly_ ? QJsonArray{doc.object()} : doc.array();
    if (page.size() > 100) { fail(QStringLiteral("Некорректный размер страницы GitHub")); return; }
    totalBytes_ += buffer_.size();
    for (const auto &v : page) pages_.append(v);
    QVector<Release> validated; QString error;
    if (!parseReleases(pages_, &validated, &error)) { fail(QStringLiteral("Ошибка данных GitHub: ") + error); return; }
    if (page.size() == 100) {
        if (page_ >= 50) { fail(QStringLiteral("Список релизов превышает ограничение страниц")); return; }
        ++page_; requestPage(); return;
    }
    totalTimer_.stop(); active_ = false;
    emit completed(pages_, validated);
}
void GithubClient::fail(const QString &message) {
    pageTimer_.stop(); totalTimer_.stop(); active_ = false; pages_ = {}; buffer_.clear();
    emit failed(message);
}
