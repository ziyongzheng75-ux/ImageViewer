#ifndef IMAGEPROVIDER_H
#define IMAGEPROVIDER_H

#include <QObject>
#include <QImage>
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QList>
#include <atomic>

class ImageProvider : public QObject
{
    Q_OBJECT

public:
    explicit ImageProvider(QObject *parent = nullptr);
    ~ImageProvider();

    /**
     * 快速获取预览图（同步，毫秒级返回）。
     * - NEF: 从文件内嵌的 JPEG 预览提取
     * - 其他: Qt 直接读取后缩放
     * - 结果会被缓存
     */
    QImage quickThumbnail(const QString &filePath, int maxSize = 1600);

    /**
     * 请求完整解码（异步，后台线程）。
     * - NEF: libraw 全量解码
     * - 其他: Qt 直接读取
     * - 解码完成后发射 fullImageReady 信号
     */
    void requestFullImage(const QString &filePath);

    /** 取消某个文件的完整解码请求（比如用户切走了） */
    void cancelFullImage(const QString &filePath);

    /** 清空所有缓存 */
    void clearCache();
    /** 清空缩略图缓存（窗口缩放后需要重新生成） */
    void clearThumbnailCache();

    /**
     * 移除某路径的缓存条目（文件被删除后调用）。
     * 只定向失效而不清空全部缓存：避免左面板正在浏览的图片被连带
     * 清掉重新解码；也防止右面板目录里出现的同名新文件串用旧图。
     */
    void invalidatePath(const QString &filePath);

    /**
     * 按保留集淘汰 half-size 缓存。
     * keep 之外的条目会被清掉 halfSize 图像（thumbnail 不动）。
     */
    void trimHalfSizeCache(const QSet<QString> &keep);

    /**
     * 提交缩略图 RAW 解码请求（异步，优先级队列）。
     *
     * @param filePath  文件路径
     * @param maxSize   解码后缩放的最大尺寸
     * @param priority  优先级（0 = 最高，当前图；越大越靠后）
     *
     * 非 RAW 格式直接忽略。同一路径重复提交只更新优先级。
     * 解码完成后发射 rawThumbnailReady 信号。
     */
    void requestRawThumbnail(const QString &filePath, int maxSize, int priority = 0);

    /**
     * 提交 half-size 大图解码请求（异步，优先级队列）。
     *
     * @param filePath  文件路径
     * @param priority  优先级（0 = 最高，当前图；越大越靠后）
     *
     * 非 RAW 格式直接忽略。已缓存则直接发射 halfSizeReady。
     * 同一路径重复提交只更新优先级。
     */
    void requestHalfSize(const QString &filePath, int priority = 0);

    /** 从缓存取 half-size 大图（同步，已在缓存则秒回） */
    QImage getHalfSize(const QString &filePath);

signals:
    /** 完整解码完成，UI 收到后可以替换预览图 */
    void fullImageReady(const QString &filePath, const QImage &image);
    void fullImageFailed(const QString &filePath, const QString &error);
    /** 缩略图 RAW 解码完成，UI 收到后替换 JPEG 预览 */
    void rawThumbnailReady(const QString &filePath, const QImage &thumb);
    /** half-size 大图预加载完成 */
    void halfSizeReady(const QString &filePath, const QImage &image);

private:
    /** NEF 内嵌 JPEG 预览 */
    QImage loadEmbeddedPreview(const QString &filePath, int maxSize);
    /** libraw 完整解码 RAW */
    QImage loadFullRaw(const QString &filePath);
    /** libraw half-size 解码（用于缩略图，约全图的 1/4 分辨率） */
    QImage loadHalfSizeRaw(const QString &filePath, int maxSize);
    /**
     * 非 RAW 图片加载。
     * @param maxSize >0 时解码时直接缩到该尺寸内（QImageReader::setScaledSize，
     *        比全尺寸解码后再缩放快数倍）；0 = 完整解码（大图浏览用）
     */
    QImage loadGenericImage(const QString &filePath, int maxSize = 0);

    /** 判断是否为 RAW 格式 */
    bool isRawFormat(const QString &filePath) const;

    // ── 缩略图优先级队列 ──

    struct ThumbRequest {
        QString path;
        int maxSize;
        int priority;  // 0 = 最高（当前图）
    };

    QMutex m_thumbMutex;
    QWaitCondition m_thumbCond;
    QList<ThumbRequest> m_thumbQueue;
    QSet<QString> m_thumbPending;          // 当前在队列中或正在解码的路径
    QThread *m_thumbWorker = nullptr;      // 惰性启动，空闲自动退出
    std::atomic<bool> m_thumbWorkerQuit{false};

    void ensureThumbWorker();
    void thumbWorkerLoop();
    void stopThumbWorker();

    // ── half-size 优先级队列（与缩略图独立） ──

    struct HalfSizeRequest {
        QString path;
        int priority;  // 0 = 最高（当前图）
    };

    QMutex m_halfSizeMutex;
    QWaitCondition m_halfSizeCond;
    QList<HalfSizeRequest> m_halfSizeQueue;
    QSet<QString> m_halfSizePending;
    QThread *m_halfSizeWorker = nullptr;
    std::atomic<bool> m_halfSizeWorkerQuit{false};

    void ensureHalfSizeWorker();
    void halfSizeWorkerLoop();
    void stopHalfSizeWorker();

    // ── 缓存 ──

    mutable QMutex m_cacheMutex;

    struct CacheEntry {
        QImage thumbnail;      // 快速预览（level 1）
        QImage halfSize;       // half-size RAW 大图（level 2）
        QImage fullImage;      // 完整解码（level 3，可能为空）
        bool thumbnailDecoded = false;  // thumbnail 是否已由 RAW 后台解码（区分内嵌预览）
    };
    QMap<QString, CacheEntry> m_cache;
};

#endif // IMAGEPROVIDER_H
