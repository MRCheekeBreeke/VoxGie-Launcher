#include "window.h"
#include "updatecheck.h"
#include "assetselection.h"
#include "installstore.h"
#include "worldbackup.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>
#include <QPointer>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <algorithm>
#include <QFileInfo>
#include <QFileDialog>
#include <QProgressBar>
#include <QSysInfo>
#include <QDesktopServices>
#include <QMessageBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>

Window::Window(QWidget *parent) : QMainWindow(parent), client_(nullptr, this), launcherClient_(nullptr, this), downloader_(nullptr, this), game_(this),
    cache_(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("release-cache.json")),
    config_(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("launcher.json")) {
    const auto defaultRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QString configError; configOk_ = config_.load(defaultRoot, &dataRoot_, &configError);
    if (!configOk_) dataRoot_ = defaultRoot;
    setWindowTitle(QStringLiteral("VoxGie Launcher — предварительная версия"));
    resize(800, 560);
    auto *central = new QWidget(this); auto *layout = new QVBoxLayout(central);
    auto *notice = new QLabel(QStringLiteral("Предварительная версия: установка и запуск экспериментальны и ещё не проверены на Windows. Мир каждой версии хранится отдельно."));
    notice->setWordWrap(true); layout->addWidget(notice);
    auto *bar = new QHBoxLayout;
    bar->addWidget(new QLabel(QStringLiteral("Канал:")));
    filter_ = new QComboBox;
    filter_->addItems({QStringLiteral("Все"), QStringLiteral("Стабильные"), QStringLiteral("Предварительные")});
    bar->addWidget(filter_); bar->addStretch();
    refresh_ = new QPushButton(QStringLiteral("Обновить список")); cancel_ = new QPushButton(QStringLiteral("Отменить"));
    cancel_->setEnabled(false); bar->addWidget(refresh_); bar->addWidget(cancel_); layout->addLayout(bar);
    table_ = new QTableWidget(0, 5); table_->setHorizontalHeaderLabels({QStringLiteral("Имя"), QStringLiteral("Тег"), QStringLiteral("Дата (UTC)"), QStringLiteral("Канал"), QStringLiteral("Установка")});
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers); table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch); table_->verticalHeader()->hide();
    layout->addWidget(table_);
    auto *installBar = new QHBoxLayout;
    install_ = new QPushButton(QStringLiteral("Установить выбранную"));
    play_ = new QPushButton(QStringLiteral("Играть"));
    remove_ = new QPushButton(QStringLiteral("Удалить версию"));
    chooseData_ = new QPushButton(QStringLiteral("Каталог данных…"));
    cancelInstall_ = new QPushButton(QStringLiteral("Отменить операцию"));
    installProgress_ = new QProgressBar; installProgress_->setRange(0, 100); installProgress_->setValue(0);
    installBar->addWidget(install_); installBar->addWidget(play_); installBar->addWidget(remove_); installBar->addStretch(); layout->addLayout(installBar);
    auto *dataBar = new QHBoxLayout;
    backup_ = new QPushButton(QStringLiteral("Резервная копия мира"));
    openData_ = new QPushButton(QStringLiteral("Открыть каталог"));
    dataBar->addWidget(backup_); dataBar->addWidget(chooseData_); dataBar->addWidget(openData_); dataBar->addWidget(cancelInstall_); dataBar->addWidget(installProgress_, 1); layout->addLayout(dataBar);
    connect(install_, &QPushButton::clicked, this, &Window::installSelected);
    connect(play_, &QPushButton::clicked, this, &Window::playSelected);
    connect(chooseData_, &QPushButton::clicked, this, &Window::chooseDataRoot);
    connect(remove_, &QPushButton::clicked, this, &Window::removeSelected);
    connect(backup_, &QPushButton::clicked, this, &Window::backupSelected);
    connect(openData_, &QPushButton::clicked, this, [this] {
        if (!ensureDataDirectory(dataRoot_) || !QDesktopServices::openUrl(QUrl::fromLocalFile(dataRoot_)))
            QMessageBox::warning(this, QStringLiteral("Каталог данных"), QStringLiteral("Не удалось открыть каталог данных."));
    });
    connect(cancelInstall_, &QPushButton::clicked, this, [this] { if (downloader_.busy()) downloader_.cancel(); if (installCancel_) installCancel_->store(true); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &Window::updateInstallControls);
    auto *order = new QLabel(QStringLiteral("Порядок: дата публикации (новые сначала), при равной дате — тег. Теги не считаются SemVer."));
    order->setWordWrap(true); layout->addWidget(order);
    status_ = new QLabel; status_->setTextFormat(Qt::PlainText); status_->setWordWrap(true); status_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard); layout->addWidget(status_);
    auto *updates = new QHBoxLayout;
    checkUpdate_ = new QPushButton(QStringLiteral("Проверить лаунчер"));
    updateStatus_ = new QLabel(QStringLiteral("Лаунчер %1. Только ручное обновление; стабильные версии X.Y.Z.").arg(QStringLiteral(VOXGIE_LAUNCHER_VERSION)));
    updateStatus_->setTextFormat(Qt::PlainText); updateStatus_->setWordWrap(true);
    updates->addWidget(checkUpdate_); updates->addWidget(updateStatus_, 1); layout->addLayout(updates);
    setCentralWidget(central);
    launcherClient_.setRepository(QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY));
    checkUpdate_->setEnabled(!QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY).isEmpty());
    connect(checkUpdate_, &QPushButton::clicked, this, [this] {
        checkUpdate_->setEnabled(false); updateStatus_->setText(QStringLiteral("Проверка релизов лаунчера…")); launcherClient_.refresh();
    });
    connect(&launcherClient_, &GithubClient::failed, this, [this](const QString &error) {
        checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Ошибка проверки лаунчера: ") + error);
    });
    connect(&launcherClient_, &GithubClient::completed, this, [this](QJsonArray, const QVector<Release> &items) {
        checkUpdate_->setEnabled(true); Release available; QString error;
        if (!latestStableLauncherUpdate(items, QStringLiteral(VOXGIE_LAUNCHER_VERSION), &available, &error)) {
            updateStatus_->setText(error.isEmpty() ? QStringLiteral("Новых стабильных релизов X.Y.Z не найдено. Источник: %1.").arg(QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY)) : error);
            return;
        }
        updateStatus_->setText(QStringLiteral("Доступен лаунчер %1. Источник: %2. Установка только вручную.").arg(available.tag, QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY)));
        const auto answer = QMessageBox::question(this, QStringLiteral("Обновление лаунчера"),
            QStringLiteral("Доступна версия %1 из %2. Открыть страницу релиза в браузере? Загрузка и установка выполняются вручную.")
                .arg(available.tag, QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY)));
        if (answer == QMessageBox::Yes) {
            const QUrl link(QStringLiteral("https://github.com/%1/releases/tag/%2").arg(QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY), available.tag));
            if (!QDesktopServices::openUrl(link)) updateStatus_->setText(QStringLiteral("Не удалось открыть страницу: ") + link.toString());
        }
    });
    connect(filter_, &QComboBox::currentIndexChanged, this, [this] { populate(); });
    connect(refresh_, &QPushButton::clicked, this, [this] { refresh_->setEnabled(false); cancel_->setEnabled(true); client_.refresh(); });
    connect(cancel_, &QPushButton::clicked, &client_, &GithubClient::cancel);
    connect(&client_, &GithubClient::progress, this, [this](int page) { status_->setText(QStringLiteral("Получение страницы %1…").arg(page)); });
    connect(&client_, &GithubClient::failed, this, [this](const QString &error) { refresh_->setEnabled(true); cancel_->setEnabled(false); useCache(error); });
    connect(&client_, &GithubClient::completed, this, [this](QJsonArray raw, QVector<Release> releases) {
        refresh_->setEnabled(true); cancel_->setEnabled(false); releases_ = std::move(releases); populate();
        QString error; const auto now = QDateTime::currentDateTimeUtc();
        QString text = releases_.isEmpty() ? QStringLiteral("Список релизов пуст.") : QStringLiteral("Получено релизов: %1.").arg(releases_.size());
        if (!cache_.save(raw, now, &error)) text += QStringLiteral(" Кэш не сохранён: ") + error;
        status_->setText(text);
    });
    connect(&downloader_, &Downloader::progress, this, [this](qint64 received, qint64 total) {
        installProgress_->setValue(total ? int(received * 100 / total) : 0);
        status_->setText(QStringLiteral("Загрузка: %1 из %2 байт").arg(received).arg(total));
    });
    connect(&downloader_, &Downloader::failed, this, [this](const QString &error) {
        status_->setText(error); installProgress_->setValue(0); updateInstallControls();
    });
    connect(&downloader_, &Downloader::completed, this, [this](bool checked) {
        const auto path = downloader_.takeFile();
        if (path.isEmpty()) { status_->setText(QStringLiteral("Не удалось получить временный файл")); updateInstallControls(); return; }
        extracting_ = true; installCancel_ = std::make_shared<std::atomic_bool>(false);
        auto token = installCancel_; auto release = installing_; const auto root = QDir(dataRoot_).filePath("games");
        auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this); QPointer<Window> self(this);
        status_->setText(checked ? QStringLiteral("SHA-256 GitHub совпал. Распаковка…") : QStringLiteral("Контрольной суммы GitHub нет. Распаковка…"));
        updateInstallControls();
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
            const auto result = watcher->result(); watcher->deleteLater(); extracting_ = false; installCancel_.reset();
            status_->setText(result.second); installProgress_->setValue(result.first ? 100 : 0); populate(); updateInstallControls();
        });
        watcher->setFuture(QtConcurrent::run([root, release, path, token, self] {
            InstallStore store(root); QString error;
            const bool ok = store.install(release, path, &error, token.get(), [self](int done, int total) {
                if (!self) return;
                QMetaObject::invokeMethod(self, [self, done, total] {
                    if (self) { self->installProgress_->setValue(total ? done * 100 / total : 0); self->status_->setText(QStringLiteral("Распаковка: %1 из %2 записей").arg(done).arg(total)); }
                }, Qt::QueuedConnection);
            });
            const bool removed = QFile::remove(path);
            QString text = ok ? QStringLiteral("Версия установлена. Перед запуском файлы будут проверены ещё раз.") : QStringLiteral("Установка не завершена: ") + error;
            if (!removed) text += QStringLiteral(" Временный архив не удалён: ") + path;
            return qMakePair(ok, text);
        }));
    });
    connect(&game_, &GameProcess::started, this, [this] { status_->setText(QStringLiteral("Игра запущена; мир заблокирован для других запусков лаунчера.")); updateInstallControls(); });
    connect(&game_, &GameProcess::finished, this, [this](int code, bool crashed, const QString &details) {
        auto message = crashed ? QStringLiteral("Игра аварийно завершилась (код %1).").arg(code) : QStringLiteral("Игра завершилась с кодом %1.").arg(code);
        if (code != 0 && !details.isEmpty()) message += QStringLiteral("\n") + details;
        status_->setText(message); updateInstallControls();
    });
    connect(&game_, &GameProcess::failed, this, [this](const QString &error) { status_->setText(QStringLiteral("Ошибка запуска: ") + error); updateInstallControls(); });
    updateInstallControls();
    useCache(QStringLiteral("Ещё не обновлено"));
    if (!configOk_) QMessageBox::critical(this, QStringLiteral("Ошибка конфигурации"), configError);
    refresh_->click();
}
void Window::populate() {
    table_->setRowCount(0);
    auto listed = releases_;
    const auto local = InstallStore(QDir(dataRoot_).filePath("games")).localReleases();
    for (const auto &r : local) {
        bool exists = false; for (const auto &online : listed) if (online.tag == r.tag) { exists = true; break; }
        if (!exists) listed.push_back(r);
    }
    std::sort(listed.begin(), listed.end(), [](const Release &a, const Release &b) {
        return a.published != b.published ? a.published > b.published : a.tag < b.tag;
    });
    for (const auto &r : listed) {
        if ((filter_->currentIndex() == 1 && r.prerelease) || (filter_->currentIndex() == 2 && !r.prerelease)) continue;
        const int row = table_->rowCount(); table_->insertRow(row);
        const bool present = QFileInfo::exists(QDir(InstallStore(QDir(dataRoot_).filePath("games")).versionPath(r.tag)).filePath(".launcher-manifest.json"));
        const QStringList values{r.name, r.tag, r.published.toString("yyyy-MM-dd HH:mm"), r.prerelease ? QStringLiteral("Предварительный") : QStringLiteral("Стабильный"), present ? QStringLiteral("Есть файлы (не проверены)") : QStringLiteral("Нет")};
        for (int i = 0; i < values.size(); ++i) table_->setItem(row, i, new QTableWidgetItem(values[i]));
    }
    updateInstallControls();
}
void Window::useCache(const QString &reason) {
    QJsonArray raw; QDateTime fetched; QString error; QVector<Release> cached;
    if (cache_.load(&raw, &fetched, &error) && parseReleases(raw, &cached, &error)) {
        releases_ = std::move(cached); populate();
        status_->setText(reason + QStringLiteral(". Офлайн-кэш от %1 UTC; сведения могут устареть.").arg(fetched.toString("yyyy-MM-dd HH:mm:ss")));
    } else {
        // Keep an already displayed list; do not silently present it as fresh.
        populate();
        status_->setText(reason + QStringLiteral(". Кэш недоступен: ") + error);
    }
}

