#include "window.h"
#include "installstore.h"
#include "cache.h"
#include "hero.h"
#include "theme.h"
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QSet>
#include <QDateTime>
#include <QDir>
#include <QDesktopServices>
#include <QPushButton>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QDialog>
#include <QTabWidget>
#include <QTextBrowser>
#include <QMessageBox>
#include <QSysInfo>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

static QJsonObject release(const QString &tag, bool pre) {
    return {{"tag_name", tag}, {"name", tag}, {"prerelease", pre},
            {"published_at", "2024-01-01T00:00:00Z"}, {"assets", QJsonArray{}}};
}
static bool local(const InstallStore &store, const QString &tag, bool pre) {
    const auto dir = store.versionPath(tag);
    if (!QDir().mkpath(dir)) return false;
    QFile f(QDir(dir).filePath(".launcher-manifest.json"));
    if (!f.open(QIODevice::WriteOnly)) return false;
    QJsonObject manifest{{"version", 1}, {"tag", tag}, {"name", tag}, {"prerelease", pre}, {"published_at", "2024-01-01T00:00:00Z"}};
    return f.write(QJsonDocument(manifest).toJson()) > 0;
}
class UrlReceiver : public QObject {
    Q_OBJECT
public:
    QUrl last;
public slots:
    void open(const QUrl &url) { last = url; }
};
class WindowTests : public QObject {
    Q_OBJECT
private slots:
    void optionalPromptPersistence() {
        QTemporaryDir temp; QVERIFY(temp.isValid()); QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("VoxGieWindowTest"); QCoreApplication::setApplicationName(QFileInfo(temp.path()).fileName());
        Window window(nullptr, false, temp.filePath("launcher"));
        auto answer = [](QMessageBox::StandardButton button, bool checked) {
            QTimer::singleShot(0, [=] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!box) return;
                box->checkBox()->setChecked(checked); box->done(button);
            });
        };
        answer(QMessageBox::No, true); QVERIFY(!window.confirmOptional("play-picker", "title", "question")); QVERIFY(window.hiddenPrompts_.isEmpty());
        answer(QMessageBox::Yes, true); QVERIFY(window.confirmOptional("play-picker", "title", "question")); QVERIFY(window.hiddenPrompts_.contains("play-picker"));
        { Window restored(nullptr, false, temp.filePath("launcher")); QVERIFY(restored.hiddenPrompts_.contains("play-picker")); QVERIFY(restored.confirmOptional("play-picker", "title", "question"));
          restored.findChild<QPushButton *>("restorePrompts")->click(); QVERIFY(restored.hiddenPrompts_.isEmpty()); }
        { Window restored(nullptr, false, temp.filePath("launcher")); QVERIFY(restored.hiddenPrompts_.isEmpty()); }
    }
    void listAndResponsiveLayout() {
        QTemporaryDir temp; QVERIFY(temp.isValid());
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("VoxGieWindowTest");
        QCoreApplication::setApplicationName(QFileInfo(temp.path()).fileName());
        const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        QVERIFY(QDir().mkpath(data));
        auto portable = InstallStore::portable(temp.filePath("launcher"));
        InstallStore legacy(QDir(data).filePath("games"));
        QVERIFY(local(portable, "0.0.1", true));
        QVERIFY(local(legacy, "0.0.1", true));
        QVERIFY(local(portable, "0.0.3a", true));
        QVERIFY(local(legacy, "0.0.2", false));
        ReleaseCache cache(QDir(data).filePath("release-cache.json")); QString error;
        auto release3 = release("0.0.3a", true); release3.insert("body", QStringLiteral("## Исправления\n- Первая версия"));
        auto release7 = release("0.0.8", false); release7.insert("body", QStringLiteral("## Новое\n- Второй список"));
        QVERIFY2(cache.save({release("0.0.1", true), release3, release7}, QDateTime::currentDateTimeUtc(), &error), qPrintable(error));
        QVERIFY2(!QImage(":/art/landscape.jpg").isNull(), "Bundled hero image cannot be decoded");
        QVERIFY2(!QImage(":/art/launcher-icon.png").isNull(), "Bundled icon cannot be decoded");
        QVERIFY2(!QImage(":/art/landscape-dusk.jpg").isNull(), "Dusk image cannot be decoded");
        QVERIFY2(!QImage(":/art/landscape-night.jpg").isNull(), "Night image cannot be decoded");
        QVERIFY2(!QImage(":/art/landscape-winter.jpg").isNull(), "Winter image cannot be decoded");
        QVERIFY2(!QImage(":/art/landscape-cave.jpg").isNull(), "Cave image cannot be decoded");
        for (const auto &path : {":/art/landscape-v06-coast.jpg", ":/art/landscape-v06-desert.jpg", ":/art/landscape-v06-forest.jpg"}) QVERIFY2(!QImage(path).isNull(), path);
        Window window(nullptr, false, temp.filePath("launcher"));
        auto *notes = window.findChild<QWidget *>("whatsNewCard"); QVERIFY(notes); QVERIFY(!notes->isHidden());
        auto *dismiss = window.findChild<QPushButton *>("dismissNotes"); QVERIFY(dismiss); dismiss->click(); QVERIFY(notes->isHidden());
        auto *show = window.findChild<QPushButton *>("showNotes"); QVERIFY(show); show->click(); QVERIFY(!notes->isHidden()); dismiss->click();
        { Window restored(nullptr, false, temp.filePath("launcher")); QVERIFY(restored.findChild<QWidget *>("whatsNewCard")->isHidden()); }
        UrlReceiver receiver; QDesktopServices::setUrlHandler("file", &receiver, "open");
        auto *settings = window.findChild<QPushButton *>("settingsButton"); QVERIFY(settings);
        auto *dialog = window.findChild<QDialog *>("settingsDialog"); QVERIFY(dialog); QVERIFY(dialog->isHidden());
        auto *tabs = dialog->findChild<QTabWidget *>("settingsTabs"); QVERIFY(tabs); QCOMPARE(tabs->count(), 3);
        window.show(); settings->click(); QVERIFY(dialog->isVisible());
        auto *openVersions = window.findChild<QPushButton *>("openVersions"); QVERIFY(openVersions); openVersions->click();
        QCOMPARE(QDir::cleanPath(receiver.last.toLocalFile()), QDir::cleanPath(temp.filePath("launcher/versions")));
        receiver.last = QUrl(); auto *openData = window.findChild<QPushButton *>("openData"); QVERIFY(openData); openData->click();
        QCOMPARE(QDir::cleanPath(receiver.last.toLocalFile()), QDir::cleanPath(data));
        QDesktopServices::unsetUrlHandler("file");
        window.findChild<QPushButton *>("closeSettings")->click(); QVERIFY(dialog->isHidden());
        QVERIFY(window.findChild<QLabel *>("updateStatus"));
        auto *table = window.findChild<QTableWidget *>("releaseTable"); QVERIFY(table);
        auto *filter = window.findChild<QComboBox *>("releaseFilter"); QVERIFY(filter);
        auto *selected = window.findChild<QLabel *>("selectedVersion"); QVERIFY(selected);
        auto *themes = window.findChild<QComboBox *>("themeChoice"); QVERIFY(themes);
        auto *hero = static_cast<HeroBanner *>(window.findChild<QWidget *>("heroBanner")); QVERIFY(hero);
        QCOMPARE(themes->count(), 8); QCOMPARE(hero->theme(), QString("meadow"));
        auto *dark = window.findChild<QCheckBox *>("darkThemeChoice"); QVERIFY(dark && dark->isChecked());
        auto *showChanges = window.findChild<QCheckBox *>("showChangelogChoice"); QVERIFY(showChanges && showChanges->isChecked());
        QSet<QString> darkPalettes, lightPalettes;
        for (int i = 0; i < themes->count(); ++i) {
            const auto id = themes->itemData(i).toString();
            darkPalettes.insert(launcherTheme(id, true)); lightPalettes.insert(launcherTheme(id, false));
            QVERIFY(launcherTheme(id, true) != launcherTheme(id, false));
        }
        QCOMPARE(darkPalettes.size(), 8); QCOMPARE(lightPalettes.size(), 8);
        auto initialStyle = window.styleSheet(); themes->setCurrentIndex(1);
        QCOMPARE(hero->theme(), QString("dusk")); QVERIFY(window.styleSheet() != initialStyle);
        themes->setCurrentIndex(2); QCOMPARE(hero->theme(), QString("night"));
        { Window restored(nullptr, false, temp.filePath("launcher"));
          QCOMPARE(restored.findChild<QComboBox *>("themeChoice")->currentData().toString(), QString("night"));
          QCOMPARE(static_cast<HeroBanner *>(restored.findChild<QWidget *>("heroBanner"))->theme(), QString("night")); }
        themes->setCurrentIndex(3); QCOMPARE(hero->theme(), QString("winter"));
        themes->setCurrentIndex(4); QCOMPARE(hero->theme(), QString("cave"));
        { Window restored(nullptr, false, temp.filePath("launcher"));
          QCOMPARE(restored.findChild<QComboBox *>("themeChoice")->currentData().toString(), QString("cave")); }
        themes->setCurrentIndex(5); QCOMPARE(hero->theme(), QString("coast"));
        themes->setCurrentIndex(6); QCOMPARE(hero->theme(), QString("forest"));
        themes->setCurrentIndex(7); QCOMPARE(hero->theme(), QString("desert"));
        { Window restored(nullptr, false, temp.filePath("launcher")); QCOMPARE(restored.findChild<QComboBox *>("themeChoice")->currentData().toString(), QString("desert")); }
        auto *choice = window.findChild<QComboBox *>("versionChoice"); QVERIFY(choice);
        QCOMPARE(choice->count(), 3); QVERIFY(window.findChild<QWidget *>("launchCard"));
        auto *changes = window.findChild<QTextBrowser *>("changelogText"); QVERIFY(changes); QVERIFY(!changes->openLinks()); QVERIFY(!changes->openExternalLinks());
        auto *compactChanges = window.findChild<QTextBrowser *>("compactChangelogText"); QVERIFY(compactChanges);
        choice->setCurrentIndex(choice->findData("0.0.3a")); QVERIFY(changes->toPlainText().contains(QStringLiteral("Первая версия")));
        QCOMPARE(changes->toPlainText(), compactChanges->toPlainText());
        choice->setCurrentIndex(choice->findData("0.0.2")); QVERIFY(changes->toPlainText().contains(QStringLiteral("недоступно")));
        choice->setCurrentIndex(choice->findData("0.0.8")); QVERIFY(changes->toPlainText().contains(QStringLiteral("Второй список")));
        QVERIFY(window.findChild<QLabel *>("changelogText") == nullptr);
        for (auto *button : window.findChildren<QPushButton *>("primary")) QVERIFY(button->minimumHeight() >= 58);
        auto tags = [table] { QStringList out; for (int row = 0; row < table->rowCount(); ++row) out << table->item(row, 1)->text(); return out; };
        QCOMPARE(table->rowCount(), 3); QVERIFY(!tags().contains("0.0.1"));
        QVERIFY(tags().contains("0.0.2")); QVERIFY(tags().contains("0.0.3a")); QVERIFY(tags().contains("0.0.8"));
        filter->setCurrentIndex(1); QCOMPARE(table->rowCount(), 2); QVERIFY(!tags().contains("0.0.1"));
        filter->setCurrentIndex(2); QCOMPARE(tags(), QStringList{"0.0.3a"}); QCOMPARE(selected->text(), QString("0.0.3a"));
        filter->setCurrentIndex(3); QCOMPARE(table->rowCount(), 2); QVERIFY(tags().contains("0.0.2")); QVERIFY(tags().contains("0.0.3a"));
        auto *search = window.findChild<QLineEdit *>("releaseSearch"); QVERIFY(search);
        search->setText("0.0.3A"); QCOMPARE(tags(), QStringList{"0.0.3a"});
        search->setText("does not exist"); QCOMPARE(table->rowCount(), 0); QCOMPARE(selected->text(), QString::fromUtf8("—"));
        // The main picker retains every version even when the catalog is filtered.
        QCOMPARE(choice->count(), 3);
        choice->setCurrentIndex(choice->findData("0.0.8")); QCOMPARE(selected->text(), QString("0.0.8"));
        QCOMPARE(filter->currentIndex(), 0); QVERIFY(search->text().isEmpty());
        filter->setCurrentIndex(3); QCOMPARE(table->rowCount(), 2);
        filter->setCurrentIndex(0); search->setText("0.0.8"); QCOMPARE(tags(), QStringList{"0.0.8"});
        QVERIFY(window.findChild<QLabel *>("selectedStatus")->text().contains(QStringLiteral("не проверена")));
        search->clear(); window.show(); window.resize(700, 650); QCoreApplication::processEvents();
        QVERIFY(choice->isVisible()); QVERIFY(window.findChild<QPushButton *>("primary") && (window.findChildren<QPushButton *>("primary").at(0)->isVisible() || window.findChildren<QPushButton *>("primary").at(1)->isVisible()));
        QVERIFY(window.findChild<QWidget *>("changelogPanel")->isHidden());
        auto *openChanges = window.findChild<QPushButton *>("changelogButton"); QVERIFY(openChanges && openChanges->isVisible()); openChanges->click();
        auto *changesDialog = window.findChild<QDialog *>("changelogDialog"); QVERIFY(changesDialog && changesDialog->isVisible()); changesDialog->hide();
        const auto *card = window.findChild<QWidget *>("launchCard");
        QVERIFY(card->geometry().bottom() <= window.centralWidget()->height());
        window.resize(1280, 850); QCoreApplication::processEvents(); QVERIFY(choice->isVisible()); QVERIFY(window.findChild<QWidget *>("changelogPanel")->isVisible()); QVERIFY(openChanges->isHidden());
        const auto darkStyle = window.styleSheet(); dark->setChecked(false); QVERIFY(window.styleSheet() != darkStyle);
        QCoreApplication::processEvents();
        showChanges->setChecked(false); QVERIFY(window.findChild<QWidget *>("changelogPanel")->isHidden()); QVERIFY(openChanges->isHidden());
        window.resize(700, 650); QCoreApplication::processEvents(); QVERIFY(openChanges->isHidden());
        { Window restored(nullptr, false, temp.filePath("launcher"));
          QVERIFY(!restored.findChild<QCheckBox *>("darkThemeChoice")->isChecked());
          QVERIFY(!restored.findChild<QCheckBox *>("showChangelogChoice")->isChecked());
          QCOMPARE(restored.findChild<QComboBox *>("themeChoice")->currentData().toString(), QString("desert"));
          restored.show(); restored.resize(1280, 850); QCoreApplication::processEvents(); QVERIFY(restored.findChild<QWidget *>("changelogPanel")->isHidden()); }
        showChanges->setChecked(true); QVERIFY(openChanges->isVisible());
        window.resize(1280, 850); QCoreApplication::processEvents(); QVERIFY(window.findChild<QWidget *>("changelogPanel")->isVisible());
        dark->setChecked(true); QCOMPARE(window.styleSheet(), darkStyle);
        window.close();
        QVERIFY(QFileInfo::exists(portable.versionPath("0.0.1"))); QVERIFY(QFileInfo::exists(legacy.versionPath("0.0.1")));
        QDir(data).removeRecursively();
    }
    void updatePromptCanBeDeferred() {
        QTemporaryDir temp; QVERIFY(temp.isValid()); QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("VoxGieWindowTest"); QCoreApplication::setApplicationName(QFileInfo(temp.path()).fileName());
        Release release; release.tag = "99.0.0";
        { Window window(nullptr, false, temp.filePath("launcher"));
          window.offerLauncherUpdate(release); auto *box = window.findChild<QMessageBox *>("launcherUpdatePrompt"); QVERIFY(box);
          box->checkBox()->setChecked(true); box->button(QMessageBox::No)->click(); QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
          QVERIFY(!window.hiddenPrompts_.isEmpty()); window.offerLauncherUpdate(release); QVERIFY(!window.findChild<QMessageBox *>("launcherUpdatePrompt")); }
        { Window restored(nullptr, false, temp.filePath("launcher")); restored.offerLauncherUpdate(release); QVERIFY(!restored.findChild<QMessageBox *>("launcherUpdatePrompt"));
          restored.manualUpdateCheck_ = true; restored.offerLauncherUpdate(release); auto *box = restored.findChild<QMessageBox *>("launcherUpdatePrompt"); QVERIFY(box);
          box->button(QMessageBox::No)->click(); QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }
    }
    void updateConfirmation() {
#ifdef Q_OS_WIN
        if (QSysInfo::currentCpuArchitecture() != QStringLiteral("x86_64") || sizeof(void*) != 8) QSKIP("Windows x64 only");
        QTemporaryDir temp; QVERIFY(temp.isValid());
        QCoreApplication::setOrganizationName("VoxGieWindowTest"); QCoreApplication::setApplicationName(QFileInfo(temp.path()).fileName());
        Window window(nullptr, false, temp.filePath("launcher")); window.show();
        auto *client = window.findChild<GithubClient *>("launcherUpdateClient"); QVERIFY(client);
        Release release; release.tag = "99.0.0";
        emit client->completed({}, {release});
        auto *prompt = window.findChild<QMessageBox *>("launcherUpdatePrompt"); QVERIFY(prompt); QVERIFY(prompt->isVisible());
        prompt->button(QMessageBox::No)->click(); QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(window.findChild<QLabel *>("updateStatus")->text().contains(QStringLiteral("отложено")));
        QVERIFY(!QFileInfo::exists(temp.filePath("launcher/.launcher-updates")));
        QVERIFY(window.findChild<QPushButton *>("checkUpdate")->isEnabled());
        emit client->completed({}, {release}); prompt = window.findChild<QMessageBox *>("launcherUpdatePrompt"); QVERIFY(prompt);
        prompt->button(QMessageBox::Yes)->click();
        QVERIFY(window.findChild<QLabel *>("updateStatus")->text().contains(QStringLiteral("не начато")));
        QVERIFY(!QFileInfo::exists(temp.filePath("launcher/.launcher-updates")));
        window.close();
#endif
    }

};
QTEST_MAIN(WindowTests)
#include "test_window.moc"
