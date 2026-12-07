#include "window.h"
#include "updatecheck.h"
#include "assetselection.h"
#include "installstore.h"
#include "worldbackup.h"
#include "hero.h"
#include "theme.h"
#include "selfupdate.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>
#include <QPointer>
#include <QCoreApplication>
#include <QTimer>
#include <QCloseEvent>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QCryptographicHash>
#include <algorithm>
#include <QFileInfo>
#include <QFileDialog>
#include <QProgressBar>
#include <QSysInfo>
#include <QDesktopServices>
#include <QMessageBox>
#include <QComboBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QDialog>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextDocument>
#include <QFrame>
#include <QToolButton>
#include <QDateTime>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>


// GitHub Markdown is untrusted: no local/remote images or automatic links.
class ReleaseNotesBrowser final : public QTextBrowser {
public:
    explicit ReleaseNotesBrowser(QWidget *parent = nullptr) : QTextBrowser(parent) {
        setOpenLinks(false); setOpenExternalLinks(false);
        setAccessibleName(QStringLiteral("Изменения выбранной версии"));
    }
protected:
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

Window::Window(QWidget *parent, bool fetchOnStartup, const QString &launcherDir) : QMainWindow(parent), client_(nullptr, this), launcherClient_(nullptr, this), downloader_(nullptr, this), launcherDownloader_(nullptr, this), game_(this),
    cache_(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("release-cache.json")),
    config_(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("launcher.json")) {
    const auto defaultRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QString configError, theme = QStringLiteral("meadow"), seenNotes; configOk_ = config_.load(defaultRoot, &dataRoot_, &configError, &theme, &seenNotes, &darkTheme_, &showChangelog_, &hiddenPrompts_);
    if (!configOk_) dataRoot_ = defaultRoot;
    launcherDir_ = launcherDir.isEmpty() ? SelfUpdate::rootForExecutable(QCoreApplication::applicationDirPath()) : launcherDir;
    setWindowTitle(QStringLiteral("VoxGie Launcher"));
    resize(1100, 720); setMinimumSize(600, 520);
    setStyleSheet(launcherTheme(theme, darkTheme_));
    auto label = [](const QString &text, const char *name) {
        auto *l = new QLabel(text); l->setObjectName(name); l->setWordWrap(true); return l;
    };

    // A single scenic background and a compact launch panel, not a scrolling dashboard.
    auto *hero = new HeroBanner; hero->setTheme(theme); setCentralWidget(hero);
    auto *canvas = new QVBoxLayout(hero); canvas->setContentsMargins(24, 22, 24, 18); canvas->setSpacing(10);
    auto *header = new QHBoxLayout;
    auto *brand = new QHBoxLayout; brand->setSpacing(10); brand->addWidget(new VoxelMark);
    auto *wordmark = new QVBoxLayout; wordmark->setSpacing(0);
    wordmark->addWidget(label(QStringLiteral("VoxGie"), "brand"));
    wordmark->addWidget(label(QStringLiteral("ЛАУНЧЕР"), "brandSub")); brand->addLayout(wordmark);
    header->addLayout(brand); header->addStretch();
    networkBadge_ = label(QStringLiteral("КАТАЛОГ РЕЛИЗОВ"), "badge"); networkBadge_->setWordWrap(false);
    header->addWidget(networkBadge_, 0, Qt::AlignTop); canvas->addLayout(header);
    canvas->addStretch(1);
    auto *launchCard = new QFrame; launchCard->setObjectName("launchCard"); launchCard->setMaximumWidth(390);
    auto *launchLayout = new QVBoxLayout(launchCard); launchLayout->setContentsMargins(23, 21, 23, 21); launchLayout->setSpacing(10);
    launchLayout->addWidget(label(QStringLiteral("ПРОСТРАНСТВО ДЛЯ ИГРЫ"), "eyebrow"));
    auto *cardTitle = label(QStringLiteral("Всё готово к приключению"), "cardTitle"); launchLayout->addWidget(cardTitle);
    launchLayout->addSpacing(3);
    launchLayout->addWidget(label(QStringLiteral("ВЕРСИЯ ИГРЫ"), "fieldLabel"));
    versionChoice_ = new QComboBox; versionChoice_->setObjectName("versionChoice");
    versionChoice_->setAccessibleName(QStringLiteral("Выбор версии игры"));
    versionChoice_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); versionChoice_->setMinimumContentsLength(18);
    launchLayout->addWidget(versionChoice_);
    selectedVersion_ = label(QStringLiteral("—"), "selectedVersion"); selectedVersion_->hide(); launchLayout->addWidget(selectedVersion_);
    selectedStatus_ = label(QStringLiteral("Выберите версию"), "selectedStatus"); selectedStatus_->setTextFormat(Qt::PlainText); launchLayout->addWidget(selectedStatus_);
    play_ = new QPushButton(QStringLiteral("Играть")); play_->setObjectName("primary"); play_->setMinimumHeight(58); play_->setAccessibleName(QStringLiteral("Запустить выбранную версию")); launchLayout->addWidget(play_);
    install_ = new QPushButton(QStringLiteral("Установить версию")); install_->setObjectName("primary"); install_->setMinimumHeight(58); install_->setAccessibleName(QStringLiteral("Установить выбранную версию")); launchLayout->addWidget(install_);
    auto *actions = new QHBoxLayout; actions->setSpacing(7);
    refresh_ = new QPushButton(QStringLiteral("Обновить")); refresh_->setObjectName("refreshList"); refresh_->setToolTip(QStringLiteral("Обновить список версий игры"));
    auto *openVersions = new QPushButton(QStringLiteral("Папка")); openVersions->setObjectName("openVersions"); openVersions->setToolTip(QStringLiteral("Открыть папку установленных версий"));
    auto *settings = new QPushButton(QStringLiteral("Настройки")); settings->setObjectName("settingsButton");
    actions->addWidget(refresh_); actions->addWidget(openVersions); actions->addWidget(settings); launchLayout->addLayout(actions);
    status_ = label(QStringLiteral("Подготовка…"), "statusText"); status_->setTextFormat(Qt::PlainText);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard); launchLayout->addWidget(status_);
    installProgress_ = new QProgressBar; installProgress_->setRange(0, 100); installProgress_->setValue(0); installProgress_->setTextVisible(false); launchLayout->addWidget(installProgress_);
    cancelInstall_ = new QPushButton(QStringLiteral("Отменить операцию")); cancelInstall_->setObjectName("quiet"); launchLayout->addWidget(cancelInstall_);
    changelogButton_ = new QPushButton(QStringLiteral("Изменения версии")); changelogButton_->setObjectName("changelogButton");
    launchLayout->addWidget(changelogButton_);
    auto *mainRow = new QHBoxLayout; mainRow->setSpacing(16); mainRow->addStretch(1);
    mainRow->addWidget(launchCard, 0, Qt::AlignVCenter);
    changelogPanel_ = new QFrame; changelogPanel_->setObjectName("changelogPanel");
    changelogPanel_->setMinimumWidth(290); changelogPanel_->setMaximumWidth(390);
    auto *changeLayout = new QVBoxLayout(changelogPanel_); changeLayout->setContentsMargins(19, 18, 19, 18); changeLayout->setSpacing(8);
    changeLayout->addWidget(label(QStringLiteral("ОБНОВЛЕНИЯ VOXGIE"), "eyebrow"));
    changelogTitle_ = label(QStringLiteral("Изменения версии"), "cardTitle"); changeLayout->addWidget(changelogTitle_);
    changelogSource_ = label(QStringLiteral("GitHub Releases"), "muted"); changeLayout->addWidget(changelogSource_);
    changelog_ = new ReleaseNotesBrowser; changelog_->setObjectName("changelogText"); changeLayout->addWidget(changelog_, 1);
    mainRow->addWidget(changelogPanel_, 1); mainRow->addStretch(1); canvas->addLayout(mainRow, 3);
    canvas->addStretch(1);
    auto *changelogDialog = new QDialog(this); changelogDialog->setObjectName("changelogDialog");
    changelogDialog->setWindowTitle(QStringLiteral("Изменения VoxGie")); changelogDialog->resize(520, 560);
    auto *compactLayout = new QVBoxLayout(changelogDialog);
    compactChangelog_ = new ReleaseNotesBrowser; compactChangelog_->setObjectName("compactChangelogText"); compactLayout->addWidget(compactChangelog_);
    auto *closeChangelog = new QPushButton(QStringLiteral("Закрыть")); compactLayout->addWidget(closeChangelog, 0, Qt::AlignRight);
    connect(changelogButton_, &QPushButton::clicked, changelogDialog, &QDialog::show);
    connect(closeChangelog, &QPushButton::clicked, changelogDialog, &QDialog::hide);
    updateChangelogVisibility();
    auto *footer = new QHBoxLayout;
    updateStatus_ = label(QStringLiteral("Лаунчер %1 · автообновление").arg(QStringLiteral(VOXGIE_LAUNCHER_VERSION)), "updateStatus"); updateStatus_->setTextFormat(Qt::PlainText);
    footer->addWidget(updateStatus_, 1); canvas->addLayout(footer);

    // Less frequent management actions stay together in a separate, modeless window.
    auto *dialog = new QDialog(this); dialog->setObjectName("settingsDialog"); dialog->setWindowTitle(QStringLiteral("Версии и настройки · VoxGie")); dialog->resize(760, 590);
    auto *dialogLayout = new QVBoxLayout(dialog); dialogLayout->setContentsMargins(20, 20, 20, 20); dialogLayout->setSpacing(12);
    auto *tabs = new QTabWidget; tabs->setObjectName("settingsTabs"); dialogLayout->addWidget(tabs);
    auto *versionsPage = new QWidget; auto *versionsLayout = new QVBoxLayout(versionsPage); versionsLayout->setSpacing(10);
    auto *versionsHead = new QHBoxLayout; listCount_ = label(QStringLiteral("Версии игры"), "muted"); versionsHead->addWidget(listCount_, 1);
    filter_ = new QComboBox; filter_->setObjectName("releaseFilter"); filter_->addItems({QStringLiteral("Все версии"), QStringLiteral("Стабильные"), QStringLiteral("Предварительные"), QStringLiteral("Установленные")});
    filter_->setAccessibleName(QStringLiteral("Фильтр версий")); versionsHead->addWidget(filter_); versionsLayout->addLayout(versionsHead);
    search_ = new QLineEdit; search_->setObjectName("releaseSearch"); search_->setPlaceholderText(QStringLiteral("Поиск по названию или тегу")); search_->setAccessibleName(QStringLiteral("Поиск версии игры")); search_->setClearButtonEnabled(true); versionsLayout->addWidget(search_);
    table_ = new QTableWidget(0, 5); table_->setObjectName("releaseTable"); table_->setAccessibleName(QStringLiteral("Доступные версии игры"));
    table_->setHorizontalHeaderLabels({QStringLiteral("РЕЛИЗ"), QStringLiteral("ТЕГ"), QStringLiteral("ДАТА UTC"), QStringLiteral("КАНАЛ"), QStringLiteral("СТАТУС")});
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers); table_->setSelectionBehavior(QAbstractItemView::SelectRows); table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setAlternatingRowColors(true); table_->setShowGrid(false); table_->verticalHeader()->hide(); table_->verticalHeader()->setDefaultSectionSize(42);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents); table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel); versionsLayout->addWidget(table_, 1);
    auto *versionActions = new QHBoxLayout;
    reinstall_ = new QPushButton(QStringLiteral("Переустановить…")); reinstall_->setObjectName("reinstall"); versionActions->addWidget(reinstall_);
    remove_ = new QPushButton(QStringLiteral("Удалить версию…")); remove_->setObjectName("removeVersion"); versionActions->addWidget(remove_);
    versionActions->addStretch(); cancel_ = new QPushButton(QStringLiteral("Отменить обновление списка")); cancel_->setEnabled(false); versionActions->addWidget(cancel_); versionsLayout->addLayout(versionActions);
    tabs->addTab(versionsPage, QStringLiteral("Версии"));

    auto *dataPage = new QWidget; dataPage->setObjectName("managePanel"); auto *dataLayout = new QVBoxLayout(dataPage); dataLayout->setSpacing(10);
    dataLayout->addWidget(label(QStringLiteral("Миры и файлы"), "sectionTitle"));
    dataLayout->addWidget(label(QStringLiteral("Миры разделены по версиям. В 0.0.7 мир выбирается в игре. Смена папки не переносит данные; совместимость миров между версиями не гарантирована."), "muted"));
    backup_ = new QPushButton(QStringLiteral("Создать резервную копию мира…")); dataLayout->addWidget(backup_);
    chooseData_ = new QPushButton(QStringLiteral("Выбрать каталог данных…")); dataLayout->addWidget(chooseData_);
    openData_ = new QPushButton(QStringLiteral("Открыть данные и миры")); openData_->setObjectName("openData"); dataLayout->addWidget(openData_);
    auto *restorePrompts = new QPushButton(QStringLiteral("Снова показывать скрытые предупреждения")); restorePrompts->setObjectName("restorePrompts"); restorePrompts->setEnabled(configOk_); dataLayout->addWidget(restorePrompts);
    connect(restorePrompts, &QPushButton::clicked, this, [this] {
        QString error;
        if (!config_.saveHiddenPrompts(dataRoot_, {}, &error)) { QMessageBox::warning(this, QStringLiteral("Предупреждения"), error); return; }
        hiddenPrompts_.clear(); status_->setText(QStringLiteral("Скрытые предупреждения восстановлены"));
    });
    dataLayout->addStretch(); tabs->addTab(dataPage, QStringLiteral("Миры и файлы"));
    auto *appearance = new QWidget; auto *appearanceLayout = new QVBoxLayout(appearance); appearanceLayout->setSpacing(10);
    appearanceLayout->addWidget(label(QStringLiteral("Оформление"), "sectionTitle"));
    appearanceLayout->addWidget(label(QStringLiteral("Выберите пейзаж VoxGie для главного окна."), "muted"));
    auto *themeChoice = new QComboBox; themeChoice->setObjectName("themeChoice"); themeChoice->setAccessibleName(QStringLiteral("Тема оформления"));
    themeChoice->addItem(QStringLiteral("Луга"), QStringLiteral("meadow")); themeChoice->addItem(QStringLiteral("Закат"), QStringLiteral("dusk"));
    themeChoice->addItem(QStringLiteral("Звёздная ночь"), QStringLiteral("night")); themeChoice->addItem(QStringLiteral("Снежный лес"), QStringLiteral("winter"));
    themeChoice->addItem(QStringLiteral("Светящаяся пещера"), QStringLiteral("cave")); themeChoice->addItem(QStringLiteral("Побережье 0.0.6"), QStringLiteral("coast"));
    themeChoice->addItem(QStringLiteral("Лес 0.0.6"), QStringLiteral("forest")); themeChoice->addItem(QStringLiteral("Пустыня 0.0.6"), QStringLiteral("desert"));
    themeChoice->setCurrentIndex(qMax(0, themeChoice->findData(theme))); themeChoice->setEnabled(configOk_); appearanceLayout->addWidget(themeChoice);
    auto *darkChoice = new QCheckBox(QStringLiteral("Тёмная тема")); darkChoice->setObjectName("darkThemeChoice");
    darkChoice->setChecked(darkTheme_); darkChoice->setEnabled(configOk_); appearanceLayout->addWidget(darkChoice);
    auto *showChanges = new QCheckBox(QStringLiteral("Показывать изменения выбранной версии")); showChanges->setObjectName("showChangelogChoice");
    showChanges->setChecked(showChangelog_); showChanges->setEnabled(configOk_); appearanceLayout->addWidget(showChanges);
    checkUpdate_ = new QPushButton(QStringLiteral("Проверить обновление лаунчера")); checkUpdate_->setObjectName("checkUpdate"); appearanceLayout->addWidget(checkUpdate_);
    auto *notes = new QWidget; notes->setObjectName("whatsNewCard"); auto *notesLayout = new QVBoxLayout(notes);
    notesLayout->addWidget(label(QStringLiteral("ЧТО НОВОГО  /  %1").arg(QStringLiteral(VOXGIE_LAUNCHER_VERSION)), "eyebrow"));
    auto *notesBody = label(QStringLiteral("Новый главный экран: версия, запуск и управление в одном месте."), "muted"); notesBody->setObjectName("whatsNewBody"); notesLayout->addWidget(notesBody);
    auto *dismissNotes = new QPushButton(QStringLiteral("Понятно")); dismissNotes->setObjectName("dismissNotes"); notesLayout->addWidget(dismissNotes);
    notes->setVisible(configOk_ && seenNotes != QStringLiteral(VOXGIE_LAUNCHER_VERSION)); appearanceLayout->addWidget(notes);
    auto *showNotes = new QPushButton(QStringLiteral("Что нового")); showNotes->setObjectName("showNotes"); appearanceLayout->addWidget(showNotes); appearanceLayout->addStretch();
    tabs->addTab(appearance, QStringLiteral("Лаунчер"));
    auto *closeSettings = new QPushButton(QStringLiteral("Готово")); closeSettings->setObjectName("closeSettings"); dialogLayout->addWidget(closeSettings, 0, Qt::AlignRight);
    connect(settings, &QPushButton::clicked, dialog, [dialog] { dialog->show(); dialog->raise(); dialog->activateWindow(); });
    connect(closeSettings, &QPushButton::clicked, dialog, &QDialog::hide);
    connect(showNotes, &QPushButton::clicked, this, [notes] { notes->show(); });
    connect(dismissNotes, &QPushButton::clicked, this, [this, notes, defaultRoot] {
        QString error; if (!config_.saveSeenNotes(defaultRoot, QStringLiteral(VOXGIE_LAUNCHER_VERSION), &error)) {
            QMessageBox::warning(this, QStringLiteral("Что нового"), QStringLiteral("Не удалось сохранить отметку: ") + error); return;
        } notes->hide();
    });
    connect(reinstall_, &QPushButton::clicked, this, &Window::installSelected);
    connect(versionChoice_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto tag = versionChoice_->itemData(index).toString();
        if (tag.isEmpty()) return;
        auto select = [this, &tag] {
            for (int row = 0; row < table_->rowCount(); ++row)
                if (table_->item(row, 1)->text() == tag) { table_->selectRow(row); return true; }
            return false;
        };
        if (!select()) {
            const QSignalBlocker searchBlock(search_), filterBlock(filter_);
            search_->clear(); filter_->setCurrentIndex(0); populate(); select();
        }
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, [this] {
        const auto *item = table_->item(table_->currentRow(), 1);
        const QSignalBlocker blocker(versionChoice_); versionChoice_->setCurrentIndex(item ? versionChoice_->findData(item->text()) : -1);
    });

    connect(themeChoice, &QComboBox::currentIndexChanged, this, [this, themeChoice, hero, defaultRoot](int index) {
        const auto theme = themeChoice->itemData(index).toString(); QString error;
        if (!config_.saveTheme(defaultRoot, theme, &error)) {
            const QSignalBlocker block(themeChoice);
            themeChoice->setCurrentIndex(themeChoice->findData(hero->theme()));
            QMessageBox::warning(this, QStringLiteral("Оформление"), QStringLiteral("Не удалось сохранить тему: ") + error);
            return;
        }
        hero->setTheme(theme); setStyleSheet(launcherTheme(theme, darkTheme_));
    });
    auto saveAppearance = [this, darkChoice, showChanges, hero, defaultRoot, changelogDialog] {
        const bool dark = darkChoice->isChecked(), show = showChanges->isChecked(); QString error;
        if (!config_.saveAppearance(defaultRoot, dark, show, &error)) {
            const QSignalBlocker darkBlock(darkChoice), showBlock(showChanges);
            darkChoice->setChecked(darkTheme_); showChanges->setChecked(showChangelog_);
            QMessageBox::warning(this, QStringLiteral("Оформление"), QStringLiteral("Не удалось сохранить настройки: ") + error);
            return;
        }
        darkTheme_ = dark; showChangelog_ = show;
        setStyleSheet(launcherTheme(hero->theme(), darkTheme_)); updateChangelogVisibility();
        if (!showChangelog_) changelogDialog->hide();
    };
    connect(darkChoice, &QCheckBox::toggled, this, [saveAppearance](bool) { saveAppearance(); });
    connect(showChanges, &QCheckBox::toggled, this, [saveAppearance](bool) { saveAppearance(); });
    connect(install_, &QPushButton::clicked, this, &Window::installSelected);
    connect(play_, &QPushButton::clicked, this, &Window::playSelected);
    connect(chooseData_, &QPushButton::clicked, this, &Window::chooseDataRoot);
    connect(remove_, &QPushButton::clicked, this, &Window::removeSelected);
    connect(backup_, &QPushButton::clicked, this, &Window::backupSelected);
    connect(openData_, &QPushButton::clicked, this, [this] {
        if (!ensureDataDirectory(dataRoot_) || !QDesktopServices::openUrl(QUrl::fromLocalFile(dataRoot_)))
            QMessageBox::warning(this, QStringLiteral("Каталог данных"), QStringLiteral("Не удалось открыть каталог данных."));
    });
    connect(openVersions, &QPushButton::clicked, this, [this] {
        const auto path = QDir(launcherDir_).filePath("versions");
        if (!QFileInfo(path).isDir() || !safeExistingDataPath(path)) {
            QMessageBox::information(this, QStringLiteral("Папка версий"), QStringLiteral("Папка versions ещё не создана или недоступна. Новые версии игры будут установлены в: %1").arg(QDir::toNativeSeparators(path))); return;
        }
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            QMessageBox::warning(this, QStringLiteral("Папка версий"), QStringLiteral("Не удалось открыть папку: %1").arg(QDir::toNativeSeparators(path)));
    });
    connect(cancelInstall_, &QPushButton::clicked, this, [this] { if (downloader_.busy()) downloader_.cancel(); if (installCancel_) installCancel_->store(true); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &Window::updateInstallControls);
    launcherClient_.setObjectName("launcherUpdateClient");
    launcherClient_.setRepository(QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY));
    launcherClient_.setLatestOnly(true);
    checkUpdate_->setEnabled(!QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY).isEmpty());
    connect(checkUpdate_, &QPushButton::clicked, this, [this] {
        manualUpdateCheck_ = true; checkUpdate_->setEnabled(false); updateStatus_->setText(QStringLiteral("Проверяем последнюю стабильную версию лаунчера…")); launcherClient_.refresh();
    });
    connect(&launcherClient_, &GithubClient::failed, this, [this](const QString &error) {
        checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Ошибка проверки лаунчера: ") + error);
    });
    connect(&launcherClient_, &GithubClient::completed, this, [this](QJsonArray, const QVector<Release> &items) {
        Release available; QString error;
        if (!latestStableLauncherUpdate(items, QStringLiteral(VOXGIE_LAUNCHER_VERSION), &available, &error)) {
            checkUpdate_->setEnabled(true);
            updateStatus_->setText(error.isEmpty() ? QStringLiteral("Установлена последняя стабильная версия лаунчера.") : error);
            return;
        }
#ifndef Q_OS_WIN
        checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Автообновление доступно только в Windows x64.")); return;
#else
        if (QSysInfo::currentCpuArchitecture() != QStringLiteral("x86_64") || sizeof(void*) != 8) {
            checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Автообновление доступно только в Windows x64.")); return;
        }
        offerLauncherUpdate(available);
#endif
    });
    connect(&launcherDownloader_, &Downloader::progress, this, [this](qint64 done, qint64 total) {
        updateStatus_->setText(QStringLiteral("Скачиваем обновление %1: %2 / %3 МБ").arg(launcherUpdate_.tag).arg(done / 1024 / 1024).arg(total / 1024 / 1024));
    });
    connect(&launcherDownloader_, &Downloader::failed, this, [this](const QString &error) {
        checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Обновление не выполнено: ") + error); updateInstallControls();
    });
    connect(&launcherDownloader_, &Downloader::completed, this, [this](bool checked) {
        const auto archive = launcherDownloader_.takeFile();
        if (!checked || archive.isEmpty()) { checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Нет проверенной контрольной суммы обновления.")); updateInstallControls(); return; }
        launcherUpdateInstalling_ = true; updateInstallControls(); updateStatus_->setText(QStringLiteral("SHA-256 проверен. Проверяем и распаковываем обновление %1…").arg(launcherUpdate_.tag));
        const auto root = launcherDir_; const auto release = launcherUpdate_;
        auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
            const auto result = watcher->result(); watcher->deleteLater(); launcherUpdateInstalling_ = false;
            if (!result.first) { checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Обновление не выполнено: ") + result.second); }
            else { launcherUpdatePending_ = true; }
            updateInstallControls();
        });
        watcher->setFuture(QtConcurrent::run([root, release, archive] {
            QString error; const bool ok = SelfUpdate::install(root, release, archive, &error); QFile::remove(archive); return qMakePair(ok, error);
        }));
    });
    connect(filter_, &QComboBox::currentIndexChanged, this, [this] { populate(); });
    connect(search_, &QLineEdit::textChanged, this, [this] { populate(); });
    connect(refresh_, &QPushButton::clicked, this, [this] { refresh_->setEnabled(false); cancel_->setEnabled(true); client_.refresh(); });
    connect(cancel_, &QPushButton::clicked, &client_, &GithubClient::cancel);
    connect(&client_, &GithubClient::progress, this, [this](int page) { networkBadge_->setText(QStringLiteral("ОБНОВЛЯЕМ СПИСОК")); status_->setText(QStringLiteral("Получение страницы %1…").arg(page)); });
    connect(&client_, &GithubClient::failed, this, [this](const QString &error) { networkBadge_->setText(QStringLiteral("СПИСОК НЕ ОБНОВЛЁН")); refresh_->setEnabled(true); cancel_->setEnabled(false); useCache(error); });
    connect(&client_, &GithubClient::completed, this, [this](QJsonArray raw, QVector<Release> releases) {
        networkBadge_->setText(QStringLiteral("СПИСОК ОБНОВЛЁН"));
        refresh_->setEnabled(true); cancel_->setEnabled(false); catalogFromCache_ = false; releases_ = std::move(releases); populate();
        QString error; const auto now = QDateTime::currentDateTimeUtc();
        int visible = 0; for (const auto &r : releases_) if (isVisibleGameRelease(r.tag)) ++visible;
        QString text = visible == 0 ? QStringLiteral("Список релизов пуст.") : QStringLiteral("Получено релизов: %1.").arg(visible);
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
        auto token = installCancel_; auto release = installing_; const auto launcherDir = launcherDir_;
        auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this); QPointer<Window> self(this);
        status_->setText(checked ? QStringLiteral("SHA-256 GitHub совпал. Распаковка…") : QStringLiteral("Контрольной суммы GitHub нет. Распаковка…"));
        updateInstallControls();
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
            const auto result = watcher->result(); watcher->deleteLater(); extracting_ = false; installCancel_.reset();
            status_->setText(result.second); installProgress_->setValue(result.first ? 100 : 0); populate(); updateInstallControls();
        });
        watcher->setFuture(QtConcurrent::run([launcherDir, release, path, token, self] {
            auto store = InstallStore::portable(launcherDir); QString error;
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
    connect(&game_, &GameProcess::started, this, [this] { status_->setText(QStringLiteral("Игра запущена; версия и каталог данных заблокированы лаунчером.")); updateInstallControls(); });
    connect(&game_, &GameProcess::finished, this, [this](int code, bool crashed, const QString &details) {
        auto message = crashed ? QStringLiteral("Игра аварийно завершилась (код %1).").arg(code) : QStringLiteral("Игра завершилась с кодом %1.").arg(code);
        if (code != 0 && !details.isEmpty()) message += QStringLiteral("\n") + details;
        status_->setText(message); updateInstallControls();
    });
    connect(&game_, &GameProcess::failed, this, [this](const QString &error) { status_->setText(QStringLiteral("Ошибка запуска: ") + error); updateInstallControls(); });
    updateInstallControls();
    useCache(QStringLiteral("Ещё не обновлено"));
    if (!configOk_) QMessageBox::critical(this, QStringLiteral("Ошибка конфигурации"), configError);
    if (fetchOnStartup) { refresh_->click(); if (checkUpdate_->isEnabled()) { manualUpdateCheck_ = false; checkUpdate_->setEnabled(false); launcherClient_.refresh(); } }
}
void Window::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    updateChangelogVisibility();
}
void Window::updateChangelogVisibility() {
    if (!changelogPanel_ || !changelogButton_) return;
    const bool wide = width() >= 900;
    changelogPanel_->setVisible(showChangelog_ && wide);
    changelogButton_->setVisible(showChangelog_ && !wide);
}
void Window::updateChangelog(const QString &tag) {
    QString text;
    const Release *found = nullptr;
    for (const auto &r : releases_) if (r.tag == tag) { found = &r; break; }
    changelogTitle_->setText(tag.isEmpty() ? QStringLiteral("Изменения версии") : QStringLiteral("Версия %1").arg(tag));
    changelogSource_->setText(found ? (catalogFromCache_ ? QStringLiteral("GitHub Releases · офлайн-кэш") : QStringLiteral("GitHub Releases")) : QStringLiteral("GitHub Releases"));
    if (tag.isEmpty()) text = QStringLiteral("Выберите версию игры, чтобы увидеть её изменения.");
    else if (!found) text = QStringLiteral("Для этой локальной версии описание недоступно в каталоге. Обновите список при подключении к сети.");
    else if (found->body.trimmed().isEmpty()) text = QStringLiteral("Автор не добавил описание к этому релизу.");
    else {
        text = found->body;
        if (found->bodyTruncated) text += QStringLiteral("\n\nОписание сокращено: превышен лимит размера.");
    }
    const auto flags = QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML;
    changelog_->document()->setMarkdown(text, flags);
    compactChangelog_->document()->setMarkdown(text, flags);
    changelog_->moveCursor(QTextCursor::Start); compactChangelog_->moveCursor(QTextCursor::Start);
}
bool Window::confirmOptional(const QString &key, const QString &title, const QString &message) {
    if (hiddenPrompts_.contains(key)) return true;
    QMessageBox box(QMessageBox::Question, title, message, QMessageBox::Yes | QMessageBox::No, this);
    box.setObjectName(QStringLiteral("optionalPrompt")); box.setTextFormat(Qt::PlainText); box.setDefaultButton(QMessageBox::No);
    auto *check = new QCheckBox(QStringLiteral("Не показывать снова"), &box); check->setObjectName("dontShowAgain"); check->setEnabled(configOk_); box.setCheckBox(check);
    const auto answer = box.exec();
    if (answer != QMessageBox::Yes) return false;
    if (check->isChecked()) {
        auto hidden = hiddenPrompts_; hidden.append(key); QString error;
        if (config_.saveHiddenPrompts(dataRoot_, hidden, &error)) hiddenPrompts_ = hidden;
        else QMessageBox::warning(this, QStringLiteral("Предупреждения"), QStringLiteral("Не удалось сохранить настройку: ") + error);
    }
    return true;
}
void Window::offerLauncherUpdate(const Release &available) {
    const auto key = QStringLiteral("update-") + QString::fromLatin1(QCryptographicHash::hash(available.tag.toUtf8(), QCryptographicHash::Sha256).toHex());
    if (!manualUpdateCheck_ && hiddenPrompts_.contains(key)) { checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Обновление %1 отложено. Можно проверить снова в настройках.").arg(available.tag)); return; }
    if (findChild<QMessageBox *>(QStringLiteral("launcherUpdatePrompt"))) return;
    updateStatus_->setText(QStringLiteral("Доступен лаунчер %1 · ожидаем подтверждения").arg(available.tag));
    auto *prompt = new QMessageBox(QMessageBox::Question, QStringLiteral("Обновление лаунчера"),
        QStringLiteral("Доступна новая версия лаунчера %1 (сейчас %2). Скачать и установить обновление?\n\nЛаунчер перезапустится после завершения игры и текущих операций.")
            .arg(available.tag, QStringLiteral(VOXGIE_LAUNCHER_VERSION)), QMessageBox::Yes | QMessageBox::No, this);
    prompt->setObjectName("launcherUpdatePrompt"); prompt->setTextFormat(Qt::PlainText);
    prompt->setDefaultButton(QMessageBox::Yes); prompt->setAttribute(Qt::WA_DeleteOnClose);
    auto *check = new QCheckBox(QStringLiteral("Не показывать снова для этой версии"), prompt); check->setObjectName("dontShowAgain"); check->setEnabled(configOk_); prompt->setCheckBox(check);
    connect(prompt, &QMessageBox::finished, this, [this, available, check, key](int answer) {
        if (check->isChecked() && !hiddenPrompts_.contains(key)) {
            auto hidden = hiddenPrompts_; hidden.append(key); QString error;
            if (config_.saveHiddenPrompts(dataRoot_, hidden, &error)) hiddenPrompts_ = hidden;
            else QMessageBox::warning(this, QStringLiteral("Предупреждения"), QStringLiteral("Не удалось сохранить настройку: ") + error);
        }
        if (answer != QMessageBox::Yes) {
            checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Обновление %1 отложено. Можно проверить снова в настройках.").arg(available.tag)); return;
        }
        Asset asset; QString error;
        if (!selectLauncherAsset(available, QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY), &asset, &error) ||
            !SelfUpdate::initialize(launcherDir_, &error)) {
            checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Обновление не начато: ") + error); return;
        }
        launcherUpdate_ = available;
        if (!launcherDownloader_.startLauncher(available, QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY), SelfUpdate::temporaryDirectory(launcherDir_), &error)) {
            checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Ошибка загрузки обновления: ") + error); return;
        }
        updateStatus_->setText(QStringLiteral("Загружаем обновление лаунчера %1…").arg(available.tag)); updateInstallControls();
    });
    prompt->open();
}
void Window::populate() {
    QString previous;
    if (auto *item = table_->item(table_->currentRow(), 1)) previous = item->text();
    QSignalBlocker block(table_); QSignalBlocker comboBlock(versionChoice_); table_->setRowCount(0); versionChoice_->clear();
    auto listed = releases_;
    const auto portable = InstallStore::portable(launcherDir_);
    const InstallStore legacy(QDir(dataRoot_).filePath("games"));
    for (const auto &local : {portable.localReleases(), legacy.localReleases()}) {
        for (const auto &r : local) {
            bool exists = false; for (const auto &online : listed) if (online.tag == r.tag) { exists = true; break; }
            if (!exists) listed.push_back(r);
        }
    }
    std::sort(listed.begin(), listed.end(), [](const Release &a, const Release &b) {
        return a.published != b.published ? a.published > b.published : a.tag < b.tag;
    });
    int selectedRow = -1;
    for (const auto &r : listed) {
        if (!isVisibleGameRelease(r.tag)) continue;
        const QFileInfo newPath(portable.versionPath(r.tag)), oldPath(legacy.versionPath(r.tag));
        const bool current = newPath.exists() || newPath.isSymLink();
        const bool old = oldPath.exists() || oldPath.isSymLink();
        const QString installed = current ? QStringLiteral("Установлена") : old ? QStringLiteral("Старая папка") : QStringLiteral("Не установлена");
        versionChoice_->addItem(QStringLiteral("%1  ·  %2").arg(r.tag, installed), r.tag);
        if ((filter_->currentIndex() == 1 && r.prerelease) || (filter_->currentIndex() == 2 && !r.prerelease)) continue;
        if (!search_->text().trimmed().isEmpty() && !r.tag.contains(search_->text().trimmed(), Qt::CaseInsensitive) &&
            !r.name.contains(search_->text().trimmed(), Qt::CaseInsensitive)) continue;
        if (filter_->currentIndex() == 3 && !current && !old) continue;
        const int row = table_->rowCount(); table_->insertRow(row);
        const QStringList values{r.name, r.tag, r.published.toString("yyyy-MM-dd"), r.prerelease ? QStringLiteral("Предрелиз") : QStringLiteral("Стабильная"), installed};
        for (int i = 0; i < values.size(); ++i) {
            auto *item = new QTableWidgetItem(values[i]); item->setToolTip(values[i]); table_->setItem(row, i, item);
        }
        if (r.tag == previous) selectedRow = row;
    }
    if (selectedRow < 0 && table_->rowCount()) selectedRow = 0;
    if (selectedRow >= 0) table_->selectRow(selectedRow);
    versionChoice_->setCurrentIndex(selectedRow >= 0 ? versionChoice_->findData(table_->item(selectedRow, 1)->text()) : -1);
    listCount_->setText(table_->rowCount() ? QStringLiteral("Версий в списке: %1").arg(table_->rowCount()) : QStringLiteral("Ничего не найдено · измените поиск или фильтр"));
    updateInstallControls();
}
void Window::useCache(const QString &reason) {
    QJsonArray raw; QDateTime fetched; QString error; QVector<Release> cached;
    if (cache_.load(&raw, &fetched, &error) && parseReleases(raw, &cached, &error)) {
        catalogFromCache_ = true; releases_ = std::move(cached); populate();
        status_->setText(reason + QStringLiteral(". Офлайн-кэш от %1 UTC; сведения могут устареть.").arg(fetched.toString("yyyy-MM-dd HH:mm:ss")));
    } else {
        // Keep an already displayed list; do not silently present it as fresh.
        populate();
        status_->setText(reason + QStringLiteral(". Кэш недоступен: ") + error);
    }
}

