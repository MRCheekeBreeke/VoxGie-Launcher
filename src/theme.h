#pragma once
#include <QString>
inline QString launcherTheme() {
    return QString::fromUtf8(R"QSS(
        QMainWindow, QWidget#central, QScrollArea, QWidget#mainContent { background: #0a1218; color: #edf6f3; }
        QWidget { font-family: 'Segoe UI'; font-size: 10pt; color: #e2eeeb; }
        QScrollArea { border: none; }
        QWidget#sidebar { background: #0d171c; border-right: 1px solid #1c2c30; }
        QWidget#card { background: #101e24; border: 1px solid #203237; border-radius: 16px; }
        QWidget#statusCard { background: #101d22; border: 1px solid #203337; border-radius: 12px; }
        QWidget#navActive { background: #192f30; border: 1px solid #294940; border-radius: 10px; }
        QLabel { background: transparent; border: 0; }
        QLabel#brand { color: #f0faf6; font-size: 18pt; font-weight: 800; }
        QLabel#brandSub { color: #6f8c88; font-size: 8pt; font-weight: 700; letter-spacing: 2px; }
        QLabel#navText { color: #91e9c7; font-weight: 700; font-size: 10pt; }
        QLabel#eyebrow { color: #73dcb7; font-size: 8pt; font-weight: 700; letter-spacing: 2px; }
        QLabel#muted { color: #809994; font-size: 9pt; }
        QLabel#dim { color: #647f7b; font-size: 8pt; }
        QLabel#title { color: #f0faf6; font-size: 22pt; font-weight: 750; }
        QLabel#sectionTitle { color: #eef8f4; font-size: 15pt; font-weight: 700; }
        QLabel#cardTitle { color: #edf8f3; font-size: 12pt; font-weight: 700; }
        QLabel#selectedVersion { color: #f2fbf7; font-size: 21pt; font-weight: 750; }
        QLabel#heroEyebrow { color: #94f2cd; font-size: 8pt; font-weight: 700; letter-spacing: 2px; }
        QLabel#heroTitle { color: #f5fffa; font-size: 30pt; font-weight: 800; }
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
        QMessageBox { background: #101e24; }
    )QSS");
}
