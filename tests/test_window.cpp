#include "window.h"
#include "installstore.h"
#include "cache.h"
#include "hero.h"
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDesktopServices>
#include <QPushButton>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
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
        QVERIFY2(cache.save({release("0.0.1", true), release("0.0.3a", true), release("0.0.7", false)}, QDateTime::currentDateTimeUtc(), &error), qPrintable(error));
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
        auto *manage = window.findChild<QToolButton *>("manageToggle"); QVERIFY(manage);
        auto *panel = window.findChild<QWidget *>("managePanel"); QVERIFY(panel); QVERIFY(panel->isHidden());
        manage->click(); QVERIFY(!panel->isHidden());
        auto *openVersions = window.findChild<QPushButton *>("openVersions"); QVERIFY(openVersions); openVersions->click();
        QCOMPARE(QDir::cleanPath(receiver.last.toLocalFile()), QDir::cleanPath(temp.filePath("launcher/versions")));
        receiver.last = QUrl(); auto *openData = window.findChild<QPushButton *>("openData"); QVERIFY(openData); openData->click();
        QCOMPARE(QDir::cleanPath(receiver.last.toLocalFile()), QDir::cleanPath(data));
        QDesktopServices::unsetUrlHandler("file");
        manage->click(); QVERIFY(panel->isHidden());
        QVERIFY(window.findChild<QLabel *>("updateStatus"));
        auto *table = window.findChild<QTableWidget *>("releaseTable"); QVERIFY(table);
        auto *filter = window.findChild<QComboBox *>("releaseFilter"); QVERIFY(filter);
        auto *selected = window.findChild<QLabel *>("selectedVersion"); QVERIFY(selected);
        auto *themes = window.findChild<QComboBox *>("themeChoice"); QVERIFY(themes);
        auto *hero = static_cast<HeroBanner *>(window.findChild<QWidget *>("heroBanner")); QVERIFY(hero);
        QCOMPARE(themes->count(), 8); QCOMPARE(hero->theme(), QString("meadow"));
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
        QVERIFY(window.findChild<QPushButton *>("navVersions"));
        auto tags = [table] { QStringList out; for (int row = 0; row < table->rowCount(); ++row) out << table->item(row, 1)->text(); return out; };
        QCOMPARE(table->rowCount(), 3); QVERIFY(!tags().contains("0.0.1"));
        QVERIFY(tags().contains("0.0.2")); QVERIFY(tags().contains("0.0.3a")); QVERIFY(tags().contains("0.0.7"));
        filter->setCurrentIndex(1); QCOMPARE(table->rowCount(), 2); QVERIFY(!tags().contains("0.0.1"));
        filter->setCurrentIndex(2); QCOMPARE(tags(), QStringList{"0.0.3a"}); QCOMPARE(selected->text(), QString("0.0.3a"));
        filter->setCurrentIndex(3); QCOMPARE(table->rowCount(), 2); QVERIFY(tags().contains("0.0.2")); QVERIFY(tags().contains("0.0.3a"));
        auto *search = window.findChild<QLineEdit *>("releaseSearch"); QVERIFY(search);
        search->setText("0.0.3A"); QCOMPARE(tags(), QStringList{"0.0.3a"});
        search->setText("does not exist"); QCOMPARE(table->rowCount(), 0); QCOMPARE(selected->text(), QString::fromUtf8("—"));
        search->clear(); QCOMPARE(table->rowCount(), 2);
        filter->setCurrentIndex(0); search->setText("0.0.7"); QCOMPARE(tags(), QStringList{"0.0.7"});
        QVERIFY(window.findChild<QLabel *>("selectedStatus")->text().contains(QStringLiteral("не проверена")));
        search->clear(); window.show(); window.resize(700, 650); QCoreApplication::processEvents();
        QVERIFY(window.findChild<QWidget *>("sidebar")->isHidden());
        window.resize(1280, 850); QCoreApplication::processEvents(); QVERIFY(!window.findChild<QWidget *>("sidebar")->isHidden());
        window.close();
        QVERIFY(QFileInfo::exists(portable.versionPath("0.0.1"))); QVERIFY(QFileInfo::exists(legacy.versionPath("0.0.1")));
        QDir(data).removeRecursively();
    }
};
QTEST_MAIN(WindowTests)
#include "test_window.moc"
