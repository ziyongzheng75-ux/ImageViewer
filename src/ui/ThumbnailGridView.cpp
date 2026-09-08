#include "ThumbnailGridView.h"
#include "../model/FolderBrowserModel.h"
#include "../model/ImageProvider.h"

#include <QPainter>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTimer>
#include <QCoreApplication>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QFontMetrics>
#include <QFrame>
#include <QToolTip>
#include <QHelpEvent>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>
#include <climits>

// 缩略图固定按最大尺寸渲染（约 2x 最大缩放 2.0 的显示尺寸 300x220 @retina），
// 缩放时直接对大图做绘制缩放，不重新读取文件 —— 否则每次缩放 RAW 都要重新解码
static const int kThumbMaxSize = 640;

// 单元格布局基准值：「日」字格（上格 icon 固定高，下格名字行数自适应）。
// 实际尺寸 = 基准值 × 当前缩放级别（view->zoomFactor()），边距不随缩放变化。
static const int CELL_W_BASE  = 170;
static const int THUMB_W_BASE = 150;
static const int THUMB_H_BASE = 110;   // 上格 icon 区高度（固定）
static const int PAD_TOP      = 8;     // 格子上边距
static const int PAD_GAP      = 6;     // icon 区与名字之间的中缝
static const int PAD_BOT      = 6;     // 格子下边距
static const int TEXT_W_BASE  = 162;   // 名字文本宽度

// 名字字体
static QFont nameFont(const QFont &base)
{
    QFont f = base;
    f.setPointSize(10);
    return f;
}

/** 名字在指定宽度下自然换行的行数（最少 1 行） */
static int linesFor(const QFontMetrics &fm, const QString &name, int width)
{
    const QRect br = fm.boundingRect(QRect(0, 0, width, INT_MAX),
                                     Qt::TextWordWrap, name);
    return qMax(1, (br.height() + fm.lineSpacing() - 1) / fm.lineSpacing());
}

/** 名字超过 maxLines 行时从中间省略（保留两端，类似 Qt::ElideMiddle） */
static QString elideToLines(const QString &name, const QFont &font, int width, int maxLines)
{
    const QFontMetrics fm(font);
    if (linesFor(fm, name, width) <= maxLines)
        return name;

    // 二分：保留 total 个字符（前半来自开头、后半来自结尾），取能装进 maxLines 行的最大值
    int lo = 0, hi = name.size();
    QString best = QStringLiteral("…");
    while (lo <= hi) {
        const int total = (lo + hi) / 2;
        const int left = (total + 1) / 2;
        const QString cand = name.left(left) + QStringLiteral("…")
                           + name.mid(name.size() - (total - left));
        if (linesFor(fm, cand, width) <= maxLines) {
            best = cand;
            lo = total + 1;
        } else {
            hi = total - 1;
        }
    }
    return best;
}

/** 显示行数：封顶 2 行 */
static int displayLineCount(const QString &name, const QFont &font, int textWidth)
{
    return qMin(2, linesFor(QFontMetrics(font), name, textWidth));
}

/**
 * @brief 图标网格绘制代理：「日」字格
 *
 * 上格 icon 区（150×110 固定）：缩略图 fit 居中 / 文件夹图标 90px 居中；
 * 下格文件名（1~2 行自适应，超出中间省略，悬停显示完整名）。
 * 缩略图从 ThumbnailGridView::thumbnailFor() 取（控件自己管理缓存），
 * 未加载时画灰色占位块。
 */
class ThumbnailGridDelegate : public QStyledItemDelegate
{
public:
    explicit ThumbnailGridDelegate(ThumbnailGridView *view)
        : QStyledItemDelegate(view), m_view(view) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        painter->save();

