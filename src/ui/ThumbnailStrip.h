#ifndef THUMBNAILSTRIP_H
#define THUMBNAILSTRIP_H

#include <QWidget>
#include <QMap>
#include <QPixmap>

class ImageFileModel;
class ImageProvider;

/**
 * @brief 底部水平缩略图序列组件（类似 Lightroom 的 filmstrip）
 *
 * 以深色背景的横条形式显示一行缩略图，支持：
 * - 左右箭头按钮滚动浏览
 * - 鼠标点击选中缩略图
 * - 选中项通过 2px 蓝色边框高亮
 * - 鼠标滚轮水平滚动
 * - 缩略图延迟加载（仅加载可见范围）
 * - 由外部通过 selectIndex() 同步选中状态
 *
 * 缩略图加载策略：
 * - JPEG 预览（quickThumbnail）：同步秒出，用于即时显示
 * - RAW 解码（requestRawThumbnail）：后台优先级队列，当前图优先，滚动触发
 *
 * 所有绘制在 paintEvent 中完成，避免子控件开销。
 */
class ThumbnailStrip : public QWidget
{
    Q_OBJECT

public:
    /// 缩略图之间的间距（像素）
    static constexpr int SPACING = 4;
    /// 左右箭头按钮宽度（像素）
    static constexpr int ARROW_WIDTH = 28;
    /// 选中边框宽度（像素）
    static constexpr int SELECTED_BORDER = 2;
    /// 上下边距（像素）
    static constexpr int VERTICAL_MARGIN = 10;
    /// 滚动条高度（像素）
    static constexpr int SCROLLBAR_HEIGHT = 14;

    /**
     * @brief 构造函数
     * @param provider 非空的 ImageProvider 实例
     * @param parent 父 widget
     */
    explicit ThumbnailStrip(ImageProvider *provider, QWidget *parent = nullptr);

    /**
     * @brief 设置数据模型
     *
     * 切换模型时会清空缩略图缓存、重置滚动位置和选中状态。
     *
     * @param model ImageFileModel 实例
     */
    void setModel(ImageFileModel *model);

    /** @brief 完整 RAW 解码后更新缩略图缓存（使其与主预览同源） */
    void updateThumbnailFromFullImage(int index, const QImage &fullImage);

    /**
     * @brief 从外部设置选中项索引
     *
     * 当 MainPreview 切换照片时调用，使缩略图条与主视图保持同步。
     * 会自动滚动以使选中的缩略图可见。
     *
     * @param index 选中索引
     */
    void selectIndex(int index);

    /** @brief 返回当前选中的缩略图索引 */
    int currentIndex() const { return m_currentIndex; }

signals:
    /** @brief 用户点击了某张缩略图 */
    void imageSelected(int index);

protected slots:
    /** @brief 收到 RAW 缩略图解码结果 */
    void onRawThumbnailReady(const QString &filePath, const QImage &thumb);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    /**
     * @brief 加载当前可见范围内的缩略图到缓存
     *
     * - 同步：quickThumbnail() 取 JPEG 预览，即时显示
     * - 异步：requestRawThumbnail() 投递 RAW 解码到后台队列
     * - 清理远离可见范围的缓存条目
     */
    void loadVisibleThumbnails();

    /** @brief 计算缩略图显示区域（排除左右箭头按钮） */
    QRect thumbnailsArea() const;

    /**
     * @brief 判断屏幕坐标落在哪一张缩略图上
     * @param pos 相对于 widget 的点击位置
     * @return 缩略图索引，无效则返回 -1
     */
    int indexAtPosition(const QPoint &pos) const;

    /**
     * @brief 确保指定索引在可视区域内
     * @param index 需要保证可见的索引
     */
    void ensureVisible(int index);

    /** @brief 当模型发生变化时重置内部状态 */
    void onModelChanged();

    ImageFileModel *m_model = nullptr;
    ImageProvider *m_provider = nullptr;
    int m_currentIndex = -1;
    int m_scrollOffset = 0;
    QMap<int, QPixmap> m_thumbCache;

    /** @brief 根据 strip 高度重新计算缩略图尺寸 */
    void recalcThumbSize();

    /** @brief 同步 scrollbar 状态 */
    void updateScrollBar();

    // 拖动滚动状态
    bool m_dragging = false;
    int m_dragStartX = 0;
    int m_dragStartScrollOffset = 0;

    class QScrollBar *m_scrollBar = nullptr;
    int m_thumbWidth = 120;   // 动态计算：根据 strip 高度自适应
    int m_thumbHeight = 80;
    int m_thumbMaxSize = 200; // 传给 ImageProvider 的 maxSize
};

#endif // THUMBNAILSTRIP_H
