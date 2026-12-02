#include "hero.h"
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

HeroBanner::HeroBanner(QWidget *parent) : QWidget(parent) {
    setObjectName("heroBanner");
    setMinimumHeight(240);
    setAttribute(Qt::WA_OpaquePaintEvent);
}
void HeroBanner::paintEvent(QPaintEvent *) {
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
    QPainterPath clip; clip.addRoundedRect(rect(), 18, 18); p.setClipPath(clip);
    const QPixmap art(":/art/landscape.jpg");
    if (!art.isNull()) {
        const auto scale = qMax(double(width()) / art.width(), double(height()) / art.height());
        const QSizeF drawn(art.width() * scale, art.height() * scale);
        const QRectF target((width() - drawn.width()) / 2, (height() - drawn.height()) / 2, drawn.width(), drawn.height());
        p.drawPixmap(target, art, QRectF(art.rect()));
    } else p.fillRect(rect(), QColor("#122b34"));
    QLinearGradient shade(0, 0, width(), 0);
    shade.setColorAt(0, QColor(5, 15, 20, 240)); shade.setColorAt(.45, QColor(5, 17, 22, 172));
    shade.setColorAt(1, QColor(3, 15, 21, 25)); p.fillRect(rect(), shade);
    QLinearGradient bottom(0, 0, 0, height()); bottom.setColorAt(0, QColor(0, 0, 0, 15)); bottom.setColorAt(1, QColor(3, 14, 20, 155));
    p.fillRect(rect(), bottom);
    p.setClipping(false); p.setPen(QPen(QColor(194, 248, 234, 45), 1)); p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 18, 18);
}
VoxelMark::VoxelMark(QWidget *parent) : QWidget(parent) { setFixedSize(40, 40); }
void VoxelMark::paintEvent(QPaintEvent *) {
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen); p.setBrush(QColor("#7af0c5"));
    p.drawPolygon(QPolygonF{{20, 3}, {35, 11}, {20, 19}, {5, 11}});
    p.setBrush(QColor("#3fcba0")); p.drawPolygon(QPolygonF{{5, 12}, {19, 20}, {19, 36}, {5, 28}});
    p.setBrush(QColor("#219c83")); p.drawPolygon(QPolygonF{{21, 20}, {35, 12}, {35, 28}, {21, 36}});
}
