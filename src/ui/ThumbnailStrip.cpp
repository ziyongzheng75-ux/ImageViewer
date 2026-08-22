#include "ThumbnailStrip.h"
#include "model/ImageFileModel.h"
#include "model/ImageProvider.h"

#include <QPainter>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScrollBar>
#include <QtMath>
#include <QCoreApplication>

// ── 常量 ────────────────────────────────────────────────────────────────

/// 每次点击箭头按钮时的滚动量（像素）
static constexpr int SCROLL_STEP = 124;

/// 缓存清理的保留范围（单位为可见页数的倍数）
static constexpr int CACHE_KEEP_PAGES = 2;

// ── 构造函数 ────────────────────────────────────────────────────────────

ThumbnailStrip::ThumbnailStrip(ImageProvider *provider, QWidget *parent)
    : QWidget(parent)
    , m_provider(provider)
{
    Q_ASSERT(provider);

    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumHeight(m_thumbHeight + 2 * VERTICAL_MARGIN + SCROLLBAR_HEIGHT);

    // 底部滚动条
    m_scrollBar = new QScrollBar(Qt::Horizontal, this);
    m_scrollBar->setFixedHeight(SCROLLBAR_HEIGHT);
    m_scrollBar->setCursor(Qt::ArrowCursor);
    m_scrollBar->setStyleSheet(QStringLiteral(
        "QScrollBar:horizontal {"
        "  background: #3a3a3a;"
        "  height: 14px;"
        "  border: none;"
        "  margin: 0;"
        "}"
        "QScrollBar::handle:horizontal {"
        "  background: #6a6a6a;"
        "  min-width: 20px;"
        "  border-radius: 3px;"
        "  margin: 3px 0;"
        "}"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {"
        "  width: 0;"
        "}"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {"
        "  background: none;"
        "}"
    ));
    connect(m_scrollBar, &QScrollBar::valueChanged, this, [this](int value) {
        m_scrollOffset = value;
        loadVisibleThumbnails();
        update();
    });

    // 连接 RAW 缩略图解码完成信号
    connect(m_provider, &ImageProvider::rawThumbnailReady,
            this, &ThumbnailStrip::onRawThumbnailReady);

    recalcThumbSize();
}

// ── setModel ────────────────────────────────────────────────────────────

void ThumbnailStrip::setModel(ImageFileModel *model)
{
    if (m_model) {
        disconnect(m_model, nullptr, this, nullptr);
    }

    m_model = model;

    if (m_model) {
        connect(m_model, &ImageFileModel::folderChanged,
                this, &ThumbnailStrip::onModelChanged);
        connect(m_model, &ImageFileModel::imageCountChanged,
                this, &ThumbnailStrip::onModelChanged);
    }

    onModelChanged();
}

// ── selectIndex ─────────────────────────────────────────────────────────

void ThumbnailStrip::selectIndex(int index)
{
    if (!m_model || index < 0 || index >= m_model->count())
        return;

    if (m_currentIndex == index)
        return;

    m_currentIndex = index;
    ensureVisible(index);
    update();

    // 当前照片的缩略图：最高优先级提交 RAW 解码（dedup 由 queue 保证）
    if (m_provider && m_model) {
        QString path = m_model->filePathAt(index);
        if (!path.isEmpty()) {
            m_provider->requestRawThumbnail(path, m_thumbMaxSize, 0);
        }
    }
}

// ── updateThumbnailFromFullImage ────────────────────────────────────────

void ThumbnailStrip::updateThumbnailFromFullImage(int index, const QImage &fullImage)
{
    if (!m_model || index < 0 || index >= m_model->count())
        return;

    QImage thumb = fullImage.scaled(m_thumbMaxSize, m_thumbMaxSize,
                                    Qt::KeepAspectRatio,
                                    Qt::SmoothTransformation);
    m_thumbCache.insert(index, QPixmap::fromImage(thumb));
    update();
}

// ── ensureVisible ───────────────────────────────────────────────────────

void ThumbnailStrip::ensureVisible(int index)
{
    if (!m_model || m_model->count() == 0)
        return;

    const auto area = thumbnailsArea();
    if (area.width() <= 0)
        return;

    const int cellWidth = m_thumbWidth + SPACING;
    const int thumbLeft = index * cellWidth - m_scrollOffset;

    // 缩略图偏左：右移使其左侧对齐到可视区域左边缘
    if (thumbLeft < 0) {
        m_scrollOffset = index * cellWidth;
    }
    // 缩略图偏右：左移使其右侧对齐到可视区域右边缘
    else if (thumbLeft + m_thumbWidth > area.width()) {
        m_scrollOffset = index * cellWidth - area.width() + m_thumbWidth;
    }
    // 已在可视区域内，不做调整
    else {
        return;
    }

    // 钳制滚动范围
    const int totalWidth = m_model->count() * cellWidth;
    const int visibleWidth = area.width();
    const int maxOffset = qMax(0, totalWidth - visibleWidth);
    m_scrollOffset = qBound(0, m_scrollOffset, maxOffset);
    updateScrollBar();
}

// ── thumbnailsArea ──────────────────────────────────────────────────────

QRect ThumbnailStrip::thumbnailsArea() const
{
    return QRect(ARROW_WIDTH, VERTICAL_MARGIN,
                 width() - 2 * ARROW_WIDTH, m_thumbHeight);
}

// ── indexAtPosition ─────────────────────────────────────────────────────

int ThumbnailStrip::indexAtPosition(const QPoint &pos) const
{
    if (!m_model || m_model->count() == 0)
        return -1;

    const auto area = thumbnailsArea();
    if (!area.contains(pos))
        return -1;

    const int cellWidth = m_thumbWidth + SPACING;
    const int xInArea = pos.x() - area.x() + m_scrollOffset;
    const int index = xInArea / cellWidth;

    if (index < 0 || index >= m_model->count())
        return -1;

    return index;
}

// ── loadVisibleThumbnails ───────────────────────────────────────────────

void ThumbnailStrip::loadVisibleThumbnails()
{
    if (!m_model || !m_provider || m_model->count() == 0)
        return;

    const auto area = thumbnailsArea();
    if (area.width() <= 0)
        return;

    const int cellWidth = m_thumbWidth + SPACING;

    // 计算可见范围索引
    int firstVisible = m_scrollOffset / cellWidth;
    int lastVisible = (m_scrollOffset + area.width() + cellWidth - 1) / cellWidth;

    firstVisible = qBound(0, firstVisible, m_model->count() - 1);
    lastVisible = qBound(0, lastVisible, m_model->count() - 1);

    // 加载可见范围内的缩略图
    for (int i = firstVisible; i <= lastVisible; ++i) {
        const QString path = m_model->filePathAt(i);
        if (path.isEmpty())
            continue;

        // JPEG 预览：同步秒出，没有缓存则生成
        if (!m_thumbCache.contains(i)) {
            const QImage img = m_provider->quickThumbnail(path, m_thumbMaxSize);
            if (!img.isNull()) {
                m_thumbCache.insert(i, QPixmap::fromImage(img));
            }
        }

        // RAW 解码：后台优先级队列，距离可见窗口中心越近越优先
        int visibleCenter = (firstVisible + lastVisible) / 2;
        int distance = qAbs(i - visibleCenter);
        m_provider->requestRawThumbnail(path, m_thumbMaxSize, distance);
    }

    // 清理远离可见范围的缓存条目以控制内存占用
    const int keepRange = (area.width() / qMax(1, cellWidth)) * CACHE_KEEP_PAGES;
    QList<int> toRemove;
    for (auto it = m_thumbCache.constBegin(); it != m_thumbCache.constEnd(); ++it) {
        if (it.key() < firstVisible - keepRange ||
            it.key() > lastVisible + keepRange) {
            toRemove.append(it.key());
        }
    }
    for (int key : toRemove) {
        m_thumbCache.remove(key);
    }
}

// ── onModelChanged ──────────────────────────────────────────────────────

void ThumbnailStrip::onModelChanged()
{
    m_thumbCache.clear();
    m_scrollOffset = 0;
    updateScrollBar();
    m_currentIndex = -1;

    const int count = m_model->count();

    // 全量加载 JPEG 预览到缩略图缓存，确保打开文件夹就有图
    for (int i = 0; i < count; ++i) {
        QString path = m_model->filePathAt(i);
        if (!path.isEmpty()) {
            QImage img = m_provider->quickThumbnail(path, m_thumbMaxSize);
            if (!img.isNull())
                m_thumbCache.insert(i, QPixmap::fromImage(img));
        }
        // 每 20 张让 UI 喘口气，避免窗口卡住
        if (i % 20 == 0)
            QCoreApplication::processEvents();
    }
    update();

    // 全量预加载 RAW：把所有 RAW 文件投进后台队列
    for (int i = 0; i < count; ++i) {
        QString path = m_model->filePathAt(i);
        if (!path.isEmpty())
            m_provider->requestRawThumbnail(path, m_thumbMaxSize, i + 10);
    }
}

// ── onRawThumbnailReady ─────────────────────────────────────────────────

void ThumbnailStrip::onRawThumbnailReady(const QString &filePath, const QImage &thumb)
{
    if (!m_model)
        return;

    int idx = m_model->indexOf(filePath);
    if (idx < 0)
        return;

    // 存储全分辨率缩略图，不在此处缩放
    // paintEvent 会根据当前 m_thumbWidth × m_thumbHeight 用 Qt::SmoothTransformation 缩放绘制
    m_thumbCache.insert(idx, QPixmap::fromImage(thumb));
    update();
}

// ── resizeEvent ─────────────────────────────────────────────────────────

void ThumbnailStrip::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    recalcThumbSize();
    if (m_currentIndex >= 0) {
        ensureVisible(m_currentIndex);
    }
    loadVisibleThumbnails();
    update();
    m_scrollBar->setGeometry(ARROW_WIDTH, height() - SCROLLBAR_HEIGHT,
                             width() - 2 * ARROW_WIDTH, 12);
    updateScrollBar();
}

// ── updateScrollBar ──────────────────────────────────────────────────────

void ThumbnailStrip::updateScrollBar()
{
    if (!m_model || m_model->count() == 0) {
        m_scrollBar->setRange(0, 0);
        return;
    }
    const int totalWidth = m_model->count() * (m_thumbWidth + SPACING);
    const int visibleWidth = thumbnailsArea().width();
    const int maxOffset = qMax(0, totalWidth - visibleWidth);
    m_scrollBar->setRange(0, maxOffset);
    m_scrollBar->setPageStep(visibleWidth);
    m_scrollBar->setSingleStep(SCROLL_STEP);
    m_scrollBar->setValue(m_scrollOffset);
}

// ── recalcThumbSize ─────────────────────────────────────────────────────

void ThumbnailStrip::recalcThumbSize()
{
    // 高度范围：窗口的 1/10 ~ 2/5
    int maxStripHeight = 0, minStripHeight = 0;
    QWidget *p = parentWidget();
    if (p) {
        maxStripHeight = p->height() * 2 / 5;
        minStripHeight = p->height() / 10;
    }
    if (maxStripHeight > 0) setMaximumHeight(maxStripHeight);
    if (minStripHeight > 0) setMinimumHeight(minStripHeight);

    // 当前显示尺寸（paintEvent 用）
    int availHeight = height() - 2 * VERTICAL_MARGIN - SCROLLBAR_HEIGHT;
    int maxAvail = maxStripHeight > 0 ? maxStripHeight - 2 * VERTICAL_MARGIN - SCROLLBAR_HEIGHT : 9999;
    availHeight = qBound(40, availHeight, maxAvail);
    m_thumbHeight = availHeight;
    m_thumbWidth = static_cast<int>(m_thumbHeight * 1.5);

    // 一次解码，终身使用：缩略图始终按最大可能尺寸解码
    int maxThumbHeight = maxStripHeight - 2 * VERTICAL_MARGIN - SCROLLBAR_HEIGHT;
    int newMaxSize = qMax(static_cast<int>(maxThumbHeight * 1.5), qMax(80, maxThumbHeight)) * 2;
    if (newMaxSize > m_thumbMaxSize) {
        m_thumbMaxSize = newMaxSize;
        // 尺寸变大，清空旧缓存重新加载
        m_thumbCache.clear();
        loadVisibleThumbnails();
    }
    update();
}

// ── paintEvent ──────────────────────────────────────────────────────────

void ThumbnailStrip::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    // ── 颜色常量 ──
    static const QColor background(43, 43, 43);         // 深灰底色
    static const QColor arrowBackground(55, 55, 55);    // 箭头按钮区域底色
    static const QColor arrowForeground(200, 200, 200); // 箭头前景色
    static const QColor selectionBorder(30, 144, 255);  // 选中边框（DodgerBlue）
    static const QColor placeholderBg(60, 60, 60);      // 未加载的缩略图占位色

    const int w = width();
    const int h = height();

    // ── 背景填充 ──
    painter.fillRect(rect(), background);

    // ── 左右箭头按钮区域背景 ──
    painter.fillRect(0, 0, ARROW_WIDTH, h, arrowBackground);
    painter.fillRect(w - ARROW_WIDTH, 0, ARROW_WIDTH, h, arrowBackground);

    // 在箭头与缩略图之间画一条细分割线，增强视觉层次
    static const QColor dividerColor(70, 70, 70);
    painter.setPen(QPen(dividerColor, 1));
    painter.drawLine(ARROW_WIDTH, 0, ARROW_WIDTH, h);
    painter.drawLine(w - ARROW_WIDTH, 0, w - ARROW_WIDTH, h);

    // ── 绘制左箭头（◀ 三角形） ──
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(arrowForeground);
        const int cx = ARROW_WIDTH / 2;
        const int cy = h / 2;
        const int as = 7; // 三角形边长
        QPolygonF arrow;
        arrow << QPointF(cx + as * 0.4, cy - as)
              << QPointF(cx + as * 0.4, cy + as)
              << QPointF(cx - as * 0.6, cy);
        painter.drawPolygon(arrow);
    }

    // ── 绘制右箭头（▶ 三角形） ──
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(arrowForeground);
        const int cx = w - ARROW_WIDTH / 2;
        const int cy = h / 2;
        const int as = 7;
        QPolygonF arrow;
        arrow << QPointF(cx - as * 0.4, cy - as)
              << QPointF(cx - as * 0.4, cy + as)
              << QPointF(cx + as * 0.6, cy);
        painter.drawPolygon(arrow);
    }

    if (!m_model || m_model->count() == 0)
        return;

    // ── 绘制缩略图 ──
    const auto area = thumbnailsArea();
    const int cellWidth = m_thumbWidth + SPACING;

    // 裁剪到缩略图区域，防止缩略图溢出到箭头区域
    painter.save();
    painter.setClipRect(area);

    // 计算当前需要绘制的索引范围
    const int count = m_model->count();
    int firstIdx = m_scrollOffset / cellWidth;
    int lastIdx = (m_scrollOffset + area.width() + cellWidth - 1) / cellWidth;
    firstIdx = qBound(0, firstIdx, count - 1);
    lastIdx = qBound(0, lastIdx, count - 1);

    for (int i = firstIdx; i <= lastIdx; ++i) {
        const int x = area.x() + i * cellWidth - m_scrollOffset;
        const int y = area.y();
        const QRect thumbRect(x, y, m_thumbWidth, m_thumbHeight);

        // 占位背景
        painter.fillRect(thumbRect, placeholderBg);

        // 绘制缩略图（保持宽高比，居中放置）
        auto cacheIt = m_thumbCache.constFind(i);
        if (cacheIt != m_thumbCache.constEnd() && !cacheIt->isNull()) {
            const QPixmap &src = cacheIt.value();
            const QPixmap scaled = src.scaled(m_thumbWidth, m_thumbHeight,
                                              Qt::KeepAspectRatio,
                                              Qt::SmoothTransformation);
            const int dx = x + (m_thumbWidth - scaled.width()) / 2;
            const int dy = y + (m_thumbHeight - scaled.height()) / 2;
            painter.drawPixmap(dx, dy, scaled);
        }

        // 选中高亮边框（2px 蓝色）
        if (i == m_currentIndex) {
            painter.setPen(QPen(selectionBorder, SELECTED_BORDER));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(QRectF(thumbRect).adjusted(0.5, 0.5, -0.5, -0.5));
        }
    }

    painter.restore();
}

