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
#include <QLineEdit>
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

Window::Window(QWidget *parent, bool fetchOnStartup, const QString &launcherDir) : QMainWindow(parent), client_(nullptr, this), launcherClient_(nullptr, this), downloader_(nullptr, this), launcherDownloader_(nullptr, this), game_(this),
    cache_(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("release-cache.json")),
    config_(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("launcher.json")) {
    const auto defaultRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QString configError, theme = QStringLiteral("meadow"), seenNotes; configOk_ = config_.load(defaultRoot, &dataRoot_, &configError, &theme, &seenNotes);
    if (!configOk_) dataRoot_ = defaultRoot;
    launcherDir_ = launcherDir.isEmpty() ? SelfUpdate::rootForExecutable(QCoreApplication::applicationDirPath()) : launcherDir;
    setWindowTitle(QStringLiteral("VoxGie Launcher"));
    resize(1280, 850);
    setMinimumSize(600, 520);
    setStyleSheet(launcherTheme(theme));

    auto label = [](const QString &text, const char *name) {
        auto *l = new QLabel(text); l->setObjectName(name); l->setWordWrap(true); return l;
    };
    auto *central = new QWidget(this); central->setObjectName("central");
    auto *shell = new QHBoxLayout(central); shell->setContentsMargins(0, 0, 0, 0); shell->setSpacing(0);

    sidebar_ = new QWidget; sidebar_->setObjectName("sidebar"); sidebar_->setFixedWidth(214);
    auto *side = new QVBoxLayout(sidebar_); side->setContentsMargins(24, 30, 24, 24); side->setSpacing(0);
    auto *brandRow = new QHBoxLayout; brandRow->setSpacing(11); brandRow->addWidget(new VoxelMark);
    auto *brandText = new QVBoxLayout; brandText->setSpacing(0);
    brandText->addWidget(label(QStringLiteral("VoxGie"), "brand"));
    brandText->addWidget(label(QStringLiteral("ЛАУНЧЕР"), "brandSub"));
    brandRow->addLayout(brandText); brandRow->addStretch(); side->addLayout(brandRow);
    side->addSpacing(42); side->addWidget(label(QStringLiteral("БИБЛИОТЕКА"), "dim")); side->addSpacing(12);
    auto *navGame = new QPushButton(QStringLiteral("  ◈   Играть")); navGame->setObjectName("navGame"); side->addWidget(navGame);
    side->addSpacing(8); auto *navVersions = new QPushButton(QStringLiteral("  ▦   Версии")); navVersions->setObjectName("navVersions"); side->addWidget(navVersions);
    side->addSpacing(8); auto *navManage = new QPushButton(QStringLiteral("  ◇   Миры и файлы")); navManage->setObjectName("navManage"); side->addWidget(navManage);
    side->addSpacing(28); side->addWidget(label(QStringLiteral("ТВОИ МИРЫ"), "eyebrow")); side->addSpacing(8);
    side->addWidget(label(QStringLiteral("Версии и сохранения находятся отдельно."), "muted"));
    side->addStretch();
    side->addWidget(label(QStringLiteral("ВОКСЕЛЬНАЯ ВСЕЛЕННАЯ"), "eyebrow")); side->addSpacing(8);
    side->addWidget(label(QStringLiteral("Создавай. Исследуй. Возвращайся."), "muted")); side->addSpacing(20);
    side->addWidget(label(QStringLiteral("LAUNCHER  /  %1").arg(QStringLiteral(VOXGIE_LAUNCHER_VERSION)), "dim"));
    shell->addWidget(sidebar_);

    auto *scroll = new QScrollArea; scroll->setWidgetResizable(true); scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget; content->setObjectName("mainContent");
    auto *layout = new QVBoxLayout(content); layout->setContentsMargins(28, 22, 28, 26); layout->setSpacing(14);
    auto *top = new QHBoxLayout; auto *heading = new QVBoxLayout; heading->setSpacing(3);
    heading->addWidget(label(QStringLiteral("VOXGIE  /  ЛАУНЧЕР"), "eyebrow"));
    heading->addWidget(label(QStringLiteral("Твоё приключение"), "title"));
    heading->addWidget(label(QStringLiteral("Выбери версию, установи и играй."), "muted"));
    top->addLayout(heading); top->addStretch();
    networkBadge_ = label(QStringLiteral("КАТАЛОГ РЕЛИЗОВ"), "badge"); networkBadge_->setWordWrap(false); top->addWidget(networkBadge_, 0, Qt::AlignTop);
    layout->addLayout(top);
    auto *themeRow = new QHBoxLayout;
    themeRow->addWidget(label(QStringLiteral("ОФОРМЛЕНИЕ"), "eyebrow"));
    auto *themeChoice = new QComboBox; themeChoice->setObjectName("themeChoice");
    themeChoice->setAccessibleName(QStringLiteral("Тема оформления"));
    themeChoice->addItem(QStringLiteral("Луга"), QStringLiteral("meadow"));
    themeChoice->addItem(QStringLiteral("Закат"), QStringLiteral("dusk"));
    themeChoice->addItem(QStringLiteral("Звёздная ночь"), QStringLiteral("night"));
    themeChoice->addItem(QStringLiteral("Снежный лес"), QStringLiteral("winter"));
    themeChoice->addItem(QStringLiteral("Светящаяся пещера"), QStringLiteral("cave"));
    themeChoice->addItem(QStringLiteral("Побережье 0.0.6"), QStringLiteral("coast"));
    themeChoice->addItem(QStringLiteral("Лес 0.0.6"), QStringLiteral("forest"));
    themeChoice->addItem(QStringLiteral("Пустыня 0.0.6"), QStringLiteral("desert"));
    themeChoice->setCurrentIndex(qMax(0, themeChoice->findData(theme)));
    themeChoice->setEnabled(configOk_); themeRow->addWidget(themeChoice); themeRow->addStretch();
    layout->addLayout(themeRow);

    auto *notes = new QWidget; notes->setObjectName("whatsNewCard");
    auto *notesLayout = new QVBoxLayout(notes); notesLayout->setContentsMargins(20, 16, 20, 16); notesLayout->setSpacing(7);
    auto *notesHeader = new QHBoxLayout;
    notesHeader->addWidget(label(QStringLiteral("ЧТО НОВОГО  /  %1").arg(QStringLiteral(VOXGIE_LAUNCHER_VERSION)), "eyebrow"));
    notesHeader->addStretch();
    auto *dismissNotes = new QPushButton(QStringLiteral("Понятно")); dismissNotes->setObjectName("dismissNotes");
    notesHeader->addWidget(dismissNotes); notesLayout->addLayout(notesHeader);
    auto *notesBody = label(QStringLiteral("Новый интерфейс · Миры VoxGie 0.0.6 · Будущие версии доступны с предупреждением о непроверенной совместимости."), "muted");
    notesBody->setObjectName("whatsNewBody"); notesLayout->addWidget(notesBody);
    notes->setVisible(configOk_ && seenNotes != QStringLiteral(VOXGIE_LAUNCHER_VERSION));
    layout->addWidget(notes);
    connect(dismissNotes, &QPushButton::clicked, this, [this, notes, defaultRoot] {
        QString error;
        if (!config_.saveSeenNotes(defaultRoot, QStringLiteral(VOXGIE_LAUNCHER_VERSION), &error)) {
            QMessageBox::warning(this, QStringLiteral("Что нового"), QStringLiteral("Не удалось сохранить отметку: ") + error); return;
        }
        notes->hide();
    });

    auto *hero = new HeroBanner; hero->setTheme(theme); auto *heroLayout = new QVBoxLayout(hero); heroLayout->setContentsMargins(32, 28, 32, 27); heroLayout->setSpacing(6);
    heroLayout->addWidget(label(QStringLiteral("VOXGIE  /  ТВОЯ ПЕСОЧНИЦА"), "heroEyebrow")); heroLayout->addSpacing(5);
    heroLayout->addWidget(label(QStringLiteral("Твой мир.\nТвои правила."), "heroTitle"));
    heroLayout->addWidget(label(QStringLiteral("Маленькие блоки. Большие приключения."), "heroDescription")); heroLayout->addStretch();
    auto *chips = new QHBoxLayout; chips->setSpacing(8);
    chips->addWidget(label(QStringLiteral("ВОКСЕЛИ 10 СМ"), "heroChip")); chips->addWidget(label(QStringLiteral("СВОЙ МИР"), "heroChip")); chips->addStretch(); heroLayout->addLayout(chips);
    // Added below the library so primary actions remain visible on small screens.

    cards_ = new QBoxLayout(QBoxLayout::LeftToRight); cards_->setSpacing(16);
    auto *versionsCard = new QWidget; versionsCard->setObjectName("card");
    auto *versionsLayout = new QVBoxLayout(versionsCard); versionsLayout->setContentsMargins(20, 20, 20, 18); versionsLayout->setSpacing(12);
    auto *versionsHead = new QHBoxLayout; auto *versionHeadText = new QVBoxLayout; versionHeadText->setSpacing(2);
    versionHeadText->addWidget(label(QStringLiteral("01  /  ВЫБЕРИ ВЕРСИЮ"), "eyebrow"));
    versionHeadText->addWidget(label(QStringLiteral("Версии игры"), "sectionTitle"));
    listCount_ = label(QStringLiteral("Пока ничего не выбрано"), "dim"); versionHeadText->addWidget(listCount_);
    versionsHead->addLayout(versionHeadText); versionsHead->addStretch();
    filter_ = new QComboBox; filter_->setObjectName("releaseFilter"); filter_->addItems({QStringLiteral("Все версии"), QStringLiteral("Стабильные"), QStringLiteral("Предварительные"), QStringLiteral("Установленные")});
    filter_->setAccessibleName(QStringLiteral("Фильтр канала релизов")); versionsHead->addWidget(filter_); versionsLayout->addLayout(versionsHead);
    search_ = new QLineEdit; search_->setObjectName("releaseSearch");
    search_->setPlaceholderText(QStringLiteral("Поиск по названию или тегу версии"));
    search_->setAccessibleName(QStringLiteral("Поиск версии игры")); search_->setClearButtonEnabled(true);
    versionsLayout->addWidget(search_);
    table_ = new QTableWidget(0, 5); table_->setObjectName("releaseTable");
    table_->setHorizontalHeaderLabels({QStringLiteral("РЕЛИЗ"), QStringLiteral("ТЕГ"), QStringLiteral("ДАТА UTC"), QStringLiteral("КАНАЛ"), QStringLiteral("СТАТУС")});
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers); table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection); table_->setAlternatingRowColors(true); table_->setShowGrid(false);
    table_->setMinimumHeight(210); table_->verticalHeader()->setDefaultSectionSize(48); table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->setAccessibleName(QStringLiteral("Доступные версии игры"));
    versionsLayout->addWidget(table_, 1);
    auto *versionFooter = new QHBoxLayout;
    auto *dateHint = label(QStringLiteral("Сначала новые по дате публикации"), "dim"); versionFooter->addWidget(dateHint, 1);
    refresh_ = new QPushButton(QStringLiteral("Обновить список")); refresh_->setObjectName("quiet");
    cancel_ = new QPushButton(QStringLiteral("Отменить")); cancel_->setObjectName("quiet"); cancel_->setEnabled(false);
    versionFooter->addWidget(refresh_); versionFooter->addWidget(cancel_); versionsLayout->addLayout(versionFooter);
    // Place the play panel before the library on narrow windows.

    auto *profile = new QWidget; profile->setObjectName("playCard");
    auto *profileLayout = new QVBoxLayout(profile); profileLayout->setContentsMargins(22, 20, 22, 20); profileLayout->setSpacing(10);
    profileLayout->addWidget(label(QStringLiteral("02  /  НАЧНИ ИГРАТЬ"), "eyebrow"));
    selectedVersion_ = label(QStringLiteral("—"), "selectedVersion"); selectedVersion_->setTextFormat(Qt::PlainText); profileLayout->addWidget(selectedVersion_);
    selectedStatus_ = label(QStringLiteral("Выберите версию в списке"), "selectedStatus"); selectedStatus_->setTextFormat(Qt::PlainText); profileLayout->addWidget(selectedStatus_);
    profileLayout->addSpacing(2);
    play_ = new QPushButton(QStringLiteral("Играть  →")); play_->setObjectName("primary"); play_->setAccessibleName(QStringLiteral("Запустить выбранную версию")); profileLayout->addWidget(play_);
    install_ = new QPushButton(QStringLiteral("Установить")); install_->setObjectName("installGame"); profileLayout->addWidget(install_);
    auto *divider = new QFrame; divider->setFrameShape(QFrame::HLine); divider->setStyleSheet("color: #29403c;"); profileLayout->addWidget(divider);
    auto *advancedToggle = new QToolButton; advancedToggle->setObjectName("manageToggle");
    advancedToggle->setText(QStringLiteral("Миры и управление")); advancedToggle->setCheckable(true);
    advancedToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); advancedToggle->setArrowType(Qt::RightArrow);
    advancedToggle->setAccessibleName(QStringLiteral("Показать управление мирами и версиями"));
    profileLayout->addWidget(advancedToggle);
    auto *advanced = new QWidget; advanced->setObjectName("managePanel");
    auto *advancedLayout = new QVBoxLayout(advanced); advancedLayout->setContentsMargins(0, 2, 0, 0); advancedLayout->setSpacing(8);
    advancedLayout->addWidget(label(QStringLiteral("Для проверенных версий миры разделены. Новые версии могут работать иначе."), "muted"));
    backup_ = new QPushButton(QStringLiteral("Резервная копия мира")); backup_->setObjectName("quiet"); advancedLayout->addWidget(backup_);
    chooseData_ = new QPushButton(QStringLiteral("Выбрать каталог данных…")); chooseData_->setObjectName("quiet"); advancedLayout->addWidget(chooseData_);
    openData_ = new QPushButton(QStringLiteral("Открыть данные и миры")); openData_->setObjectName("openData"); advancedLayout->addWidget(openData_);
    auto *openVersions = new QPushButton(QStringLiteral("Открыть папку версий"));
    openVersions->setObjectName("openVersions"); advancedLayout->addWidget(openVersions);
    remove_ = new QPushButton(QStringLiteral("Удалить выбранную версию…")); remove_->setObjectName("quiet"); advancedLayout->addWidget(remove_);
    advanced->hide(); profileLayout->addWidget(advanced);
    connect(advancedToggle, &QToolButton::toggled, this, [advanced, advancedToggle](bool open) {
        advanced->setVisible(open); advancedToggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        advancedToggle->setAccessibleName(open ? QStringLiteral("Скрыть управление мирами и версиями") : QStringLiteral("Показать управление мирами и версиями"));
    });
    profileLayout->addStretch(); cards_->addWidget(profile, 2); cards_->addWidget(versionsCard, 3); layout->addLayout(cards_);
    layout->addWidget(hero);
    connect(navGame, &QPushButton::clicked, this, [scroll, profile] { scroll->ensureWidgetVisible(profile); });
    connect(navVersions, &QPushButton::clicked, this, [scroll, versionsCard, this] { scroll->ensureWidgetVisible(versionsCard); search_->setFocus(); });
    connect(navManage, &QPushButton::clicked, this, [scroll, profile, advancedToggle] { advancedToggle->setChecked(true); scroll->ensureWidgetVisible(profile); });

    auto *activity = new QWidget; activity->setObjectName("statusCard"); auto *activityLayout = new QVBoxLayout(activity);
    activityLayout->setContentsMargins(18, 15, 18, 15); activityLayout->setSpacing(9);
    auto *activityHeader = new QHBoxLayout; activityHeader->addWidget(label(QStringLiteral("СОСТОЯНИЕ"), "eyebrow")); activityHeader->addStretch();
    cancelInstall_ = new QPushButton(QStringLiteral("Отменить операцию")); cancelInstall_->setObjectName("quiet"); activityHeader->addWidget(cancelInstall_); activityLayout->addLayout(activityHeader);
    status_ = label(QStringLiteral("Подготовка…"), "muted"); status_->setTextFormat(Qt::PlainText); status_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard); activityLayout->addWidget(status_);
    installProgress_ = new QProgressBar; installProgress_->setRange(0, 100); installProgress_->setValue(0); installProgress_->setTextVisible(false); activityLayout->addWidget(installProgress_);
    layout->addWidget(activity);
    auto *updates = new QHBoxLayout; updateStatus_ = label(QStringLiteral("Лаунчер %1 · автообновление").arg(QStringLiteral(VOXGIE_LAUNCHER_VERSION)), "updateStatus");
    updateStatus_->setTextFormat(Qt::PlainText); updates->addWidget(updateStatus_, 1);
    auto *showNotes = new QPushButton(QStringLiteral("Что нового")); showNotes->setObjectName("showNotes"); updates->addWidget(showNotes);
    connect(showNotes, &QPushButton::clicked, this, [notes, scroll] { notes->show(); scroll->ensureWidgetVisible(notes); });
    checkUpdate_ = new QPushButton(QStringLiteral("Проверить лаунчер")); checkUpdate_->setObjectName("quiet"); updates->addWidget(checkUpdate_); layout->addLayout(updates);
    scroll->setWidget(content); shell->addWidget(scroll, 1); setCentralWidget(central);

    connect(themeChoice, &QComboBox::currentIndexChanged, this, [this, themeChoice, hero, defaultRoot](int index) {
        const auto theme = themeChoice->itemData(index).toString(); QString error;
        if (!config_.saveTheme(defaultRoot, theme, &error)) {
            const QSignalBlocker block(themeChoice);
            themeChoice->setCurrentIndex(themeChoice->findData(hero->theme()));
            QMessageBox::warning(this, QStringLiteral("Оформление"), QStringLiteral("Не удалось сохранить тему: ") + error);
            return;
        }
        hero->setTheme(theme); setStyleSheet(launcherTheme(theme));
    });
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
    launcherClient_.setRepository(QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY));
    launcherClient_.setLatestOnly(true);
    checkUpdate_->setEnabled(!QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY).isEmpty());
    connect(checkUpdate_, &QPushButton::clicked, this, [this] {
        checkUpdate_->setEnabled(false); updateStatus_->setText(QStringLiteral("Проверяем последнюю стабильную версию лаунчера…")); launcherClient_.refresh();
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
        Asset asset;
        if (!selectLauncherAsset(available, QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY), &asset, &error) ||
            !SelfUpdate::initialize(launcherDir_, &error)) {
            checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Обновление не начато: ") + error); return;
        }
        launcherUpdate_ = available;
        if (!launcherDownloader_.startLauncher(available, QStringLiteral(VOXGIE_LAUNCHER_REPOSITORY), SelfUpdate::temporaryDirectory(launcherDir_), &error)) {
            checkUpdate_->setEnabled(true); updateStatus_->setText(QStringLiteral("Ошибка загрузки обновления: ") + error); return;
        }
        updateStatus_->setText(QStringLiteral("Загружаем обновление лаунчера %1…").arg(available.tag)); updateInstallControls();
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
        refresh_->setEnabled(true); cancel_->setEnabled(false); releases_ = std::move(releases); populate();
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
    if (fetchOnStartup) { refresh_->click(); if (checkUpdate_->isEnabled()) checkUpdate_->click(); }
}
void Window::populate() {
    QString previous;
    if (auto *item = table_->item(table_->currentRow(), 1)) previous = item->text();
    QSignalBlocker block(table_); table_->setRowCount(0);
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
        if ((filter_->currentIndex() == 1 && r.prerelease) || (filter_->currentIndex() == 2 && !r.prerelease)) continue;
        if (!search_->text().trimmed().isEmpty() && !r.tag.contains(search_->text().trimmed(), Qt::CaseInsensitive) &&
            !r.name.contains(search_->text().trimmed(), Qt::CaseInsensitive)) continue;
        const QFileInfo newPath(portable.versionPath(r.tag)), oldPath(legacy.versionPath(r.tag));
        const bool current = newPath.exists() || newPath.isSymLink();
        const bool old = oldPath.exists() || oldPath.isSymLink();
        if (filter_->currentIndex() == 3 && !current && !old) continue;
        const int row = table_->rowCount(); table_->insertRow(row);
        const QString installed = current ? QStringLiteral("Установлена") : old ? QStringLiteral("Старая папка") : QStringLiteral("Не установлена");
        const QStringList values{r.name, r.tag, r.published.toString("yyyy-MM-dd"), r.prerelease ? QStringLiteral("Предрелиз") : QStringLiteral("Стабильная"), installed};
        for (int i = 0; i < values.size(); ++i) {
            auto *item = new QTableWidgetItem(values[i]); item->setToolTip(values[i]); table_->setItem(row, i, item);
        }
        if (r.tag == previous) selectedRow = row;
    }
    if (selectedRow < 0 && table_->rowCount()) selectedRow = 0;
    if (selectedRow >= 0) table_->selectRow(selectedRow);
    listCount_->setText(table_->rowCount() ? QStringLiteral("Версий в списке: %1").arg(table_->rowCount()) : QStringLiteral("Ничего не найдено · измените поиск или фильтр"));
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
    selectedStatus_->setText(tag.isEmpty() ? QStringLiteral("Выберите версию в списке") :
        !supported ? (installed ? QStringLiteral("Установлена · совместимость не проверена") : QStringLiteral("Не установлена · совместимость не проверена")) :
        legacy ? QStringLiteral("Старая папка · доступна для запуска. Новая установка будет рядом с лаунчером.") :
        installed ? QStringLiteral("Установлена · файлы проверяются перед запуском") : QStringLiteral("Ещё не установлена · выберите «Установить», чтобы начать"));
    install_->setText(installed ? QStringLiteral("Переустановить в versions") : QStringLiteral("Установить версию"));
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
    if (QMessageBox::question(this, QStringLiteral("Установка версии"),
        QStringLiteral("Установить %1 рядом с лаунчером?\n\n%2\n\n%3\n\nКаталог должен быть доступен для записи. Миры и старые установки не перемещаются.")
            .arg(installing_.tag, QDir::toNativeSeparators(destination), note)) != QMessageBox::Yes) return;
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
    const auto world = QDir(dataRoot_).absoluteFilePath("worlds/" + id + "/default");
    const auto settings = QDir(dataRoot_).absoluteFilePath("profiles/" + id + "/settings.cfg");
    // Game code consumes narrow argv paths; Unicode interpretation on Windows
    // has not been validated. Fail closed rather than risk a different world.
    for (const auto &path : {world, settings}) for (const auto c : path) if (c.unicode() > 127) {
        QMessageBox::warning(this, QStringLiteral("Путь мира"), QStringLiteral("Эта сборка игры не проверена с Unicode-путями в Windows. Запуск отменён, чтобы не открыть другой мир. Выберите каталог данных с ASCII-путём.")); return;
    }
    const bool checked = isSupportedGameTag(tag);
    const QString warning = checked
        ? QStringLiteral("Лаунчер передаст отдельный путь мира для версии %1:\n%2\n\nСовместимость миров между версиями не гарантируется. Делайте резервную копию при закрытой игре. Продолжить?").arg(tag, world)
        : QStringLiteral("Версия %1 ещё не проверена. Лаунчер передаст отдельный путь мира:\n%2\n\nИгра может не поддерживать этот путь и использовать другие данные. Изоляция и совместимость не гарантированы! Создайте резервные копии важных миров и проверьте версию самостоятельно. Запустить на свой риск?").arg(tag, world);
    if (QMessageBox::warning(this, QStringLiteral("Мир и резервная копия"), warning,
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    verifying_ = true; installProgress_->setRange(0, 0); status_->setText(QStringLiteral("Проверка всех файлов версии…")); updateInstallControls();
    using Result = QPair<std::shared_ptr<VerifiedInstall>, QString>;
    auto *watcher = new QFutureWatcher<Result>(this); const auto store = InstallStore::forExisting(launcherDir_, dataRoot_, tag);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, world, settings] {
        auto result = watcher->result(); watcher->deleteLater(); verifying_ = false; installProgress_->setRange(0, 100); installProgress_->setValue(0);
        if (!result.first) { status_->setText(QStringLiteral("Запуск отменён: ") + result.second); updateInstallControls(); return; }
        QString error; if (!game_.start(result.first, world, settings, &error)) status_->setText(QStringLiteral("Запуск отменён: ") + error);
        else status_->setText(QStringLiteral("Запуск игры…"));
        updateInstallControls();
    });
    watcher->setFuture(QtConcurrent::run([store, tag] { QString error; auto lease = store.acquireVerified(tag, &error); return qMakePair(lease, error); }));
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
    const auto store = InstallStore::forExisting(launcherDir_, dataRoot_, tag);
    if (QMessageBox::warning(this, QStringLiteral("Удалить версию"),
        QStringLiteral("Удалить игровые файлы версии %1?\n%2\n\nМиры, настройки и другие установки останутся без изменений.").arg(tag, QDir::toNativeSeparators(store.versionPath(tag))), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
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

void Window::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    if (sidebar_) sidebar_->setVisible(event->size().width() >= 920);
    if (cards_) cards_->setDirection(event->size().width() < 1030 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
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
