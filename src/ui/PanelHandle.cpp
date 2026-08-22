#include "PanelHandle.h"

#include <QPainter>
#include <QMouseEvent>
#include <QEnterEvent>

PanelHandle::PanelHandle(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(14);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setCursor(Qt::PointingHandCursor);
    setToolTip(QStringLiteral("折叠/展开右侧面板"));
}

void PanelHandle::setExpanded(bool expanded)
{
    if (m_expanded == expanded)
        return;
    m_expanded = expanded;
    update();
}

void PanelHandle::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // 背景：常态深灰，hover 亮一点
    const QColor bg = m_hovered ? QColor(66, 66, 66) : QColor(46, 46, 46);
    p.fillRect(rect(), bg);

    // 中间三角形：尖尖指向点击后面板移动的方向
    const int cy = height() / 2;
    const int r = 4;  // 三角形半高
    QPolygon tri;
    if (m_expanded) {
        // ▶ 尖朝右：点击后收起
        tri << QPoint(4, cy - r) << QPoint(4, cy + r) << QPoint(10, cy);
    } else {
        // ◀ 尖朝左：点击后展开
        tri << QPoint(10, cy - r) << QPoint(10, cy + r) << QPoint(4, cy);
    }

    p.setPen(Qt::NoPen);
    p.setBrush(m_hovered ? QColor(230, 230, 230) : QColor(180, 180, 180));
    p.drawPolygon(tri);
}

void PanelHandle::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressed = true;
        m_pressPos = event->pos();
    }
}

void PanelHandle::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_pressed) {
        m_pressed = false;
        // 位移很小视为单击
        if ((event->pos() - m_pressPos).manhattanLength() < 6)
            emit clicked();
    }
}

void PanelHandle::enterEvent(QEnterEvent *event)
{
    QWidget::enterEvent(event);
    m_hovered = true;
    update();
}

void PanelHandle::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    m_hovered = false;
    update();
}