        // 选中背景（低饱和灰蓝，贴合深色主题，不过于刺眼）
        if (option.state & QStyle::State_Selected) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(62, 88, 130, 110));
            painter->drawRoundedRect(option.rect.adjusted(2, 2, -2, -2), 6, 6);
        }

        const bool isFolder = index.data(FolderBrowserModel::IsFolderRole).toBool();
        const QString name = index.data(FolderBrowserModel::FileNameRole).toString();
        const QFont font = nameFont(option.font);

        // 布局尺寸 = 基准值 × 缩放级别（格子与 icon 同步缩放，边距固定）
        const double z = m_view->zoomFactor();
        const int thumbW = qRound(THUMB_W_BASE * z);
        const int thumbH = qRound(THUMB_H_BASE * z);
        const int textW  = qRound(TEXT_W_BASE * z);

        const int textH = displayLineCount(name, font, textW) * QFontMetrics(font).lineSpacing();

        // 「日」字格：上格 icon 区（固定高），下格名字（1~2 行自适应）
        const QRect cell = option.rect;
        const QRect iconArea(cell.x() + (cell.width() - thumbW) / 2,
                             cell.y() + PAD_TOP, thumbW, thumbH);
        const QRect textArea(cell.x() + 4, iconArea.bottom() + PAD_GAP,
                             textW, textH);

        if (isFolder) {
            QIcon icon = option.widget->style()->standardIcon(QStyle::SP_DirIcon);
            // pixmap() 返回的位图已带正确 dpr（retina 下 2 倍像素），
            // 直接按逻辑尺寸居中绘制，不缩放
            QPixmap pm = icon.pixmap(thumbW, thumbH);
            const qreal lw = pm.width() / pm.devicePixelRatio();
            const qreal lh = pm.height() / pm.devicePixelRatio();
            painter->drawPixmap(iconArea.x() + qRound((iconArea.width() - lw) / 2),
                                iconArea.y() + qRound((iconArea.height() - lh) / 2),
                                pm);
        } else {
            // 绘制尺寸已按 dpr 缩放并缓存（scaledThumbnail），直接居中绘制
            QPixmap pm = m_view->scaledThumbnail(index, iconArea.size());
            if (pm.isNull()) {
                // 未加载：灰色占位块
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(58, 58, 58));
                painter->drawRoundedRect(iconArea, 4, 4);
            } else {
                const qreal lw = pm.width() / pm.devicePixelRatio();
                const qreal lh = pm.height() / pm.devicePixelRatio();
                painter->drawPixmap(iconArea.x() + qRound((iconArea.width() - lw) / 2),
                                    iconArea.y() + qRound((iconArea.height() - lh) / 2),
                                    pm);
            }
        }

        // 文件名：最多 2 行，超出中间省略（保留扩展名可见）
        painter->setPen(QColor(220, 220, 220));
        painter->setFont(font);
        const QString shown = elideToLines(name, font, textW, 2);
        painter->drawText(textArea, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                          shown);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QString name = index.data(FolderBrowserModel::FileNameRole).toString();
        const QFont font = nameFont(option.font);
        const double z = m_view->zoomFactor();
        const int textH = displayLineCount(name, font, qRound(TEXT_W_BASE * z))
                          * QFontMetrics(font).lineSpacing();
        return QSize(qRound(CELL_W_BASE * z),
                     PAD_TOP + qRound(THUMB_H_BASE * z) + PAD_GAP + textH + PAD_BOT);
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() == QEvent::ToolTip && index.isValid()) {
            const QString name = index.data(FolderBrowserModel::FileNameRole).toString();
            QStringList lines;
            lines << name;

            // 图片：追加拍摄参数（有数据才显示，缺哪个省哪个）
            if (!index.data(FolderBrowserModel::IsFolderRole).toBool()) {
                const PhotoMetadata &m = m_view->metadataFor(index);
                // 曝光参数一行：快门 · 光圈 · ISO（有数据才显示，缺哪个省哪个）
                QStringList params;
                if (!m.shutterSpeed.isEmpty()) params << m.shutterSpeed;
                if (!m.aperture.isEmpty())    params << m.aperture;
                if (!m.iso.isEmpty())         params << QStringLiteral("ISO %1").arg(m.iso);
                if (!params.isEmpty())
                    lines << params.join(QStringLiteral(" · "));

                // 焦距 | 补偿 一行（有数据才显示，缺哪个省哪个）
                QStringList gear;
                if (!m.focalLength.isEmpty())  gear << m.focalLength;
                if (!m.exposureBias.isEmpty()) gear << QStringLiteral("%1EV").arg(m.exposureBias);
                if (!gear.isEmpty())
                    lines << gear.join(QStringLiteral("  |  "));

                // 机身、拍摄时间各一行，直接显示值
                if (!m.cameraModel.isEmpty())
                    lines << m.cameraModel;
                if (!m.dateTimeOriginal.isEmpty())
                    lines << m.dateTimeOriginal;
            }

            QToolTip::showText(event->globalPos(), lines.join(QLatin1Char('\n')), view);
            return true;
        }
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }

private:
    ThumbnailGridView *m_view;
};

// ═══════════════════════════════════════════════════════════
// ThumbnailGridView
// ═══════════════════════════════════════════════════════════

ThumbnailGridView::ThumbnailGridView(ImageProvider *provider, QWidget *parent)
    : QListView(parent)
    , m_provider(provider)
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setDragEnabled(false);
    // 不设 uniformItemSizes：格子高度随名字行数变化（「日」字格）
    setWordWrap(true);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setFrameShape(QFrame::NoFrame);
    setSpacing(6);

    // 深色背景，与浏览模式一致
    setStyleSheet(QStringLiteral("QListView { background: #2b2b2b; }"));

    setItemDelegate(new ThumbnailGridDelegate(this));

    // 滚动 → 补载可见缩略图
    connect(verticalScrollBar(), &QScrollBar::valueChanged,
            this, &ThumbnailGridView::loadVisibleThumbnails);

    connect(m_provider, &ImageProvider::rawThumbnailReady,
            this, &ThumbnailGridView::onRawThumbnailReady);
}