// ── mousePressEvent ─────────────────────────────────────────────────────

void ThumbnailStrip::mousePressEvent(QMouseEvent *event)
{
    if (!m_model || m_model->count() == 0) {
        QWidget::mousePressEvent(event);
        return;
    }

    const int px = static_cast<int>(event->position().x());
    const int py = static_cast<int>(event->position().y());

    // ── 左箭头：上一张 ──
    if (px < ARROW_WIDTH && m_model->count() > 0) {
        int newIdx = qMax(0, m_currentIndex - 1);
        if (newIdx != m_currentIndex) {
            m_currentIndex = newIdx;
            ensureVisible(m_currentIndex);
            update();
            emit imageSelected(m_currentIndex);
        }
        return;
    }

    // ── 右箭头：下一张 ──
    if (px > width() - ARROW_WIDTH && m_model->count() > 0) {
        int newIdx = qMin(m_model->count() - 1, m_currentIndex + 1);
        if (newIdx != m_currentIndex) {
            m_currentIndex = newIdx;
            ensureVisible(m_currentIndex);
            update();
            emit imageSelected(m_currentIndex);
        }
        return;
    }

    // ── 缩略图区域：选中 + 开始拖动 ──
    const int idx = indexAtPosition(QPoint(px, py));
    if (idx >= 0) {
        m_currentIndex = idx;
        update();
        emit imageSelected(idx);
    }

    // 无论在缩略图上还是空白区域，都开始拖动，方便快速滚动
    m_dragging = true;
    m_dragStartX = px;
    m_dragStartScrollOffset = m_scrollOffset;
    setCursor(Qt::ClosedHandCursor);
}

