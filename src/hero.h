#pragma once
#include <QWidget>

// Decorative original artwork; all meaningful text remains real Qt widgets.
class HeroBanner : public QWidget {
public:
    explicit HeroBanner(QWidget *parent = nullptr);
    void setTheme(const QString &theme);
    QString theme() const { return theme_; }
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    QString theme_ = QStringLiteral("meadow");
};
class VoxelMark : public QWidget {
public:
    explicit VoxelMark(QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *event) override;
};