void ThumbnailGridView::setFolderModel(FolderBrowserModel *model)
{
    m_model = model;
    m_thumbCache.clear();
    m_drawCache.clear();
    m_metaCache.clear();
    setModel(model);

    if (model) {
        // modelReset 改延迟触发：模型常在 MainWindow 构造期 setFolder，
        // 同步触发会重入事件循环（详见 loadVisibleThumbnails 注释）
        connect(model, &QAbstractItemModel::modelReset, this, [this]() {
            QTimer::singleShot(0, this, &ThumbnailGridView::loadVisibleThumbnails);
        });
    }

    // 等布局完成后再加载
    QTimer::singleShot(0, this, &ThumbnailGridView::loadVisibleThumbnails);
}

QPixmap ThumbnailGridView::thumbnailFor(const QModelIndex &index) const
{
    if (!index.isValid() || !m_model)
        return {};
    return m_thumbCache.value(m_model->filePathAt(index.row()));
}

const PhotoMetadata &ThumbnailGridView::metadataFor(const QModelIndex &index) const
{
    static const PhotoMetadata s_empty;
    if (!index.isValid() || !m_model)
        return s_empty;

    const QString path = m_model->filePathAt(index.row());
    auto it = m_metaCache.find(path);
    if (it != m_metaCache.end())
        return it.value();
    // 读取失败返回全空结构，同样入缓存，避免对无 EXIF 的文件反复读盘
    return *m_metaCache.insert(path, m_reader.readMetadata(path));
}

QPixmap ThumbnailGridView::scaledThumbnail(const QModelIndex &index, const QSize &target) const
{
    if (!index.isValid() || !m_model)
        return {};

    const QString path = m_model->filePathAt(index.row());
    const int dpr = qMax(1, qRound(devicePixelRatioF()));
    const QSize px = target * dpr;

    // 同尺寸已缓存 → 直接返回（滚动/重绘零缩放成本）
    auto it = m_drawCache.constFind(path);
    if (it != m_drawCache.end() && it.value().size() == px)
        return it.value();

    // 从 640px 源大图缩到目标尺寸（一次缩放，随后按尺寸缓存）
    QPixmap src = m_thumbCache.value(path);
    if (src.isNull())
        return {};

    QPixmap out = src.scaled(px, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    out.setDevicePixelRatio(dpr);
    m_drawCache.insert(path, out);
    return out;
}

void ThumbnailGridView::mouseDoubleClickEvent(QMouseEvent *event)
{
    QListView::mouseDoubleClickEvent(event);

    if (event->button() != Qt::LeftButton || !m_model)
        return;

    QModelIndex idx = indexAt(event->pos());
    if (!idx.isValid())
        return;

    if (m_model->isFolderAt(idx.row()))
        emit folderActivated(m_model->filePathAt(idx.row()));
    else
        emit imageActivated(m_model->filePathAt(idx.row()));
}

void ThumbnailGridView::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    loadVisibleThumbnails();
}

void ThumbnailGridView::wheelEvent(QWheelEvent *event)
{
    // Ctrl/Option(Alt)+滚轮：上报缩放意图（+1 放大 / -1 缩小），由面板决定
    // 网格缩放范围之外（继续缩小到列表模式 / 列表放大回网格）由面板跨模式处理
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
        const int delta = event->angleDelta().y();
        if (delta != 0) {
            emit ctrlWheelZoom(delta > 0 ? 1 : -1);
            event->accept();
            return;
        }
    }
    QListView::wheelEvent(event);
}

void ThumbnailGridView::setZoom(double zoom)
{
    const double clamped = qBound(0.5, zoom, 2.0);
    if (qAbs(clamped - m_zoom) < 1e-9)
        return;

    m_zoom = clamped;
    // 源大图（640px）常驻缓存不重读；缩放只重建绘制尺寸缓存（纯内存缩放）+ 重排，
    // 不重新读取文件 —— 否则每次缩放 RAW 都要重新解码，卡顿
    m_drawCache.clear();
    doItemsLayout();        // Adjust 模式自动按新 sizeHint 重排
    // 补载缩放后新露出、此前未加载过的条目（已缓存的直接命中，RAW 有缓存检查不会重复解码）
    loadVisibleThumbnails();
    emit zoomChanged(m_zoom);
}