void Window::updateInstallControls() {
    const bool busy = downloader_.busy() || extracting_ || verifying_ || backing_ || game_.busy() || launcherDownloader_.busy() || launcherUpdateInstalling_ || launcherUpdatePending_;
    if (launcherUpdatePending_) {
        if (game_.busy()) updateStatus_->setText(QStringLiteral("Обновление %1 готово. Ожидаем завершения игры перед перезапуском.").arg(launcherUpdate_.tag));
        else if (downloader_.busy() || extracting_ || verifying_ || backing_)
            updateStatus_->setText(QStringLiteral("Обновление %1 готово. Ожидаем завершения текущей операции.").arg(launcherUpdate_.tag));
        else updateStatus_->setText(QStringLiteral("Обновление %1 готово. Перезапускаем лаунчер…").arg(launcherUpdate_.tag));
    }
    if (launcherUpdatePending_ && !launcherApplyQueued_ && !downloader_.busy() && !extracting_ && !verifying_ && !backing_ && !game_.busy()) {
        launcherApplyQueued_ = true; QTimer::singleShot(0, this, &Window::tryApplyLauncherUpdate);
    }
    cancelInstall_->setEnabled(downloader_.busy() || extracting_ || backing_);
    cancelInstall_->setVisible(downloader_.busy() || extracting_ || backing_);
    installProgress_->setVisible(downloader_.busy() || extracting_ || verifying_ || backing_);
#ifdef Q_OS_WIN
    const bool platform = QSysInfo::currentCpuArchitecture() == QStringLiteral("x86_64") && sizeof(void*) == 8;
#else
    const bool platform = false;
#endif
    auto *tagItem = table_->item(table_->currentRow(), 1);
    const QString tag = tagItem ? tagItem->text() : QString();
    const auto chosen = InstallStore::forExisting(launcherDir_, dataRoot_, tag);
    const QFileInfo path(chosen.versionPath(tag));
    const bool installed = !tag.isEmpty() && (path.exists() || path.isSymLink());
    bool online = false; for (const auto &r : releases_) if (r.tag == tag) { online = true; break; }
    const bool legacy = installed && chosen.versionPath(tag) != InstallStore::portable(launcherDir_).versionPath(tag);
    const bool supported = isSupportedGameTag(tag);
    selectedVersion_->setText(tag.isEmpty() ? QStringLiteral("—") : tag);
    updateChangelog(tag);
    selectedStatus_->setText(tag.isEmpty() ? QStringLiteral("Выберите версию в списке") :
        !supported ? (installed ? QStringLiteral("Установлена · совместимость не проверена") : QStringLiteral("Не установлена · совместимость не проверена")) :
        legacy ? QStringLiteral("Старая папка · доступна для запуска. Новая установка будет рядом с лаунчером.") :
        installed ? QStringLiteral("Установлена · файлы проверяются перед запуском") : QStringLiteral("Ещё не установлена · выберите «Установить», чтобы начать"));
    install_->setText(QStringLiteral("Установить версию"));
    install_->setVisible(!installed); play_->setVisible(installed);
    reinstall_->setEnabled(platform && configOk_ && !busy && installed && online);
    versionChoice_->setEnabled(!busy && versionChoice_->count() > 0);
    install_->setEnabled(platform && configOk_ && !busy && !tag.isEmpty() && online);
    play_->setEnabled(platform && configOk_ && !busy && installed);
    play_->setToolTip(!platform ? QStringLiteral("Запуск доступен в Windows x64") :
        tag.isEmpty() ? QStringLiteral("Сначала выберите версию в списке") :
        !supported ? QStringLiteral("Можно запустить после предупреждения о непроверенной версии") :
        !installed ? QStringLiteral("Сначала установите выбранную версию") :
        busy ? QStringLiteral("Дождитесь завершения текущей операции") : QStringLiteral("Проверить файлы и запустить игру"));
    install_->setToolTip(!platform ? QStringLiteral("Установка доступна в Windows x64") :
        !online ? QStringLiteral("Обновите список: для загрузки нужен доступный онлайн-релиз") :
        busy ? QStringLiteral("Дождитесь завершения текущей операции") : QStringLiteral("Установить выбранную версию рядом с лаунчером"));
    chooseData_->setEnabled(configOk_ && !busy);
    remove_->setEnabled(configOk_ && !busy && installed);
    backup_->setEnabled(configOk_ && !busy && supported);
    backup_->setToolTip(supported ? QStringLiteral("Создать копию закрытого мира выбранной версии") : QStringLiteral("Резервное копирование для этой версии ещё не проверено"));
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
    const auto destination = QDir(launcherDir_).filePath("versions");
    const auto installKey = asset.digest.isEmpty() ? QStringLiteral("install-no-digest") : QStringLiteral("install-with-digest");
    if (!confirmOptional(installKey, QStringLiteral("Установка версии"),
        QStringLiteral("Установить %1 рядом с лаунчером?\n\n%2\n\n%3\n\nКаталог должен быть доступен для записи. Миры и старые установки не перемещаются.")
            .arg(installing_.tag, QDir::toNativeSeparators(destination), note))) return;
    auto store = InstallStore::portable(launcherDir_);
    if (!store.initialize(&error)) {
        QMessageBox::warning(this, QStringLiteral("Установка"), QStringLiteral("Не удалось создать каталог versions рядом с лаунчером: %1\n\nПереместите лаунчер в папку с правом записи, например не в Program Files.").arg(error)); return;
    }
    const auto temp = store.temporaryPath();
    if (!downloader_.start(installing_, temp, &error)) { QMessageBox::warning(this, QStringLiteral("Установка"), error); return; }
    installProgress_->setValue(0); status_->setText(QStringLiteral("Загрузка архива…")); updateInstallControls();
}
void Window::closeEvent(QCloseEvent *event) {
    if (extracting_ || verifying_ || backing_ || launcherUpdateInstalling_ || game_.busy()) {
        QMessageBox::information(this, QStringLiteral("Лаунчер занят"), QStringLiteral("Дождитесь завершения операции или игры перед закрытием лаунчера.")); event->ignore(); return;
    }
    if (downloader_.busy()) downloader_.cancel();
    if (launcherDownloader_.busy()) launcherDownloader_.cancel();
    QMainWindow::closeEvent(event);
}

