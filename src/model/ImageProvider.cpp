#include "ImageProvider.h"
#include <QImageReader>
#include <QBuffer>
#include <QFileInfo>
#include <QDir>
#include <QtConcurrent/QtConcurrentRun>
#include <libraw/libraw.h>
#include <memory>
#include <algorithm>

// 支持的 RAW 格式列表（即需要 libraw 解码的）
static const QStringList s_rawExtensions = {
    ".nef", ".nrw",      // Nikon
    ".cr2", ".cr3", ".crw", // Canon
    ".arw", ".srf", ".sr2", // Sony
    ".raf",              // Fuji
    ".rw2",              // Panasonic
    ".orf",              // Olympus
    ".pef",              // Pentax
    ".x3f",              // Sigma
    ".dng",              // Adobe DNG
};

ImageProvider::ImageProvider(QObject *parent)
    : QObject(parent)
{
}

ImageProvider::~ImageProvider()
{
    stopThumbWorker();
    stopHalfSizeWorker();
    clearCache();
}

bool ImageProvider::isRawFormat(const QString &filePath) const
{
    QString ext = QFileInfo(filePath).suffix().toLower();
    return s_rawExtensions.contains("." + ext);
}

QImage ImageProvider::quickThumbnail(const QString &filePath, int maxSize)
{
    // 先查缓存（如果缓存图尺寸不够大，重新生成）
    {
        QMutexLocker lock(&m_cacheMutex);
        auto it = m_cache.find(filePath);
        if (it != m_cache.end() && !it->thumbnail.isNull()) {
            if (it->thumbnail.width() >= maxSize || it->thumbnail.height() >= maxSize) {
                return it->thumbnail;
            }
        }
    }

    QImage result;

    if (isRawFormat(filePath)) {
        result = loadEmbeddedPreview(filePath, maxSize);
    }

    // RAW 内嵌预览读取失败，或者本身就是普通图片 → 用 Qt 直接读
    // （解码时缩到 2× 目标尺寸，全量解码后再缩放慢数倍）
    if (result.isNull()) {
        result = loadGenericImage(filePath, maxSize * 2);
        if (!result.isNull() && (result.width() > maxSize || result.height() > maxSize)) {
            result = result.scaled(maxSize, maxSize,
                                   Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
    }

    // 写入缓存（RAW 的内嵌预览未经过后台解码，标记为未解码）
    if (!result.isNull()) {
        QMutexLocker lock(&m_cacheMutex);
        m_cache[filePath].thumbnail = result;
        m_cache[filePath].thumbnailDecoded = !isRawFormat(filePath);
    }

    return result;
}

void ImageProvider::requestFullImage(const QString &filePath)
{
    // 缓存命中：锁内只取副本，锁外再发射信号。
    // 发射期间槽函数可能重入调用本类并再次锁 m_cacheMutex（imageChanged → requestHalfSize），
    // 持锁发射会造成同线程死锁。
    QImage cached;
    {
        QMutexLocker lock(&m_cacheMutex);
        auto it = m_cache.find(filePath);
        if (it != m_cache.end() && !it->fullImage.isNull())
            cached = it->fullImage;
    }
    if (!cached.isNull()) {
        emit fullImageReady(filePath, cached);
        return;
    }

    // 后台线程解码
    QtConcurrent::run([this, filePath]() {
        QImage result;

        if (isRawFormat(filePath)) {
            result = loadFullRaw(filePath);
        } else {
            result = loadGenericImage(filePath);
        }

        if (!result.isNull()) {
            // 写入缓存
            {
                QMutexLocker lock(&m_cacheMutex);
                m_cache[filePath].fullImage = result;
            }
            emit fullImageReady(filePath, result);
        } else {
            emit fullImageFailed(filePath, QStringLiteral("解码失败: %1").arg(filePath));
        }
    });
}

void ImageProvider::cancelFullImage(const QString &filePath)
{
    Q_UNUSED(filePath);
}

// ── 缩略图优先级队列 ──────────────────────────────────────────────────────

void ImageProvider::requestRawThumbnail(const QString &filePath, int maxSize, int priority)
{
    // 非 RAW 格式不排队
    if (!isRawFormat(filePath))
        return;

    // 已由后台解码且尺寸足够 → 无需再解码（滚动回/缩放时避免重复排队）。
    // 注意：内嵌 JPEG 预览即使尺寸够大也必须排队解码 —— 否则永远只有机内预览的效果
    {
        QMutexLocker lock(&m_cacheMutex);
        auto it = m_cache.find(filePath);
        if (it != m_cache.end() && !it->thumbnail.isNull() && it->thumbnailDecoded) {
            if (it->thumbnail.width() >= maxSize || it->thumbnail.height() >= maxSize)
                return;
        }
    }

    {
        QMutexLocker lock(&m_thumbMutex);

        // 已经在队列中 → 更新优先级（取更小的）
        if (m_thumbPending.contains(filePath)) {
            for (auto &req : m_thumbQueue) {
                if (req.path == filePath && priority < req.priority) {
                    req.priority = priority;
                }
            }
            return;
        }

        // 首次提交
        m_thumbPending.insert(filePath);
        m_thumbQueue.append({filePath, maxSize, priority});
        m_thumbCond.wakeOne();
    }

    ensureThumbWorker();
}

void ImageProvider::ensureThumbWorker()
{
    if (m_thumbWorker)
        return;

    m_thumbWorkerQuit = false;
    m_thumbWorker = QThread::create([this]() { thumbWorkerLoop(); });
    m_thumbWorker->setObjectName(QStringLiteral("thumb-worker"));
    connect(m_thumbWorker, &QThread::finished, this, [this]() {
        m_thumbWorker->deleteLater();
        m_thumbWorker = nullptr;
    });
    m_thumbWorker->start();
}

void ImageProvider::thumbWorkerLoop()
{
    while (!m_thumbWorkerQuit) {
        ThumbRequest req;
        bool hasWork = false;

        {
            QMutexLocker lock(&m_thumbMutex);

            // 空闲等待（500ms 超时，之后检查是否退出）
            if (m_thumbQueue.isEmpty()) {
                m_thumbCond.wait(&m_thumbMutex, 500);
                if (m_thumbQueue.isEmpty())
                    break;  // 空闲超时，退出线程
            }

            if (m_thumbQueue.isEmpty())
                break;

            // 按优先级排序，取最优
            std::sort(m_thumbQueue.begin(), m_thumbQueue.end(),
                      [](const ThumbRequest &a, const ThumbRequest &b) {
                          return a.priority < b.priority;
                      });

            req = m_thumbQueue.takeFirst();
            hasWork = true;
        }

        if (!hasWork)
            continue;

        // 解码（不持锁，耗时的 I/O + CPU 操作）
        QImage result = loadHalfSizeRaw(req.path, req.maxSize);

        {
            QMutexLocker lock(&m_thumbMutex);
            m_thumbPending.remove(req.path);
        }

        if (result.isNull())
            continue;

        // 写入缓存并通知 UI（标记已解码，后续请求直接命中）
        {
            QMutexLocker lock(&m_cacheMutex);
            m_cache[req.path].thumbnail = result;
            m_cache[req.path].thumbnailDecoded = true;
        }
        emit rawThumbnailReady(req.path, result);
    }
}

void ImageProvider::stopThumbWorker()
{
    m_thumbWorkerQuit = true;
    {
        QMutexLocker lock(&m_thumbMutex);
        m_thumbCond.wakeAll();
    }
    if (m_thumbWorker) {
        m_thumbWorker->quit();
        m_thumbWorker->wait(2000);
    }
}

// ── 缓存管理 ──────────────────────────────────────────────────────────────

void ImageProvider::clearCache()
{
    QMutexLocker lock(&m_cacheMutex);
    m_cache.clear();
}

void ImageProvider::clearThumbnailCache()
{
    QMutexLocker lock(&m_cacheMutex);
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        it->thumbnail = QImage();
        it->thumbnailDecoded = false;
    }
}

void ImageProvider::invalidatePath(const QString &filePath)
{
    QMutexLocker lock(&m_cacheMutex);
    m_cache.remove(filePath);
}

void ImageProvider::trimHalfSizeCache(const QSet<QString> &keep)
{
    QMutexLocker lock(&m_cacheMutex);
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (!keep.contains(it.key()) && !it->halfSize.isNull()) {
            it->halfSize = QImage();
        }
    }
}

