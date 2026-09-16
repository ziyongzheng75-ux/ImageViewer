#include "MainPreview.h"
#include "../model/ImageProvider.h"
#include "../model/MetadataReader.h"
#include "MetadataOverlay.h"

#include <QPainter>
#include <QFontMetrics>
#include <QPaintEvent>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QShortcut>
#include <QFileInfo>
#include <QtMath>

// ═══════════════════════════════════════════════════════════
// 构造 / 析构
// ═══════════════════════════════════════════════════════════

MainPreview::MainPreview(ImageProvider *provider, QWidget *parent)
    : QWidget(parent)
    , m_provider(provider)
{
    setAttribute(Qt::WA_OpaquePaintEvent, true);   // 减少背景刷新闪烁
    setMouseTracking(false);
    setFocusPolicy(Qt::StrongFocus);                // 接收键盘事件
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(200, 200);

    // 连接 ImageProvider 的完整解码完成信号
    connect(m_provider, &ImageProvider::fullImageReady,
            this,       &MainPreview::onFullImageReady);
    connect(m_provider, &ImageProvider::halfSizeReady,
            this,       &MainPreview::onHalfSizeReady);

    // 元数据读取器 + EXIF 覆盖层
    m_metadataReader = new MetadataReader(this);
    m_overlay = new MetadataOverlay(this);

    // 快捷键：WidgetWithChildrenShortcut——只有本组件（或子控件）持有焦点时才响应。
    // 双面板布局下每个面板各有一个 MainPreview，用 WindowShortcut 会导致隐藏面板也触发
    auto *shortcutI = new QShortcut(QKeySequence(Qt::Key_I), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutI, &QShortcut::activated, this, [this]() {
        if (m_overlay)
            m_overlay->cycleMode();
    });
    auto *shortcutReset = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_0), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutReset, &QShortcut::activated, this, [this]() {
        resetZoom();
    });
}

// ═══════════════════════════════════════════════════════════
// 公共接口
// ═══════════════════════════════════════════════════════════

void MainPreview::showImage(const QString &filePath)
{
    m_currentFilePath = filePath;
    m_hasFullImage    = false;
    m_fullImageRequested = false;
    m_zoom            = 1.0;
    m_offset          = QPointF(0, 0);

    // 第二步：尝试从 half-size 缓存取图（同源，秒出）
    QImage half = m_provider->getHalfSize(filePath);
    if (!half.isNull()) {
        m_currentImage = half;
    } else {
        // 回退到 JPEG 预览垫底
        m_currentImage = m_provider->quickThumbnail(filePath, 1600);
    }
    // 不在这里触发完整解码——等用户缩放时再解

    // 读取 EXIF 元数据并传给覆盖层
    if (m_metadataReader) {
        PhotoMetadata meta = m_metadataReader->readMetadata(filePath);
        m_overlay->setMetadata(meta);
    }

    render();
    emit imageChanged(filePath);
}

void MainPreview::clear()
{
    m_currentFilePath.clear();
    m_currentImage  = QImage();
    m_hasFullImage  = false;
    m_zoom          = 1.0;
    m_offset        = QPointF(0, 0);
    m_dragging      = false;
    render();
}

double MainPreview::zoomFactor() const
{
    return m_zoom;
}

void MainPreview::resetZoom()
{
    if (m_currentImage.isNull())
        return;

    m_zoom   = 1.0;
    m_offset = QPointF(0, 0);
    render();
}

// ═══════════════════════════════════════════════════════════
// 事件处理
// ═══════════════════════════════════════════════════════════

void MainPreview::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    // 黑色背景
    painter.fillRect(rect(), Qt::black);

    if (m_currentImage.isNull()) {
        paintFileName(painter);
        return;
    }

    // 计算实际缩放倍率
    const double baseScale = computeFitScale();
    const double scale     = baseScale * m_zoom;

    const double imgW = m_currentImage.width()  * scale;
    const double imgH = m_currentImage.height() * scale;

    // 居中 + 平移偏移
    const double cx = (width()  - imgW) / 2.0 + m_offset.x();
    const double cy = (height() - imgH) / 2.0 + m_offset.y();

    painter.drawImage(QRectF(cx, cy, imgW, imgH), m_currentImage);

    // 文件名画在最上层：图片放大滑到右上角时，阴影保证名字仍可读
    paintFileName(painter);
}

void MainPreview::wheelEvent(QWheelEvent *event)
{
    if (m_currentImage.isNull())
        return;

    const double baseScale = computeFitScale();
    const double oldScale  = baseScale * m_zoom;

    // 鼠标在控件中的位置
    const QPointF mousePos = event->position();

    // 缩放前鼠标下的图像坐标（像素）
    const double oldImgW = m_currentImage.width()  * oldScale;
    const double oldImgH = m_currentImage.height() * oldScale;
    const double imgX    = mousePos.x() - (width()  - oldImgW) / 2.0 - m_offset.x();
    const double imgY    = mousePos.y() - (height() - oldImgH) / 2.0 - m_offset.y();
    const double imgCoordX = imgX / oldScale;
    const double imgCoordY = imgY / oldScale;

    // 只放大才触发全量解码（缩小不需要全量图）
    if (event->angleDelta().y() > 0 && !m_hasFullImage && !m_fullImageRequested) {
        m_fullImageRequested = true;
        m_provider->requestFullImage(m_currentFilePath);
    }

    // 计算缩放因子（每 120 delta = 1 格 ≈ 10%）
    const double zoomFactor = 1.0 + event->angleDelta().y() / 120.0 * 0.1;
    m_zoom = qBound(m_minZoom, m_zoom * zoomFactor, m_maxZoom);

    // 缩放后的新缩放
    const double newScale = baseScale * m_zoom;

    // 调整偏移使缩放中心跟随鼠标位置
    const double newImgW = m_currentImage.width()  * newScale;
    const double newImgH = m_currentImage.height() * newScale;
    m_offset.setX(mousePos.x() - (width()  - newImgW) / 2.0 - imgCoordX * newScale);
    m_offset.setY(mousePos.y() - (height() - newImgH) / 2.0 - imgCoordY * newScale);

    render();
}

