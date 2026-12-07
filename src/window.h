#pragma once
#include "githubclient.h"
#include "cache.h"
#include "downloader.h"
#include "gameprocess.h"
#include "dataconfig.h"
#include <memory>
#include <atomic>
#include <QMainWindow>
class QComboBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QTableWidget;
class QProgressBar;
class QCloseEvent;
class QResizeEvent;
class QTextBrowser;
class Window : public QMainWindow {
    Q_OBJECT
public:
    explicit Window(QWidget *parent = nullptr, bool fetchOnStartup = true, const QString &launcherDir = {});
protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
private:
    friend class WindowTests;
    void populate();
    void updateInstallControls();
    void updateChangelog(const QString &tag);
    void updateChangelogVisibility();
    bool confirmOptional(const QString &key, const QString &title, const QString &message);
    void offerLauncherUpdate(const Release &release);
    void installSelected();
    void playSelected();
    void chooseDataRoot();
    void removeSelected();
    void backupSelected();
    void useCache(const QString &reason);
    void tryApplyLauncherUpdate();
    GithubClient client_;
    GithubClient launcherClient_;
    Downloader downloader_;
    Downloader launcherDownloader_;
    GameProcess game_;
    ReleaseCache cache_;
    DataConfig config_;
    QVector<Release> releases_;
    QComboBox *filter_;
    QComboBox *versionChoice_;
    QLineEdit *search_;
    QTableWidget *table_;
    QLabel *status_;
    QLabel *selectedVersion_;
    QLabel *selectedStatus_;
    QLabel *networkBadge_;
    QLabel *listCount_;
    QLabel *updateStatus_;
    QLabel *changelogTitle_;
    QLabel *changelogSource_;
    QTextBrowser *changelog_;
    QTextBrowser *compactChangelog_;
    QWidget *changelogPanel_ = nullptr;
    QPushButton *changelogButton_ = nullptr;
    bool catalogFromCache_ = true;
    bool darkTheme_ = true;
    bool showChangelog_ = true;
    QStringList hiddenPrompts_;
    bool manualUpdateCheck_ = false;
    QPushButton *checkUpdate_;
    QPushButton *refresh_;
    QPushButton *cancel_;
    QPushButton *install_;
    QPushButton *reinstall_;
    QPushButton *play_;
    QPushButton *chooseData_;
    QPushButton *remove_;
    QPushButton *backup_;
    QPushButton *openData_;
    QPushButton *cancelInstall_;
    QProgressBar *installProgress_;
    QString dataRoot_;
    QString launcherDir_;
    bool configOk_ = true;
    Release installing_;
    Release launcherUpdate_;
    bool launcherUpdateInstalling_ = false;
    bool launcherUpdatePending_ = false;
    bool launcherApplyQueued_ = false;
    std::shared_ptr<std::atomic_bool> installCancel_;
    bool extracting_ = false;
    bool verifying_ = false;
    bool backing_ = false;
};