QImage ImageProvider::getHalfSize(const QString &filePath)
{
    QMutexLocker lock(&m_cacheMutex);
    auto it = m_cache.find(filePath);
    if (it != m_cache.end() && !it->halfSize.isNull())
        return it->halfSize;
    return {};
}

// ── half-size 优先级队列（主预览，与缩略图独立） ──────────────────────────

void ImageProvider::requestHalfSize(const QString &filePath, int priority)
{
    if (!isRawFormat(filePath))
        return;

    // 已缓存 → 直接发射
    {
        QMutexLocker lock(&m_cacheMutex);
        auto it = m_cache.find(filePath);
        if (it != m_cache.end() && !it->halfSize.isNull()) {
            QImage cached = it->halfSize;
            lock.unlock();
            emit halfSizeReady(filePath, cached);
            return;
        }
    }

    {
        QMutexLocker lock(&m_halfSizeMutex);

        if (m_halfSizePending.contains(filePath)) {
            for (auto &req : m_halfSizeQueue) {
                if (req.path == filePath && priority < req.priority) {
                    req.priority = priority;
                }
            }
            return;
        }

        m_halfSizePending.insert(filePath);
        m_halfSizeQueue.append({filePath, priority});
        m_halfSizeCond.wakeOne();
    }

    ensureHalfSizeWorker();
}