void ThumbnailGridView::loadVisibleThumbnails()
{
    // processEvents 期间可能重入（滚动/重绘触发），标记待补载
    if (m_loading) {
        m_reloadPending = true;
        return;
    }
    if (!m_model || m_model->count() == 0)
        return;

    m_loading = true;

    // 可见范围：多点采样。仅采两个角落点会在滚动位置落在 item 间隙 /
    // 布局未完成时失败，回退到第 0 行 —— 视口实际显示的区域永远不加载
    const QRect vp = viewport()->rect();
    QModelIndex firstIdx = indexAt(vp.topLeft() + QPoint(8, 8));
    if (!firstIdx.isValid())
        firstIdx = indexAt(vp.topLeft() + QPoint(vp.width() / 2, 8));
    if (!firstIdx.isValid())
        firstIdx = indexAt(vp.center());
    if (!firstIdx.isValid()) {
        // 布局未完成（indexAt 全部落空）：强制布局后重试
        doItemsLayout();
        firstIdx = indexAt(vp.topLeft() + QPoint(8, 8));
        if (!firstIdx.isValid())
            firstIdx = indexAt(vp.center());
    }

    QModelIndex lastIdx = indexAt(QPoint(vp.width() - 8, vp.height() - 8));
    if (!lastIdx.isValid())
        lastIdx = indexAt(QPoint(vp.width() / 2, vp.height() - 8));
    if (!lastIdx.isValid())
        lastIdx = firstIdx;

    int first = firstIdx.isValid() ? firstIdx.row() : 0;
    int last = lastIdx.isValid() ? qMax(first, lastIdx.row()) : -1;
    if (last < 0)
        last = qMin(m_model->count() - 1, first + 120);

    // 预取前后各 ~1 屏：掩盖采样误差，滚动方向提前加载（已缓存的零开销）
    first = qMax(0, first - 40);
    last = qMin(m_model->count() - 1, last + 40);

    int visibleCenter = (first + last) / 2;

    // 固定最大尺寸：缩放时复用缓存，不重新读取
    const int maxSize = kThumbMaxSize;

    for (int row = first; row <= last; ++row) {
        if (m_model->isFolderAt(row))
            continue;

        const QString path = m_model->filePathAt(row);

        // JPEG/内嵌预览：同步秒出
        // （刻意不 processEvents：该函数可能在 MainWindow 构造期经
        //   modelReset 触发，重入事件循环会在控件未就绪时刷新视图，
        //   破坏 QWidget children 列表 —— 曾导致启动崩溃）
        if (!m_thumbCache.contains(path)) {
            QImage img = m_provider->quickThumbnail(path, maxSize);
            if (!img.isNull())
                m_thumbCache.insert(path, QPixmap::fromImage(img));
        }

        // RAW 升级：后台优先级队列（距可见中心越近优先级越高）
        m_provider->requestRawThumbnail(path, maxSize,
                                        qAbs(row - visibleCenter));
    }

    // 预读可见行 EXIF（后台线程）：悬停提示零等待。
    // 若等到悬停时才同步解析（exiv2 打开文件），首次悬停每张图会卡几十 ms。
    // 占位空结构防止重复预读；解析结果回主线程写缓存。
    for (int row = first; row <= last; ++row) {
        if (m_model->isFolderAt(row))
            continue;
        const QString path = m_model->filePathAt(row);
        if (m_metaCache.contains(path))
            continue;
        m_metaCache.insert(path, PhotoMetadata());   // 占位
        QPointer<ThumbnailGridView> guard(this);
        (void)QtConcurrent::run([guard, path]() {
            MetadataReader reader;                   // 局部实例：线程安全，不共享成员
            const PhotoMetadata meta = reader.readMetadata(path);
            if (guard) {
                QMetaObject::invokeMethod(guard, [guard, path, meta]() {
                    if (guard)
                        guard->m_metaCache.insert(path, meta);
                }, Qt::QueuedConnection);
            }
        });
    }

    m_loading = false;
    viewport()->update();

    if (m_reloadPending) {
        m_reloadPending = false;
        QTimer::singleShot(0, this, &ThumbnailGridView::loadVisibleThumbnails);
    }
}

void ThumbnailGridView::onRawThumbnailReady(const QString &filePath, const QImage &thumb)
{
    if (thumb.isNull())
        return;

    // 无条件更新：内嵌预览读取失败的 RAW 从未进入缓存（quickThumbnail 返回 null），
    // 若用 contains 过滤，后台解码完成后也不显示，条目永远灰色
    m_thumbCache.insert(filePath, QPixmap::fromImage(thumb));
    m_drawCache.remove(filePath);   // 预览图已更新，旧的绘制缓存作废
    viewport()->update();
}
