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
#include <climits>

// 单元格布局常量：「日」字格（上格 icon 固定高，下格名字行数自适应）
static const int CELL_W   = 170;
static const int THUMB_W  = 150;
static const int THUMB_H  = 110;   // 上格 icon 区高度（固定）
static const int PAD_TOP  = 8;     // 格子上边距
static const int PAD_GAP  = 6;     // icon 区与名字之间的中缝
static const int PAD_BOT  = 6;     // 格子下边距
static const int TEXT_W   = 162;   // 名字文本宽度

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
static int displayLineCount(const QString &name, const QFont &font)
{
    return qMin(2, linesFor(QFontMetrics(font), name, TEXT_W));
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

        // 选中背景
        if (option.state & QStyle::State_Selected) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(45, 120, 210, 120));
            painter->drawRoundedRect(option.rect.adjusted(2, 2, -2, -2), 6, 6);
        }

        const bool isFolder = index.data(FolderBrowserModel::IsFolderRole).toBool();
        const QString name = index.data(FolderBrowserModel::FileNameRole).toString();
        const QFont font = nameFont(option.font);
        const int textH = displayLineCount(name, font) * QFontMetrics(font).lineSpacing();

        // 「日」字格：上格 icon 区（固定高），下格名字（1~2 行自适应）
        const QRect cell = option.rect;
        const QRect iconArea(cell.x() + (cell.width() - THUMB_W) / 2,
                             cell.y() + PAD_TOP, THUMB_W, THUMB_H);
        const QRect textArea(cell.x() + 4, iconArea.bottom() + PAD_GAP,
                             TEXT_W, textH);

        // 高分辨率绘制：目标按屏幕 dpr 取像素（retina 2x 下 2 倍），
        // 用带 dpr 标记的 QPixmap 绘制，避免降采样后放大变模糊
        const int dpr = qMax(1, qRound(option.widget->devicePixelRatioF()));

        if (isFolder) {
            QIcon icon = option.widget->style()->standardIcon(QStyle::SP_DirIcon);
            // pixmap() 返回的位图已带正确 dpr（retina 下 220x220 像素、逻辑 110x110），
            // 直接按逻辑尺寸居中绘制，不缩放
            QPixmap pm = icon.pixmap(THUMB_W, THUMB_H);
            const qreal lw = pm.width() / pm.devicePixelRatio();
            const qreal lh = pm.height() / pm.devicePixelRatio();
            painter->drawPixmap(iconArea.x() + qRound((iconArea.width() - lw) / 2),
                                iconArea.y() + qRound((iconArea.height() - lh) / 2),
                                pm);
        } else {
            QPixmap pm = m_view->thumbnailFor(index);
            if (pm.isNull()) {
                // 未加载：灰色占位块
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(58, 58, 58));
                painter->drawRoundedRect(iconArea, 4, 4);
            } else {
                // 源缓存 ~320 像素 → 缩到 dpr 倍目标像素（逻辑尺寸不变），
                // retina 下 1:1 清晰
                QPixmap scaled = pm.scaled(iconArea.size() * dpr,
                                           Qt::KeepAspectRatio, Qt::SmoothTransformation);
                scaled.setDevicePixelRatio(dpr);
                const qreal lw = scaled.width() / dpr;
                const qreal lh = scaled.height() / dpr;
                painter->drawPixmap(iconArea.x() + qRound((iconArea.width() - lw) / 2),
                                    iconArea.y() + qRound((iconArea.height() - lh) / 2),
                                    scaled);
            }
        }

        // 文件名：最多 2 行，超出中间省略（保留扩展名可见）
        painter->setPen(QColor(220, 220, 220));
        painter->setFont(font);
        const QString shown = elideToLines(name, font, TEXT_W, 2);
        painter->drawText(textArea, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                          shown);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QString name = index.data(FolderBrowserModel::FileNameRole).toString();
        const QFont font = nameFont(option.font);
        const int textH = displayLineCount(name, font) * QFontMetrics(font).lineSpacing();
        return QSize(CELL_W, PAD_TOP + THUMB_H + PAD_GAP + textH + PAD_BOT);
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        // 名字被省略（超 2 行）时，悬停显示完整文件名
        if (event->type() == QEvent::ToolTip && index.isValid()) {
            const QString name = index.data(FolderBrowserModel::FileNameRole).toString();
            if (linesFor(QFontMetrics(nameFont(option.font)), name, TEXT_W) > 2) {
                QToolTip::showText(event->globalPos(), name, view);
                return true;
            }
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

    // 可见行范围：用左上角和右下角两个视口点采样
    const QRect vp = viewport()->rect();
    QModelIndex firstIdx = indexAt(vp.topLeft() + QPoint(8, 8));
    QModelIndex lastIdx = indexAt(QPoint(vp.width() - 8, vp.height() - 8));

    int first = firstIdx.isValid() ? firstIdx.row() : 0;
    int last = lastIdx.isValid() ? lastIdx.row()
                                 : qMin(m_model->count() - 1, first + 60);
    first = qMax(0, first);
    last = qMin(m_model->count() - 1, last);

    int visibleCenter = (first + last) / 2;

    for (int row = first; row <= last; ++row) {
        if (m_model->isFolderAt(row))
            continue;

        const QString path = m_model->filePathAt(row);

        // JPEG/内嵌预览：同步秒出
        // （刻意不 processEvents：该函数可能在 MainWindow 构造期经
        //   modelReset 触发，重入事件循环会在控件未就绪时刷新视图，
        //   破坏 QWidget children 列表 —— 曾导致启动崩溃）
        if (!m_thumbCache.contains(path)) {
            QImage img = m_provider->quickThumbnail(path, m_thumbMaxSize);
            if (!img.isNull())
                m_thumbCache.insert(path, QPixmap::fromImage(img));
        }

        // RAW 升级：后台优先级队列（距可见中心越近优先级越高）
        m_provider->requestRawThumbnail(path, m_thumbMaxSize,
                                        qAbs(row - visibleCenter));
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

    // 只更新本网格已加载过的条目（缓存保持与可见范围同步，不随 strip 膨胀）
    if (m_thumbCache.contains(filePath)) {
        m_thumbCache.insert(filePath, QPixmap::fromImage(thumb));
        viewport()->update();
    }
}