void Window::playSelected() {
    auto *item = table_->item(table_->currentRow(), 1);
    if (!item || downloader_.busy() || extracting_ || verifying_ || game_.busy()) return;
    const QString tag = item->text();
    const auto id = QString::fromLatin1(QCryptographicHash::hash(tag.toUtf8(), QCryptographicHash::Sha256).toHex());
    const auto worldsRoot = QDir(dataRoot_).absoluteFilePath("worlds/" + id);
    const auto settings = QDir(dataRoot_).absoluteFilePath("profiles/" + id + "/settings.cfg");
    const bool checked = isSupportedGameTag(tag);
    const bool legacy = usesLegacySingleWorld(tag);
    const QString warning = legacy
        ? QStringLiteral("В этой старой версии нет нового выбора миров. Она использует прежний мир:\n%1\n\nСовместимость миров между версиями не гарантируется. Сделайте резервную копию. Продолжить?").arg(QDir(worldsRoot).filePath("default"))
        : checked
        ? QStringLiteral("Вы сможете выбрать или создать мир в меню игры. Каталог миров версии %1:\n%2\n\nПрежний мир default остаётся в этом каталоге. Совместимость миров между версиями не гарантируется; сделайте резервную копию. Продолжить?").arg(tag, worldsRoot)
        : QStringLiteral("Версия %1 ещё не проверена. Будет передан каталог миров, без выбора конкретного мира:\n%2\n\nИгра может не поддерживать этот аргумент, использовать другие данные или не запуститься. Изоляция и совместимость не гарантированы. Создайте резервные копии важных миров. Продолжить?").arg(tag, worldsRoot);
    const auto promptKey = legacy ? QStringLiteral("play-legacy") : checked ? QStringLiteral("play-picker") :
        QStringLiteral("play-unknown-") + QString::fromLatin1(QCryptographicHash::hash(tag.toUtf8(), QCryptographicHash::Sha256).toHex());
    if (!confirmOptional(promptKey, QStringLiteral("Мир и резервная копия"), warning)) return;
    verifying_ = true; installProgress_->setRange(0, 0); status_->setText(QStringLiteral("Проверка всех файлов версии…")); updateInstallControls();
    using Result = QPair<std::shared_ptr<VerifiedInstall>, QString>;
    auto *watcher = new QFutureWatcher<Result>(this); const auto store = InstallStore::forExisting(launcherDir_, dataRoot_, tag);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, worldsRoot, settings] {
        auto result = watcher->result(); watcher->deleteLater(); verifying_ = false; installProgress_->setRange(0, 100); installProgress_->setValue(0);
        if (!result.first) { status_->setText(QStringLiteral("Запуск отменён: ") + result.second); updateInstallControls(); return; }
        QString error; if (!game_.start(result.first, worldsRoot, settings, &error)) status_->setText(QStringLiteral("Запуск отменён: ") + error);
        else status_->setText(QStringLiteral("Запуск игры…"));
        updateInstallControls();
    });
    watcher->setFuture(QtConcurrent::run([store, tag] { QString error; auto lease = store.acquireVerified(tag, &error); return qMakePair(lease, error); }));
}

