#ifndef MAINPREVIEW_H
#define MAINPREVIEW_H

#include <QWidget>
#include <QImage>
#include <QString>
#include <QPoint>

class ImageProvider;
class MetadataOverlay;
class MetadataReader;
class QPainter;

/**
 * @brief 主预览区域控件
 *
 * 显示选中照片的大图预览，支持两级加载（快速预览 → 完整分辨率），
 * 鼠标滚轮缩放（中心跟随鼠标）、拖拽平移、Ctrl+0 恢复适合视图。
 */
class MainPreview : public QWidget {
    Q_OBJECT

public:
    explicit MainPreview(ImageProvider *provider, QWidget *parent = nullptr);

    /**
     * @brief 切换显示某张照片
     *
     * 先通过 ImageProvider 同步获取 quickThumbnail 并立刻显示，
     * 再异步请求完整解码，收到 fullImageReady 后自动替换。
     */
    void showImage(const QString &filePath);

    /// 清空显示
    void clear();

    /// 当前缩放倍率（1.0 = 适合视图）
    double zoomFactor() const;

    /// 恢复为适合视图大小（同 Ctrl+0）
    void resetZoom();

signals:
    /// 照片加载完成（预览或完整分辨率），filePath 是当前文件路径
    void imageChanged(const QString &filePath);

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    /// 收到完整解码结果后的处理
    void onFullImageReady(const QString &filePath, const QImage &image);
    /// 收到 half-size 预加载结果后的处理
    void onHalfSizeReady(const QString &filePath, const QImage &image);

private:
    /// 将 source 缩放到适合当前控件尺寸并返回（保持宽高比）
    QImage fitToView(const QImage &source) const;

    /** 计算使图片恰好适合视图的基础缩放比 */
    double computeFitScale() const;

    /** @brief 背景右上角绘制当前文件名（中灰色，低调但可读） */
    void paintFileName(QPainter &painter);

    /// 触发重绘
    void render();

    ImageProvider *m_provider;
    MetadataReader *m_metadataReader = nullptr;
    MetadataOverlay *m_overlay = nullptr;
    QString m_currentFilePath;
    QImage m_currentImage;       ///< 当前显示的图片（预览或完整分辨率）
    bool m_hasFullImage = false; ///< 是否已替换为完整分辨率
    bool m_fullImageRequested = false; ///< 是否已触发完整解码（只在用户缩放时触发）

    double m_zoom = 1.0;         ///< 缩放倍率（1.0 = 适合视图）
    double m_minZoom = 0.1;
    double m_maxZoom = 30.0;
    QPointF m_offset;            ///< 平移偏移（像素）
    bool m_dragging = false;
    QPoint m_lastMousePos;
};

#endif // MAINPREVIEW_H