void ImageProvider::ensureHalfSizeWorker()
{
    if (m_halfSizeWorker)
        return;

    m_halfSizeWorkerQuit = false;
    m_halfSizeWorker = QThread::create([this]() { halfSizeWorkerLoop(); });
    m_halfSizeWorker->setObjectName(QStringLiteral("halfsize-worker"));
    connect(m_halfSizeWorker, &QThread::finished, this, [this]() {
        m_halfSizeWorker->deleteLater();
        m_halfSizeWorker = nullptr;
    });
    m_halfSizeWorker->start();
}

void ImageProvider::halfSizeWorkerLoop()
{
    while (!m_halfSizeWorkerQuit) {
        HalfSizeRequest req;
        bool hasWork = false;

        {
            QMutexLocker lock(&m_halfSizeMutex);

            if (m_halfSizeQueue.isEmpty()) {
                m_halfSizeCond.wait(&m_halfSizeMutex, 500);
                if (m_halfSizeQueue.isEmpty())
                    break;
            }

            if (m_halfSizeQueue.isEmpty())
                break;

            std::sort(m_halfSizeQueue.begin(), m_halfSizeQueue.end(),
                      [](const HalfSizeRequest &a, const HalfSizeRequest &b) {
                          return a.priority < b.priority;
                      });

            req = m_halfSizeQueue.takeFirst();
            hasWork = true;
        }

        if (!hasWork)
            continue;

        // 检查缓存（可能在排队期间已被其他途径加载）
        {
            QMutexLocker lock(&m_cacheMutex);
            auto it = m_cache.find(req.path);
            if (it != m_cache.end() && !it->halfSize.isNull()) {
                QMutexLocker qlock(&m_halfSizeMutex);
                m_halfSizePending.remove(req.path);
                // 如果主预览正在等这张图，发射信号
                QImage cached = it->halfSize;
                qlock.unlock();
                lock.unlock();
                emit halfSizeReady(req.path, cached);
                continue;
            }
        }

        QImage result = loadHalfSizeRaw(req.path, 3000);

        {
            QMutexLocker lock(&m_halfSizeMutex);
            m_halfSizePending.remove(req.path);
        }

        if (result.isNull())
            continue;

        {
            QMutexLocker lock(&m_cacheMutex);
            m_cache[req.path].halfSize = result;
        }
        emit halfSizeReady(req.path, result);
    }
}