void Window::updateInstallControls() {
    const bool busy = downloader_.busy() || extracting_ || verifying_ || backing_ || game_.busy();
    cancelInstall_->setEnabled(downloader_.busy() || extracting_ || backing_);
#ifdef Q_OS_WIN
    const bool platform = QSysInfo::currentCpuArchitecture() == QStringLiteral("x86_64") && sizeof(void*) == 8;
#else
    const bool platform = false;
#endif
    install_->setEnabled(platform && configOk_ && !busy && table_->currentRow() >= 0);
    play_->setEnabled(platform && configOk_ && !busy && table_->currentRow() >= 0);
    chooseData_->setEnabled(configOk_ && !busy);
    remove_->setEnabled(configOk_ && !busy && table_->currentRow() >= 0);
    backup_->setEnabled(configOk_ && !busy && table_->currentRow() >= 0);
    openData_->setEnabled(configOk_ && !busy);
    refresh_->setEnabled(!client_.busy() && !busy);
}
void Window::installSelected() {
    auto *item = table_->item(table_->currentRow(), 1);
    if (!item || downloader_.busy() || extracting_) return;
    bool found = false;
    for (const auto &r : releases_) if (r.tag == item->text()) { installing_ = r; found = true; break; }
    if (!found) { QMessageBox::warning(this, QStringLiteral("Установка"), QStringLiteral("Релиз недоступен в каталоге. Установленную версию можно запустить офлайн.")); return; }
    Asset asset; QString error;
    if (!selectWindowsAsset(installing_, &asset, &error)) { QMessageBox::warning(this, QStringLiteral("Установка"), error); return; }
    const QString note = asset.digest.isEmpty()
        ? QStringLiteral("GitHub не предоставляет SHA-256: проверка происхождения архива не выполняется.")
        : QStringLiteral("SHA-256 будет сравнен с данными GitHub. Это не независимая цифровая подпись.");
    if (QMessageBox::question(this, QStringLiteral("Экспериментальная установка"),
        QStringLiteral("Установить %1 в каталог данных лаунчера? Реальный пакет и установка на Windows в этой среде не проверены.\n\n%2").arg(installing_.tag, note)) != QMessageBox::Yes) return;
    const auto root = QDir(dataRoot_).filePath("games");
    InstallStore store(root);
    if (!store.initialize(&error)) { QMessageBox::warning(this, QStringLiteral("Установка"), error); return; }
    const auto temp = QDir(root).filePath("temporary");
    if (!downloader_.start(installing_, temp, &error)) { QMessageBox::warning(this, QStringLiteral("Установка"), error); return; }
    installProgress_->setValue(0); status_->setText(QStringLiteral("Загрузка архива…")); updateInstallControls();
}
void Window::closeEvent(QCloseEvent *event) {
    if (extracting_ || verifying_ || backing_ || game_.busy()) {
        QMessageBox::information(this, QStringLiteral("Лаунчер занят"), QStringLiteral("Дождитесь завершения операции или игры перед закрытием лаунчера.")); event->ignore(); return;
    }
    if (downloader_.busy()) downloader_.cancel();
    QMainWindow::closeEvent(event);
}