void Window::chooseDataRoot() {
    if (!configOk_ || downloader_.busy() || extracting_ || verifying_ || game_.busy()) return;
    const auto chosen = QFileDialog::getExistingDirectory(this, QStringLiteral("Каталог данных VoxGie Launcher"), dataRoot_);
    if (chosen.isEmpty()) return;
    if (!confirmOptional(QStringLiteral("change-data-root"), QStringLiteral("Смена каталога"), QStringLiteral("Выберите отдельный записываемый каталог, не Program Files. Данные и миры не будут перемещены или удалены. Лаунчер будет использовать:\n%1\n\nПродолжить?").arg(chosen))) return;
    QString error; if (!config_.save(chosen, &error)) { QMessageBox::warning(this, QStringLiteral("Каталог данных"), error); return; }
    dataRoot_ = QDir::cleanPath(chosen); populate(); status_->setText(QStringLiteral("Каталог данных: ") + dataRoot_);
}

void Window::removeSelected() {
    auto *item = table_->item(table_->currentRow(), 1);
    if (!item || downloader_.busy() || extracting_ || verifying_ || game_.busy()) return;
    const auto tag = item->text();
    const auto store = InstallStore::forExisting(launcherDir_, dataRoot_, tag);
    if (!confirmOptional(QStringLiteral("remove-version"), QStringLiteral("Удалить версию"),
        QStringLiteral("Удалить игровые файлы версии %1?\n%2\n\nМиры, настройки и другие установки останутся без изменений. Если скрыть это подтверждение, следующие версии будут удаляться сразу после нажатия кнопки.").arg(tag, QDir::toNativeSeparators(store.versionPath(tag))))) return;
    verifying_ = true; updateInstallControls(); status_->setText(QStringLiteral("Удаление игровых файлов…"));
    auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const auto result = watcher->result(); watcher->deleteLater(); verifying_ = false;
        status_->setText(result.first ? QStringLiteral("Версия удалена; миры и настройки сохранены.") : QStringLiteral("Ошибка удаления: ") + result.second);
        populate(); updateInstallControls();
    });
    watcher->setFuture(QtConcurrent::run([store, tag] { QString error; bool ok = store.removeVersion(tag, &error); return qMakePair(ok, error); }));
}

