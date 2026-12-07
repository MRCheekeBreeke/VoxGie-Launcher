#pragma once
#include <QString>
#include <QPair>
#include <QColor>
inline QString launcherTheme(const QString &theme = QStringLiteral("meadow"), bool dark = true) {
    QString style = QString::fromUtf8(R"QSS(
        QMainWindow, QWidget#central, QScrollArea, QWidget#mainContent { background: #091619; color: #edf6f3; }
        QWidget { font-family: 'Segoe UI'; font-size: 10pt; color: #e2eeeb; }
        QScrollArea { border: none; }
        QDialog#settingsDialog, QDialog#changelogDialog { background: #101e23; }
        QFrame#changelogPanel { background: rgba(11, 29, 31, 225); border: 1px solid rgba(200, 240, 226, 90); border-radius: 15px; }
        QTextBrowser { background: transparent; color: #e2eeeb; border: none; selection-background-color: #3d6c5c; }
        QFrame#launchCard { background: rgba(11, 29, 31, 225); border: 1px solid rgba(200, 240, 226, 90); border-radius: 15px; }
        QLabel#fieldLabel { color: #bfd5cd; font-size: 8pt; font-weight: 700; letter-spacing: 1px; }
        QLabel#statusText { color: #c5d8d1; font-size: 9pt; }
        QTabWidget::pane { border: 1px solid #304744; border-radius: 8px; background: #122428; }
        QTabBar::tab { background: #1a3031; color: #c1d8cf; padding: 9px 15px; border: 1px solid #304744; }
        QTabBar::tab:selected { background: #305448; color: #ffffff; }

        QWidget#sidebar { background: #0b1b1c; border-right: 1px solid #263b3e; }
        QWidget#playCard { background: #122a2b; border: 1px solid #34554b; border-radius: 18px; }
        QPushButton#navGame, QPushButton#navVersions, QPushButton#navManage { text-align: left; background: transparent; border: 1px solid transparent; padding: 11px; color: #c6dbd2; }
        QPushButton#navGame { background: #1b3834; border: 1px solid #365a4c; color: #9df0cc; }
        QPushButton#navGame:hover, QPushButton#navVersions:hover, QPushButton#navManage:hover { background: #203c38; }
        QWidget#card { background: #102322; border: 1px solid #294047; border-radius: 18px; }
        QWidget#whatsNewCard { background: #102322; border: 1px solid #4c7770; border-radius: 12px; }
        QWidget#statusCard { background: #102220; border: 1px solid #294047; border-radius: 14px; }
        QWidget#navActive { background: #192f30; border: 1px solid #294940; border-radius: 10px; }
        QLabel { background: transparent; border: 0; }
        QLabel#brand { color: #f0faf6; font-size: 18pt; font-weight: 800; }
        QLabel#brandSub { color: #6f8c88; font-size: 8pt; font-weight: 700; letter-spacing: 2px; }
        QLabel#navText { color: #91e9c7; font-weight: 700; font-size: 10pt; }
        QLabel#eyebrow { color: #73dcb7; font-size: 8pt; font-weight: 700; letter-spacing: 2px; }
        QLabel#muted { color: #a4bdb5; font-size: 9pt; }
        QLabel#selectedStatus { color: #a4bdb5; font-size: 9pt; }
        QLabel#updateStatus { color: #9ebbb2; font-size: 9pt; }
        QLabel#dim { color: #8ba69f; font-size: 8pt; }
        QLabel#title { color: #f0faf6; font-size: 21pt; font-weight: 750; }
        QLabel#sectionTitle { color: #eef8f4; font-size: 15pt; font-weight: 700; }
        QLabel#cardTitle { color: #edf8f3; font-size: 12pt; font-weight: 700; }
        QLabel#selectedVersion { color: #f2fbf7; font-size: 21pt; font-weight: 750; }
        QLabel#heroEyebrow { color: #94f2cd; font-size: 8pt; font-weight: 700; letter-spacing: 2px; }
        QLabel#heroTitle { color: #f5fffa; font-size: 29pt; font-weight: 800; }
        QLabel#heroDescription { color: #c4dfd4; font-size: 10pt; }
        QLabel#heroChip { color: #b9f5db; background: rgba(18, 43, 39, 195); border: 1px solid rgba(154, 235, 202, 75); border-radius: 10px; padding: 5px 10px; font-size: 8pt; font-weight: 700; }
        QLabel#badge { color: #9ce5c9; background: #172e2b; border: 1px solid #29483e; border-radius: 12px; padding: 7px 12px; font-size: 8pt; font-weight: 700; }
        QPushButton { background: #203238; color: #d7eae4; border: 1px solid #304a49; border-radius: 9px; padding: 9px 14px; font-weight: 650; }
        QPushButton:hover { background: #2a4447; border-color: #4c7770; }
        QPushButton:pressed { background: #172d2e; }
        QPushButton:focus { border: 2px solid #8cf0ca; }
        QPushButton:disabled { color: #627a78; background: #172328; border-color: #253337; }
        QPushButton#primary { background: #81eac0; color: #0a2821; border: 1px solid #93f3cd; padding: 12px 18px; font-size: 11pt; font-weight: 800; }
        QPushButton#primary:hover { background: #a4f6d3; }
        QPushButton#primary:disabled { background: #29443a; color: #779b8c; border-color: #29443a; }
        QPushButton#quiet { background: #142329; border: 1px solid #2a3c3d; color: #bed5cc; }
        QPushButton#quiet:hover { background: #20373a; }
        QLineEdit { background: #0c191e; color: #edf6f3; border: 1px solid #304744; border-radius: 9px; padding: 9px 12px; selection-background-color: #3d6c5c; }
        QLineEdit:focus { border: 2px solid #8cf0ca; }
        QToolButton#manageToggle { background: #142329; border: 1px solid #2a3c3d; border-radius: 9px; padding: 10px 12px; color: #d7eae4; text-align: left; font-weight: 650; }
        QToolButton#manageToggle:hover { background: #20373a; border-color: #4c7770; }
        QToolButton#manageToggle:focus { border: 2px solid #8cf0ca; }
        QComboBox { background: #17272c; color: #dcece6; border: 1px solid #304744; border-radius: 9px; padding: 8px 30px 8px 12px; min-width: 125px; }
        QComboBox:hover { border-color: #75d2ad; }
        QComboBox::drop-down { border: 0; width: 22px; }
        QComboBox QAbstractItemView { background: #152529; color: #e7f6ef; selection-background-color: #2c554a; border: 1px solid #3a5b52; }
        QTableWidget { background: transparent; alternate-background-color: #15262b; border: 0; gridline-color: transparent; color: #e1efe9; outline: 0; selection-background-color: #284b42; selection-color: #f6fff9; }
        QTableWidget::item { padding: 8px 10px; border: 0; }
        QTableWidget::item:selected { background: #284b42; }
        QHeaderView::section { background: #132329; color: #78968c; padding: 10px; border: 0; border-bottom: 1px solid #263d3a; font-size: 8pt; font-weight: 700; }
        QScrollBar:vertical { background: #0e1b20; width: 9px; margin: 0; }
        QScrollBar::handle:vertical { background: #395651; min-height: 30px; border-radius: 4px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QProgressBar { color: #afc8bd; background: #1b302d; border: 0; border-radius: 4px; height: 8px; text-align: center; }
        QProgressBar::chunk { background: #7ee8bc; border-radius: 4px; }
        QMessageBox { background: #102322; }
    )QSS");
    // Keep accessible foregrounds while shifting surfaces and accents to match each scene.
    if (theme == QStringLiteral("dusk")) {
        const QPair<const char *, const char *> colors[] = {
            {"#091619", "#1c161c"}, {"#0b1b1c", "#21191e"}, {"#102322", "#2c2024"},
            {"#102220", "#2a1f23"}, {"#73dcb7", "#edb182"}, {"#81eac0", "#e7b082"},
            {"#93f3cd", "#f1c39d"}, {"#a4f6d3", "#f5cda9"}, {"#7ee8bc", "#e7ad7e"},
            {"#94f2cd", "#ffd0a4"}, {"#91e9c7", "#f0bd94"}, {"#9ce5c9", "#f0bd94"}
        };
        for (const auto &c : colors) style.replace(QLatin1String(c.first), QLatin1String(c.second));
    } else if (theme == QStringLiteral("night") || theme == QStringLiteral("winter") || theme == QStringLiteral("cave")) {
        const QPair<const char *, const char *> colors[] = {
            {"#091619", "#0b1222"}, {"#0b1b1c", "#10192b"}, {"#102322", "#15223a"},
            {"#102220", "#142039"}, {"#73dcb7", "#91baf2"}, {"#81eac0", "#a2c6f7"},
            {"#93f3cd", "#bdd7ff"}, {"#a4f6d3", "#cbe1ff"}, {"#7ee8bc", "#9ec2f2"},
            {"#94f2cd", "#c5ddff"}, {"#91e9c7", "#bdd8ff"}, {"#9ce5c9", "#c4dcff"}
        };
        for (const auto &c : colors) style.replace(QLatin1String(c.first), QLatin1String(c.second));
    }

    // Each landscape has its own palette, in both dark and light variants.
    struct Palette { const char *id, *darkPanel, *lightPanel, *darkAccent, *lightAccent; };
    static const Palette palettes[] = {
        {"meadow", "#112d28", "#edf8ef", "#83e5b9", "#246d4c"},
        {"dusk",   "#342329", "#fff1e8", "#f2ba8f", "#95532e"},
        {"night",  "#192238", "#eef0fc", "#b0c2ff", "#465a9e"},
        {"winter", "#1d303b", "#edf8fc", "#a4d5f0", "#2c6e8e"},
        {"cave",   "#1b3032", "#eaf8f6", "#93dfd1", "#236f67"},
        {"coast",  "#163139", "#e8f8fa", "#87dbea", "#216e80"},
        {"forest", "#20301f", "#f0f8e9", "#a7dd91", "#42702f"},
        {"desert", "#392a21", "#fff4e5", "#efc08a", "#905a29"}
    };
    const Palette *p = &palettes[0];
    for (const auto &candidate : palettes) if (theme == QLatin1String(candidate.id)) { p = &candidate; break; }
    const QColor panel(dark ? p->darkPanel : p->lightPanel);
    const QColor accent(dark ? p->darkAccent : p->lightAccent);
    const auto rgba = QStringLiteral("rgba(%1, %2, %3, 238)").arg(panel.red()).arg(panel.green()).arg(panel.blue());
    const auto dialog = panel.name();
    const auto surface = (dark ? panel.lighter(135) : panel.darker(104)).name();
    const auto hover = (dark ? panel.lighter(165) : panel.darker(110)).name();
    const auto border = (dark ? panel.lighter(210) : panel.darker(135)).name();
    const auto fg = dark ? QStringLiteral("#eef7f3") : QStringLiteral("#172c2b");
    const auto muted = dark ? QStringLiteral("#c2d5ce") : QStringLiteral("#405c56");
    const auto disabled = dark ? QStringLiteral("#8ca49e") : QStringLiteral("#748984");
    QString variant = QString::fromUtf8(R"QSS(
        QDialog#settingsDialog, QDialog#changelogDialog, QMessageBox { background: @dialog@; }
        QFrame#launchCard, QFrame#changelogPanel { background: @panel@; border: 1px solid @border@; }
        QWidget#whatsNewCard { background: @surface@; border: 1px solid @border@; }
        QFrame#launchCard QLabel, QFrame#changelogPanel QLabel, QDialog QLabel, QMessageBox QLabel { color: @fg@; }
        QLabel#cardTitle, QLabel#sectionTitle { color: @fg@; }
        QLabel#selectedStatus, QLabel#statusText, QLabel#fieldLabel, QLabel#muted { color: @muted@; }
        QLabel#eyebrow { color: @accent@; }
        QTextBrowser { color: @fg@; }
        QCheckBox { color: @fg@; spacing: 8px; padding: 4px 0; }
        QCheckBox:disabled { color: @disabled@; }
        QTabWidget::pane { background: @dialog@; border: 1px solid @border@; }
        QTabBar::tab { background: @surface@; color: @fg@; border: 1px solid @border@; }
        QTabBar::tab:selected { background: @hover@; color: @fg@; }
        QPushButton, QPushButton#quiet { background: @surface@; color: @fg@; border: 1px solid @border@; }
        QPushButton:hover, QPushButton#quiet:hover { background: @hover@; }
        QPushButton:disabled { color: @disabled@; background: @surface@; border-color: @border@; }
        QPushButton#primary { background: @accent@; color: @accentText@; border: 1px solid @accent@; }
        QPushButton#primary:hover { background: @accentHover@; }
        QPushButton#primary:disabled { background: @surface@; color: @disabled@; border-color: @border@; }
        QComboBox, QLineEdit { background: @surface@; color: @fg@; border: 1px solid @border@; }
        QComboBox QAbstractItemView { background: @dialog@; color: @fg@; selection-background-color: @hover@; border: 1px solid @border@; }
        QTableWidget { color: @fg@; alternate-background-color: @surface@; selection-background-color: @hover@; selection-color: @fg@; }
        QTableWidget::item:selected { background: @hover@; color: @fg@; }
        QHeaderView::section { background: @surface@; color: @muted@; border-bottom: 1px solid @border@; }
        QScrollBar:vertical { background: @surface@; }
        QScrollBar::handle:vertical { background: @border@; }
        QProgressBar { background: @surface@; color: @fg@; }
        QProgressBar::chunk { background: @accent@; }
    )QSS");
    variant.replace("@dialog@", dialog).replace("@panel@", rgba).replace("@surface@", surface)
        .replace("@hover@", hover).replace("@border@", border).replace("@fg@", fg).replace("@muted@", muted)
        .replace("@disabled@", disabled).replace("@accent@", accent.name())
        .replace("@accentText@", dark ? QStringLiteral("#102820") : QStringLiteral("#ffffff"))
        .replace("@accentHover@", (dark ? accent.lighter(115) : accent.darker(115)).name());
    style += variant;
    return style;
}