void Window::playSelected() {
    auto *item = table_->item(table_->currentRow(), 1);
    if (!item || downloader_.busy() || extracting_ || verifying_ || game_.busy()) return;
    const QString tag = item->text();
    if (tag != "0.0.2" && tag != "0.0.3" && tag != "0.0.3a") {
        QMessageBox::warning(this, QStringLiteral("Запуск"), QStringLiteral("Аргументы мира подтверждены по исходникам только для 0.0.2, 0.0.3 и 0.0.3a. Версия 0.0.1 требует отдельного сервера. Запуск этой версии пока не поддерживается.")); return;
    }
    const auto id = QString::fromLatin1(QCryptographicHash::hash(tag.toUtf8(), QCryptographicHash::Sha256).toHex());
    const auto world = QDir(dataRoot_).absoluteFilePath("worlds/" + id + "/default");
    const auto settings = QDir(dataRoot_).absoluteFilePath("profiles/" + id + "/settings.cfg");
    // Game code consumes narrow argv paths; Unicode interpretation on Windows
    // has not been validated. Fail closed rather than risk a different world.
    for (const auto &path : {world, settings}) for (const auto c : path) if (c.unicode() > 127) {
        QMessageBox::warning(this, QStringLiteral("Путь мира"), QStringLiteral("Эта сборка игры не проверена с Unicode-путями в Windows. Запуск отменён, чтобы не открыть другой мир. Выберите каталог данных с ASCII-путём.")); return;
    }
    if (QMessageBox::warning(this, QStringLiteral("Мир и резервная копия"),
        QStringLiteral("Используется отдельный мир версии %1:\n%2\n\nСовместимость миров между версиями не гарантируется. Делайте резервную копию при закрытой игре. Продолжить?").arg(tag, world),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    verifying_ = true; installProgress_->setRange(0, 0); status_->setText(QStringLiteral("Проверка всех файлов версии…")); updateInstallControls();
    using Result = QPair<std::shared_ptr<VerifiedInstall>, QString>;
    auto *watcher = new QFutureWatcher<Result>(this); const auto root = QDir(dataRoot_).filePath("games");
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, world, settings] {
        auto result = watcher->result(); watcher->deleteLater(); verifying_ = false; installProgress_->setRange(0, 100); installProgress_->setValue(0);
        if (!result.first) { status_->setText(QStringLiteral("Запуск отменён: ") + result.second); updateInstallControls(); return; }
        QString error; if (!game_.start(result.first, world, settings, &error)) status_->setText(QStringLiteral("Запуск отменён: ") + error);
        else status_->setText(QStringLiteral("Запуск игры…"));
        updateInstallControls();
    });
    watcher->setFuture(QtConcurrent::run([root, tag] { QString error; auto lease = InstallStore(root).acquireVerified(tag, &error); return qMakePair(lease, error); }));
}