void MainPreview::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !m_currentImage.isNull()) {
        m_dragging     = true;
        m_lastMousePos = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
}

void MainPreview::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging) {
        const QPoint delta = event->pos() - m_lastMousePos;
        m_offset += QPointF(delta);
        m_lastMousePos = event->pos();
        render();
    }
}

void MainPreview::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        setCursor(Qt::ArrowCursor);
    }
}

void MainPreview::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);

    // 如果当前是适合视图或图片为空，重新居中
    if (m_currentImage.isNull())
        return;

    // 当控件尺寸变化时，维持相同的图像显示区域大小（缩放倍率相对于新的 fit 基准调整）
    // 如果不主动调整，m_zoom=1.0 会重新适配新尺寸，效果自然
    // 但如果用户已经缩放/平移，我们希望保持画面中看到的内容区域不变。
    // 简单起见：只调整 offset 使图像中心保持居中比例
    const double oldW = event->oldSize().width();
    const double oldH = event->oldSize().height();
    if (oldW > 0 && oldH > 0) {
        m_offset.setX(m_offset.x() * (width()  / oldW));
        m_offset.setY(m_offset.y() * (height() / oldH));
    }

    render();
}

void MainPreview::keyPressEvent(QKeyEvent *event)
{
    // 快捷键已改用 QShortcut（I 键、Ctrl+0），不受焦点影响
    QWidget::keyPressEvent(event);
}

// ═══════════════════════════════════════════════════════════
// 私有槽
// ═══════════════════════════════════════════════════════════

void MainPreview::onFullImageReady(const QString &filePath, const QImage &image)
{
    if (filePath != m_currentFilePath)
        return;

    m_currentImage = image;
    m_hasFullImage = true;

    // 无缝切换：保留当前的 zoom 和 offset，画面内容不跳变。
    // half-size（~3000px）→ full（~6000px），m_zoom 相对于各自的 fit-to-view，
    // 所以同样的 m_zoom 在屏幕上显示的内容大小和位置保持一致。
    render();
    emit imageChanged(m_currentFilePath);
}

void MainPreview::onHalfSizeReady(const QString &filePath, const QImage &image)
{
    // 只替换当前照片的 half-size 缓存到位
    if (filePath != m_currentFilePath)
        return;
    if (m_hasFullImage)
        return;  // 已经有完整图了，不需要半尺寸

    // 如果用户还没缩放（没有触发完整解码），用 half-size 替换 JPEG 预览
    if (!m_fullImageRequested) {
        m_currentImage = image;
        m_zoom = 1.0;
        m_offset = QPointF(0, 0);
        render();
    }
}

// ═══════════════════════════════════════════════════════════
// 私有辅助
// ═══════════════════════════════════════════════════════════

QImage MainPreview::fitToView(const QImage &source) const
{
    if (source.isNull())
        return {};

    return source.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

double MainPreview::computeFitScale() const
{
    if (m_currentImage.isNull() || width() == 0 || height() == 0)
        return 1.0;

    const double scaleX = static_cast<double>(width())  / m_currentImage.width();
    const double scaleY = static_cast<double>(height()) / m_currentImage.height();
    return qMin(scaleX, scaleY);
}

void MainPreview::paintFileName(QPainter &painter)
{
    if (m_currentFilePath.isEmpty())
        return;

    const QString name = QFileInfo(m_currentFilePath).fileName();

    // 13px 与 MetadataOverlay 一致；中灰 #909090——黑底上清晰可读但不高调
    QFont nameFont;
    nameFont.setPixelSize(13);
    painter.setFont(nameFont);

    // 长名截断到控件宽度一半，中间省略保留首尾（扩展名仍可见）
    const QString elided = QFontMetrics(nameFont).elidedText(
        name, Qt::ElideMiddle, qMax(width() / 2, 160));

    // 距上边/右边 12px（与 MetadataOverlay 的 kEdgeOffset 一致）
    const QRect textRect(0, 12, width() - 12, height() - 12);

    // 一层半透明黑阴影：黑底上看不出来，图片垫底时保证可读
    painter.setPen(QColor(0, 0, 0, 150));
    painter.drawText(textRect.translated(1, 1),
                     Qt::AlignTop | Qt::AlignRight, elided);
    painter.setPen(QColor(0x90, 0x90, 0x90));
    painter.drawText(textRect, Qt::AlignTop | Qt::AlignRight, elided);
}

void MainPreview::render()
{
    update();
}