// ── mouseMoveEvent ──────────────────────────────────────────────────────

void ThumbnailStrip::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging || !m_model || m_model->count() == 0) {
        QWidget::mouseMoveEvent(event);
        return;
    }

    const int delta = m_dragStartX - static_cast<int>(event->position().x());
    const int totalWidth = m_model->count() * (m_thumbWidth + SPACING);
    const int visibleWidth = thumbnailsArea().width();
    const int maxOffset = qMax(0, totalWidth - visibleWidth);
    m_scrollOffset = qBound(0, m_dragStartScrollOffset + delta, maxOffset);

    loadVisibleThumbnails();
    update();
    updateScrollBar();
}

// ── mouseReleaseEvent ────────────────────────────────────────────────────

void ThumbnailStrip::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        setCursor(Qt::PointingHandCursor);
    }
    QWidget::mouseReleaseEvent(event);
}

// ── wheelEvent ──────────────────────────────────────────────────────────

void ThumbnailStrip::wheelEvent(QWheelEvent *event)
{
    if (!m_model || m_model->count() == 0) {
        QWidget::wheelEvent(event);
        return;
    }

    // 优先使用水平滚动量；若为 0 则回退到垂直滚动量
    const int delta = event->angleDelta().x()
                          ? event->angleDelta().x()
                          : event->angleDelta().y();
    const int step = (delta > 0) ? -SCROLL_STEP : SCROLL_STEP;

    const int totalWidth = m_model->count() * (m_thumbWidth + SPACING);
    const int visibleWidth = thumbnailsArea().width();
    const int maxOffset = qMax(0, totalWidth - visibleWidth);

    const int newOffset = qBound(0, m_scrollOffset + step, maxOffset);
    if (newOffset != m_scrollOffset) {
        m_scrollOffset = newOffset;
        loadVisibleThumbnails();
        update();
    }

    updateScrollBar();
    event->accept();
}