void Window::chooseDataRoot() {
    if (!configOk_ || downloader_.busy() || extracting_ || verifying_ || game_.busy()) return;
    const auto chosen = QFileDialog::getExistingDirectory(this, QStringLiteral("Каталог данных VoxGie Launcher"), dataRoot_);
    if (chosen.isEmpty()) return;
    if (QMessageBox::warning(this, QStringLiteral("Смена каталога"), QStringLiteral("Выберите отдельный записываемый каталог, не Program Files. Данные и миры не будут перемещены или удалены. Лаунчер будет использовать:\n%1\n\nПродолжить?").arg(chosen), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    QString error; if (!config_.save(chosen, &error)) { QMessageBox::warning(this, QStringLiteral("Каталог данных"), error); return; }
    dataRoot_ = QDir::cleanPath(chosen); populate(); status_->setText(QStringLiteral("Каталог данных: ") + dataRoot_);
}

void Window::removeSelected() {
    auto *item = table_->item(table_->currentRow(), 1);
    if (!item || downloader_.busy() || extracting_ || verifying_ || game_.busy()) return;
    const auto tag = item->text();
    if (QMessageBox::warning(this, QStringLiteral("Удалить версию"),
        QStringLiteral("Удалить игровые файлы версии %1? Миры и настройки в каталоге данных останутся без изменений.").arg(tag), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    verifying_ = true; updateInstallControls(); status_->setText(QStringLiteral("Удаление игровых файлов…"));
    auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this); const auto root = QDir(dataRoot_).filePath("games");
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const auto result = watcher->result(); watcher->deleteLater(); verifying_ = false;
        status_->setText(result.first ? QStringLiteral("Версия удалена; миры и настройки сохранены.") : QStringLiteral("Ошибка удаления: ") + result.second);
        populate(); updateInstallControls();
    });
    watcher->setFuture(QtConcurrent::run([root, tag] { QString error; bool ok = InstallStore(root).removeVersion(tag, &error); return qMakePair(ok, error); }));
}

void Window::backupSelected() {
    auto *item = table_->item(table_->currentRow(), 1);
    if (!item || downloader_.busy() || extracting_ || verifying_ || backing_ || game_.busy()) return;
    const auto tag = item->text();
    if (tag != "0.0.2" && tag != "0.0.3" && tag != "0.0.3a") {
        QMessageBox::warning(this, QStringLiteral("Резервная копия"), QStringLiteral("Формат блокировки этой версии не подтверждён.")); return;
    }
    const auto id = QString::fromLatin1(QCryptographicHash::hash(tag.toUtf8(), QCryptographicHash::Sha256).toHex());
    const auto world = QDir(dataRoot_).absoluteFilePath("worlds/" + id + "/default");
    const auto backups = QDir(dataRoot_).absoluteFilePath("backups/" + id);
    if (QMessageBox::question(this, QStringLiteral("Резервная копия"), QStringLiteral("Скопировать закрытый мир %1 в новый каталог внутри %2? Действующий мир не изменяется.").arg(tag, backups)) != QMessageBox::Yes) return;
    backing_ = true; installCancel_ = std::make_shared<std::atomic_bool>(false); auto token = installCancel_;
    updateInstallControls(); installProgress_->setRange(0, 0); status_->setText(QStringLiteral("Резервное копирование мира…"));
    auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const auto result = watcher->result(); watcher->deleteLater(); backing_ = false; installCancel_.reset();
        installProgress_->setRange(0, 100); installProgress_->setValue(result.first ? 100 : 0);
        status_->setText(result.first ? QStringLiteral("Резервная копия создана: ") + result.second : QStringLiteral("Копия не создана: ") + result.second); updateInstallControls();
    });
    watcher->setFuture(QtConcurrent::run([world, backups, token] { QString created, error; bool ok = backupWorld(world, backups, &created, &error, token.get()); return qMakePair(ok, ok ? created : error); }));
}
