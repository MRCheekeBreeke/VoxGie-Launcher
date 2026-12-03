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
class QBoxLayout;
class Window : public QMainWindow {
    Q_OBJECT
public:
    explicit Window(QWidget *parent = nullptr, bool fetchOnStartup = true, const QString &launcherDir = {});
protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
private:
    void populate();
    void updateInstallControls();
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
    QLineEdit *search_;
    QTableWidget *table_;
    QLabel *status_;
    QLabel *selectedVersion_;
    QLabel *selectedStatus_;
    QLabel *networkBadge_;
    QLabel *listCount_;
    QWidget *sidebar_ = nullptr;
    QBoxLayout *cards_ = nullptr;
    QLabel *updateStatus_;
    QPushButton *checkUpdate_;
    QPushButton *refresh_;
    QPushButton *cancel_;
    QPushButton *install_;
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