void Window::backupSelected() {
    auto *item = table_->item(table_->currentRow(), 1);
    if (!item || downloader_.busy() || extracting_ || verifying_ || backing_ || game_.busy()) return;
    const auto tag = item->text();
    if (!isSupportedGameTag(tag)) {
        QMessageBox::warning(this, QStringLiteral("Резервная копия"), QStringLiteral("Формат блокировки этой версии не подтверждён.")); return;
    }
    const auto id = QString::fromLatin1(QCryptographicHash::hash(tag.toUtf8(), QCryptographicHash::Sha256).toHex());
    const auto worldsRoot = QDir(dataRoot_).absoluteFilePath("worlds/" + id);
    QString world = QDir(worldsRoot).filePath("default");
    if (!usesLegacySingleWorld(tag)) {
        if (!QFileInfo(worldsRoot).isDir() || !safeExistingDataPath(worldsRoot)) {
            QMessageBox::information(this, QStringLiteral("Резервная копия"), QStringLiteral("Каталог миров пока не создан или недоступен.")); return;
        }
        world = QFileDialog::getExistingDirectory(this, QStringLiteral("Выберите мир версии %1 для резервного копирования").arg(tag), worldsRoot);
        if (world.isEmpty()) return;
        const QFileInfo selected(world), parent(selected.absolutePath());
#ifdef Q_OS_WIN
        const auto sensitivity = Qt::CaseInsensitive;
#else
        const auto sensitivity = Qt::CaseSensitive;
#endif
        if (!safeExistingDataPath(world) || !selected.isDir() || parent.canonicalFilePath().isEmpty() ||
            parent.canonicalFilePath().compare(QFileInfo(worldsRoot).canonicalFilePath(), sensitivity) != 0) {
            QMessageBox::warning(this, QStringLiteral("Резервная копия"), QStringLiteral("Выберите непосредственный каталог мира внутри папки выбранной версии.")); return;
        }
    }
    const auto backups = QDir(dataRoot_).absoluteFilePath("backups/" + id);
    if (!confirmOptional(QStringLiteral("backup"), QStringLiteral("Резервная копия"), QStringLiteral("Скопировать закрытый мир:\n%1\n\nВ новый каталог внутри %2? Действующий мир не изменяется.").arg(QDir::toNativeSeparators(world), QDir::toNativeSeparators(backups)))) return;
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

void Window::tryApplyLauncherUpdate() {
    launcherApplyQueued_ = false;
    if (!launcherUpdatePending_ || downloader_.busy() || extracting_ || verifying_ || backing_ || game_.busy()) return;
    updateStatus_->setText(QStringLiteral("Запускаем обновление %1 и ожидаем подтверждения…").arg(launcherUpdate_.tag));
    updateStatus_->repaint();
    QString error; const auto updated = SelfUpdate::currentExecutable(launcherDir_, &error);
    if (!updated.isEmpty() && SelfUpdate::handoff(launcherDir_, updated, &error)) {
        launcherUpdatePending_ = false; QCoreApplication::quit(); return;
    }
    if (!updated.isEmpty()) { QString rollbackError; SelfUpdate::rollback(launcherDir_, updated, &rollbackError); }
    launcherUpdatePending_ = false; checkUpdate_->setEnabled(true);
    updateStatus_->setText(QStringLiteral("Новая версия не запустилась, продолжаем работу: ") + error);
    updateInstallControls();
}