void ImageProvider::stopHalfSizeWorker()
{
    m_halfSizeWorkerQuit = true;
    {
        QMutexLocker lock(&m_halfSizeMutex);
        m_halfSizeCond.wakeAll();
    }
    if (m_halfSizeWorker) {
        m_halfSizeWorker->quit();
        m_halfSizeWorker->wait(2000);
    }
}

// ── 内部加载方法 ──────────────────────────────────────────────────────────

QImage ImageProvider::loadEmbeddedPreview(const QString &filePath, int maxSize)
{
    // 堆分配：libraw_output_params_t 内含 6×64KB gamma 查表（约 384KB），
    // 栈上创建会撑爆线程池的 512KB 栈 —— QtConcurrent 异步缩略图在池线程执行，
    // 函数入口栈探测直接越界 SIGBUS（与 loadFullRaw 同为堆分配）
    auto raw = std::make_unique<LibRaw>();
    int ret = raw->open_file(filePath.toUtf8().constData());
    if (ret != LIBRAW_SUCCESS) {
        return {};
    }

    // 读取方向信息（open_file 后已可用），用于旋转竖拍图
    int flip = raw->imgdata.sizes.flip;

    ret = raw->unpack_thumb();
    if (ret != LIBRAW_SUCCESS) {
        return {};
    }

    // 提取内嵌的 JPEG 预览。NEF 的内嵌预览是全尺寸 JPEG（6048×4024），
    // 全量解码后再缩放很慢 —— 解码时直接缩到 2× 目标尺寸（QImageReader
    // 按需解码），最后一步 Smooth 缩到目标尺寸保画质
    if (raw->imgdata.thumbnail.tformat != LIBRAW_THUMBNAIL_JPEG) {
        return {};
    }

    QByteArray jpegBytes = QByteArray::fromRawData(
        reinterpret_cast<const char *>(raw->imgdata.thumbnail.thumb),
        static_cast<int>(raw->imgdata.thumbnail.tlength));
    QBuffer buf(&jpegBytes);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf);
    const QSize full = reader.size();
    if (full.isValid() && (full.width() > maxSize * 2 || full.height() > maxSize * 2))
        reader.setScaledSize(full.scaled(maxSize * 2, maxSize * 2, Qt::KeepAspectRatio));
    QImage img = reader.read();

    if (img.isNull()) {
        return {};
    }

    // 缩放到目标尺寸（先缩放再旋转，减少计算量）
    if (img.width() > maxSize || img.height() > maxSize) {
        img = img.scaled(maxSize, maxSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    // 旋转竖拍照片，与 RAW 解码保持一致
    switch (flip) {
    case 5: img = img.transformed(QTransform().rotate(270)); break;
    case 6: img = img.transformed(QTransform().rotate(90));  break;
    case 3: img = img.transformed(QTransform().rotate(180)); break;
    }

    return img;
}

QImage ImageProvider::loadFullRaw(const QString &filePath)
{
    auto raw = std::make_unique<LibRaw>();
    int ret = raw->open_file(filePath.toUtf8().constData());
    if (ret != LIBRAW_SUCCESS) {
        return {};
    }

    // 图像处理参数：尽量匹配机身 JPEG 直出效果
    raw->imgdata.params.use_camera_wb = 1;     // 相机白平衡
    raw->imgdata.params.no_auto_bright = 0;     // 自动亮度
    raw->imgdata.params.auto_bright_thr = 0.01; // 自动亮度裁剪阈值
    raw->imgdata.params.output_color = 1;       // sRGB 色彩空间
    raw->imgdata.params.output_bps = 8;         // 输出 8 位

    ret = raw->unpack();
    if (ret != LIBRAW_SUCCESS) {
        raw->recycle();
        return {};
    }

    ret = raw->dcraw_process();
    if (ret != LIBRAW_SUCCESS) {
        raw->recycle();
        return {};
    }

    unsigned int width = raw->imgdata.sizes.iwidth;
    unsigned int height = raw->imgdata.sizes.iheight;

    if (width == 0 || height == 0) {
        raw->recycle();
        return {};
    }

    QImage result(static_cast<int>(width), static_cast<int>(height), QImage::Format_RGB888);

    for (unsigned int y = 0; y < height; ++y) {
        unsigned char *line = result.scanLine(static_cast<int>(y));
        for (unsigned int x = 0; x < width; ++x) {
            unsigned int idx = y * width + x;
            line[x * 3 + 0] = raw->imgdata.image[idx][0] >> 8;
            line[x * 3 + 1] = raw->imgdata.image[idx][1] >> 8;
            line[x * 3 + 2] = raw->imgdata.image[idx][2] >> 8;
        }
    }

    // 根据 libraw flip 值旋转竖拍照片
    switch (raw->imgdata.sizes.flip) {
    case 5: result = result.transformed(QTransform().rotate(270)); break;
    case 6: result = result.transformed(QTransform().rotate(90));  break;
    }

    raw->recycle();
    return result;
}

QImage ImageProvider::loadHalfSizeRaw(const QString &filePath, int maxSize)
{
    auto raw = std::make_unique<LibRaw>();
    int ret = raw->open_file(filePath.toUtf8().constData());
    if (ret != LIBRAW_SUCCESS) {
        return {};
    }

    // 使用相机白平衡 + sRGB 输出，与 fullRaw 保持同源
    raw->imgdata.params.use_camera_wb = 1;
    raw->imgdata.params.half_size = 1;         // 只解一半分辨率 ≈ 3000x2000
    raw->imgdata.params.no_auto_bright = 0;
    raw->imgdata.params.output_color = 1;       // sRGB
    raw->imgdata.params.output_bps = 8;

    ret = raw->unpack();
    if (ret != LIBRAW_SUCCESS) {
        raw->recycle();
        return {};
    }

    ret = raw->dcraw_process();
    if (ret != LIBRAW_SUCCESS) {
        raw->recycle();
        return {};
    }

    unsigned int width = raw->imgdata.sizes.iwidth;
    unsigned int height = raw->imgdata.sizes.iheight;
    if (width == 0 || height == 0) {
        raw->recycle();
        return {};
    }

    QImage result(static_cast<int>(width), static_cast<int>(height), QImage::Format_RGB888);
    for (unsigned int y = 0; y < height; ++y) {
        unsigned char *line = result.scanLine(static_cast<int>(y));
        for (unsigned int x = 0; x < width; ++x) {
            unsigned int idx = y * width + x;
            line[x * 3 + 0] = raw->imgdata.image[idx][0] >> 8;
            line[x * 3 + 1] = raw->imgdata.image[idx][1] >> 8;
            line[x * 3 + 2] = raw->imgdata.image[idx][2] >> 8;
        }
    }

    switch (raw->imgdata.sizes.flip) {
    case 5: result = result.transformed(QTransform().rotate(270)); break;
    case 6: result = result.transformed(QTransform().rotate(90));  break;
    }
    raw->recycle();

    // 缩放到指定尺寸
    if (maxSize > 100 && (result.width() > maxSize || result.height() > maxSize)) {
        result = result.scaled(maxSize, maxSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    return result;
}

QImage ImageProvider::loadGenericImage(const QString &filePath, int maxSize)
{
    QImageReader reader(filePath);
    reader.setAutoTransform(true);  // 自动旋转（EXIF Orientation）
    if (maxSize > 0) {
        // 解码时直接缩到目标尺寸内（autoTransform 在 read 后仍会应用）
        const QSize full = reader.size();
        if (full.isValid() && (full.width() > maxSize || full.height() > maxSize))
            reader.setScaledSize(full.scaled(maxSize, maxSize, Qt::KeepAspectRatio));
    }
    return reader.read();
}
