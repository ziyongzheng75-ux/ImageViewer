#include "MetadataOverlay.h"

#include <QPainter>
#include <QPainterPath>
#include <QFontMetrics>
#include <QStringList>
#include <QResizeEvent>

// ═══════════════════════════════════════════════════════════
// 构造
// ═══════════════════════════════════════════════════════════

MetadataOverlay::MetadataOverlay(QWidget *parent)
    : QWidget(parent)
{
    // 点击穿透 —— 鼠标事件直接传递给父控件
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    // 默认隐藏
    setVisible(false);

    if (parent)
        parent->installEventFilter(this);
}

// ═══════════════════════════════════════════════════════════
// 公共接口
// ═══════════════════════════════════════════════════════════

void MetadataOverlay::setMetadata(const PhotoMetadata &metadata)
{
    m_metadata = metadata;
    reposition();
}

void MetadataOverlay::setMode(Mode mode)
{
    if (m_mode == mode)
        return;
    m_mode = mode;
    reposition();
}

void MetadataOverlay::cycleMode()
{
    setMode(m_mode == Off ? Brief : Off);
}

// ═══════════════════════════════════════════════════════════
// 事件处理
// ═══════════════════════════════════════════════════════════

void MetadataOverlay::paintEvent(QPaintEvent * /*event*/)
{
    if (m_mode == Off || m_metadata.isEmpty())
        return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // ── 半透明深色背景 ──────────────────────────────────
    // #CC 黑色 = rgba(0, 0, 0, 204)，圆角 6px
    {
        QPainterPath path;
        path.addRoundedRect(rect(), 6, 6);
        painter.fillPath(path, QColor(0, 0, 0, 204));
    }

    // ── 白色文字 ────────────────────────────────────────
    QFont font;
    font.setPixelSize(13);
    painter.setFont(font);
    painter.setPen(Qt::white);

    constexpr int kPadding = 8;
    QFontMetrics fm(font);

    // 一行：垂直居中
    const QString text = buildBriefText();
    const QRect textRect(kPadding, kPadding,
                         width()  - kPadding * 2,
                         height() - kPadding * 2);
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text);
}

bool MetadataOverlay::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == parent() && event->type() == QEvent::Resize)
        reposition();

    return QWidget::eventFilter(obj, event);
}

// ═══════════════════════════════════════════════════════════
// 私有辅助
// ═══════════════════════════════════════════════════════════

void MetadataOverlay::reposition()
{
    if (m_mode == Off || m_metadata.isEmpty()) {
        hide();
        return;
    }

    constexpr int kPadding    = 8;
    constexpr int kEdgeOffset = 12;

    QFont font;
    font.setPixelSize(13);
    QFontMetrics fm(font);

    // 计算文本宽度和高度
    const QString text = buildBriefText();
    const int maxWidth    = fm.horizontalAdvance(text);
    const int totalHeight = fm.height();

    const int w = maxWidth + kPadding * 2;
    const int h = totalHeight + kPadding * 2;

    QWidget *p = parentWidget();
    if (!p)
        return;

    // 左下角定位，距边缘 kEdgeOffset px
    setGeometry(kEdgeOffset, p->height() - h - kEdgeOffset, w, h);
    show();
}

QString MetadataOverlay::buildBriefText() const
{
    QStringList parts;

    if (!m_metadata.cameraModel.isEmpty())
        parts << m_metadata.cameraModel;
    if (!m_metadata.aperture.isEmpty())
        parts << m_metadata.aperture;
    if (!m_metadata.shutterSpeed.isEmpty())
        parts << m_metadata.shutterSpeed;
    if (!m_metadata.iso.isEmpty())
        parts << QStringLiteral("ISO %1").arg(m_metadata.iso);
    if (!m_metadata.focalLength.isEmpty())
        parts << m_metadata.focalLength;
    if (!m_metadata.exposureBias.isEmpty())
        parts << QStringLiteral("EV %1").arg(m_metadata.exposureBias);
    if (!m_metadata.dateTimeOriginal.isEmpty())
        parts << m_metadata.dateTimeOriginal;

    return parts.join(QStringLiteral("  |  "));
}
